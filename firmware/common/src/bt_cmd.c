#include "bt_cmd.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "bt_hw.h"

// Command and error code spelling: must match src/core/protocol.h (proto::cmd, proto::errcode).
// First round (basic transfers) only. Not implemented yet, answered with ERR BAD_CMD:
//   I2C_MASTER_WRITE_READ, RS485_ECHO.
#define BT_CMD_PING "PING"
#define BT_CMD_RESET "RESET"
#define BT_CMD_I2C_SPEED "I2C_SPEED"
#define BT_CMD_I2C_SLAVE_ARM "I2C_SLAVE_ARM"
#define BT_CMD_I2C_SLAVE_FETCH "I2C_SLAVE_FETCH"
#define BT_CMD_I2C_MASTER_WRITE "I2C_MASTER_WRITE"
#define BT_CMD_I2C_MASTER_READ "I2C_MASTER_READ"
#define BT_CMD_RS485_CONFIG "RS485_CONFIG"
#define BT_CMD_RS485_RX_ARM "RS485_RX_ARM"
#define BT_CMD_RS485_SEND "RS485_SEND"
#define BT_CMD_RS485_RX_FETCH "RS485_RX_FETCH"

#define BT_ERR_NACK "NACK"
#define BT_ERR_TIMEOUT "TIMEOUT"
#define BT_ERR_BAD_CMD "BAD_CMD"
#define BT_ERR_BAD_ARG "BAD_ARG"
#define BT_ERR_HW_ERROR "HW_ERROR"

enum {
    kMaxPayload = 255,                         // longest payload of any command, in bytes
    kLineCapacity = 600,                       // 255 bytes = 510 hex chars, plus command and arguments
    kReplyCapacity = 3 + kMaxPayload * 2 + 1,  // "OK " + hex + '\0'
    kMaxWords = 4                              // command + at most 3 arguments
};

typedef BtHwResult (*TakeFn)(uint8_t* out, size_t capacity, size_t* outLen);

static BtWriteFn writeFn;
static char line[kLineCapacity];
static size_t lineLen;
static bool lineOverflow;
static char reply[kReplyCapacity];
static uint8_t payload[kMaxPayload];

// ---------------------------------------------------------------------------
// replies
// ---------------------------------------------------------------------------

static void SendLine(const char* text) {
    writeFn(text, strlen(text));
    writeFn("\n", 1);
}

static void ReplyOk(void) { SendLine("OK"); }

static void ReplyOkText(const char* text) {
    size_t len = strlen(text);
    if (len > kReplyCapacity - 4) len = kReplyCapacity - 4;
    memcpy(reply, "OK ", 3);
    memcpy(reply + 3, text, len);
    reply[3 + len] = '\0';
    SendLine(reply);
}

// "OK <hex>", or "OK -" for no data.
static void ReplyOkHex(const uint8_t* data, size_t len) {
    static const char kDigits[] = "0123456789ABCDEF";
    memcpy(reply, "OK ", 3);
    size_t pos = 3;
    if (len == 0) {
        reply[pos++] = '-';
    }
    for (size_t i = 0; i < len && i < kMaxPayload; ++i) {
        reply[pos++] = kDigits[data[i] >> 4];
        reply[pos++] = kDigits[data[i] & 0x0F];
    }
    reply[pos] = '\0';
    SendLine(reply);
}

// "ERR <code> <detail>"
static void ReplyErr(const char* code, const char* detail) {
    writeFn("ERR ", 4);
    writeFn(code, strlen(code));
    if (detail != NULL && *detail != '\0') {
        writeFn(" ", 1);
        writeFn(detail, strlen(detail));
    }
    writeFn("\n", 1);
}

static void ReplyHw(BtHwResult result, const char* what) {
    switch (result) {
        case kBtHwOk:
            ReplyOk();
            break;
        case kBtHwNack:
            ReplyErr(BT_ERR_NACK, what);
            break;
        case kBtHwTimeout:
            ReplyErr(BT_ERR_TIMEOUT, what);
            break;
        case kBtHwBadArg:
            ReplyErr(BT_ERR_BAD_ARG, what);
            break;
        default:
            ReplyErr(BT_ERR_HW_ERROR, what);
            break;
    }
}

// ---------------------------------------------------------------------------
// argument parsing
// ---------------------------------------------------------------------------

static bool IsSpace(char c) { return c == ' ' || c == '\t'; }

// Splits line in place; returns the number of words (at most capacity, extra words are ignored).
static size_t SplitWords(char* text, char* words[], size_t capacity) {
    size_t count = 0;
    char* p = text;
    while (*p != '\0' && count < capacity) {
        while (IsSpace(*p)) ++p;
        if (*p == '\0') break;
        words[count++] = p;
        while (*p != '\0' && !IsSpace(*p)) ++p;
        if (*p != '\0') *p++ = '\0';
    }
    return count;
}

static int HexDigitValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// Decimal or 0x-hex, must fit in 32 bits.
static bool ParseNumber(const char* text, uint32_t* out) {
    uint32_t base = 10;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        base = 16;
        text += 2;
    }
    if (*text == '\0') return false;

    uint32_t value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        int digit = HexDigitValue(*p);
        if (digit < 0 || (uint32_t)digit >= base) return false;
        if (value > (UINT32_MAX - (uint32_t)digit) / base) return false;
        value = value * base + (uint32_t)digit;
    }
    *out = value;
    return true;
}

// Hex string without spaces, "-" = empty.
static bool ParseHex(const char* text, uint8_t* out, size_t capacity, size_t* outLen) {
    if (strcmp(text, "-") == 0) {
        *outLen = 0;
        return true;
    }
    size_t chars = strlen(text);
    if (chars == 0 || chars % 2 != 0 || chars / 2 > capacity) return false;
    for (size_t i = 0; i < chars / 2; ++i) {
        int high = HexDigitValue(text[2 * i]);
        int low = HexDigitValue(text[2 * i + 1]);
        if (high < 0 || low < 0) return false;
        out[i] = (uint8_t)((high << 4) | low);
    }
    *outLen = chars / 2;
    return true;
}

static bool ParseAddr7(const char* text, uint8_t* out) {
    uint32_t value;
    if (!ParseNumber(text, &value) || value > 0x7F) return false;
    *out = (uint8_t)value;
    return true;
}

// Read length of an I2C transfer: 1 .. 255 bytes.
static bool ParseReadLen(const char* text, size_t* out) {
    uint32_t value;
    if (!ParseNumber(text, &value) || value == 0 || value > kMaxPayload) return false;
    *out = value;
    return true;
}

// <data bits 5-9><parity N|E|O><stop bits 1|2>, e.g. "8N1"
static bool ParseFormat(const char* text, uint8_t* dataBits, char* parity, uint8_t* stopBits) {
    if (strlen(text) != 3) return false;
    if (text[0] < '5' || text[0] > '9') return false;
    if (text[1] != 'N' && text[1] != 'E' && text[1] != 'O') return false;
    if (text[2] != '1' && text[2] != '2') return false;
    *dataBits = (uint8_t)(text[0] - '0');
    *parity = text[1];
    *stopBits = (uint8_t)(text[2] - '0');
    return true;
}

// Waits up to timeoutMs for take() to deliver; keeps the hardware layer polled meanwhile.
static BtHwResult WaitAndTake(TakeFn take, uint32_t timeoutMs, size_t* outLen) {
    const uint32_t start = BtHwMillis();
    for (;;) {
        BtHwPoll();
        BtHwResult result = take(payload, sizeof(payload), outLen);
        if (result != kBtHwTimeout) return result;
        if (BtHwMillis() - start >= timeoutMs) return kBtHwTimeout;
    }
}

static void ReplyTaken(BtHwResult result, size_t len, const char* what) {
    if (result == kBtHwOk) {
        ReplyOkHex(payload, len);
    } else {
        ReplyHw(result, what);
    }
}

// ---------------------------------------------------------------------------
// commands (words[0] is the command)
// ---------------------------------------------------------------------------

static void CmdPing(char* words[], size_t count) {
    (void)words;
    (void)count;
    ReplyOkText(BtHwId());
}

static void CmdReset(char* words[], size_t count) {
    (void)words;
    (void)count;
    BtHwReset();
    ReplyOk();
}

static void CmdI2cSpeed(char* words[], size_t count) {
    uint32_t hz;
    if (count < 2 || !ParseNumber(words[1], &hz) || hz == 0) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: I2C_SPEED <hz>");
        return;
    }
    ReplyHw(BtHwI2cSetSpeed(hz), "speed not supported");
}

static void CmdI2cSlaveArm(char* words[], size_t count) {
    uint8_t addr;
    size_t len = 0;
    if (count < 2 || !ParseAddr7(words[1], &addr)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: I2C_SLAVE_ARM <addr> [hex]");
        return;
    }
    if (count >= 3 && !ParseHex(words[2], payload, sizeof(payload), &len)) {
        ReplyErr(BT_ERR_BAD_ARG, "bad hex data");
        return;
    }
    ReplyHw(BtHwI2cSlaveArm(addr, payload, len), "reply data too long");
}

static void CmdI2cSlaveFetch(char* words[], size_t count) {
    uint32_t timeoutMs;
    if (count < 2 || !ParseNumber(words[1], &timeoutMs)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: I2C_SLAVE_FETCH <timeout_ms>");
        return;
    }
    size_t len = 0;
    BtHwResult result = WaitAndTake(BtHwI2cSlaveTake, timeoutMs, &len);
    ReplyTaken(result, len, "no I2C write received");
}

static void CmdI2cMasterWrite(char* words[], size_t count) {
    uint8_t addr;
    size_t len;
    if (count < 3 || !ParseAddr7(words[1], &addr) || !ParseHex(words[2], payload, sizeof(payload), &len)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: I2C_MASTER_WRITE <addr> <hex>");
        return;
    }
    ReplyHw(BtHwI2cMasterWrite(addr, payload, len), "i2c write");
}

static void CmdI2cMasterRead(char* words[], size_t count) {
    uint8_t addr;
    size_t len;
    if (count < 3 || !ParseAddr7(words[1], &addr) || !ParseReadLen(words[2], &len)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: I2C_MASTER_READ <addr> <len 1-255>");
        return;
    }
    BtHwResult result = BtHwI2cMasterRead(addr, payload, len);
    ReplyTaken(result, len, "i2c read");
}

static void CmdRs485Config(char* words[], size_t count) {
    uint32_t baud;
    uint8_t dataBits;
    char parity;
    uint8_t stopBits;
    const char* format = "8N1";
    if (count >= 3) format = words[2];
    if (count < 2 || !ParseNumber(words[1], &baud) || baud == 0 ||
        !ParseFormat(format, &dataBits, &parity, &stopBits)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: RS485_CONFIG <baud> [fmt]");
        return;
    }
    ReplyHw(BtHwRs485Config(baud, dataBits, parity, stopBits), "line setting not supported");
}

static void CmdRs485RxArm(char* words[], size_t count) {
    (void)words;
    (void)count;
    BtHwRs485RxArm();
    ReplyOk();
}

static void CmdRs485Send(char* words[], size_t count) {
    size_t len;
    if (count < 2 || !ParseHex(words[1], payload, sizeof(payload), &len)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: RS485_SEND <hex>");
        return;
    }
    ReplyHw(BtHwRs485Send(payload, len), "rs485 send");
}

static void CmdRs485RxFetch(char* words[], size_t count) {
    uint32_t timeoutMs;
    if (count < 2 || !ParseNumber(words[1], &timeoutMs)) {
        ReplyErr(BT_ERR_BAD_ARG, "usage: RS485_RX_FETCH <timeout_ms>");
        return;
    }
    size_t len = 0;
    BtHwResult result = WaitAndTake(BtHwRs485Take, timeoutMs, &len);
    ReplyTaken(result, len, "no RS485 frame received");
}

typedef void (*CommandFn)(char* words[], size_t count);

typedef struct {
    const char* name;
    CommandFn run;
} Command;

static const Command kCommands[] = {
    {BT_CMD_PING, CmdPing},
    {BT_CMD_RESET, CmdReset},
    {BT_CMD_I2C_SPEED, CmdI2cSpeed},
    {BT_CMD_I2C_SLAVE_ARM, CmdI2cSlaveArm},
    {BT_CMD_I2C_SLAVE_FETCH, CmdI2cSlaveFetch},
    {BT_CMD_I2C_MASTER_WRITE, CmdI2cMasterWrite},
    {BT_CMD_I2C_MASTER_READ, CmdI2cMasterRead},
    {BT_CMD_RS485_CONFIG, CmdRs485Config},
    {BT_CMD_RS485_RX_ARM, CmdRs485RxArm},
    {BT_CMD_RS485_SEND, CmdRs485Send},
    {BT_CMD_RS485_RX_FETCH, CmdRs485RxFetch},
};

static void Execute(char* text) {
    char* words[kMaxWords];
    size_t count = SplitWords(text, words, kMaxWords);
    if (count == 0) {
        ReplyErr(BT_ERR_BAD_CMD, "empty line");
        return;
    }
    for (size_t i = 0; i < sizeof(kCommands) / sizeof(kCommands[0]); ++i) {
        if (strcmp(words[0], kCommands[i].name) == 0) {
            kCommands[i].run(words, count);
            return;
        }
    }
    ReplyErr(BT_ERR_BAD_CMD, words[0]);
}

// ---------------------------------------------------------------------------

void BtCmdInit(BtWriteFn write) {
    writeFn = write;
    lineLen = 0;
    lineOverflow = false;
}

void BtCmdFeed(char c) {
    if (c == '\n') {
        if (lineOverflow) {
            ReplyErr(BT_ERR_BAD_ARG, "line too long");
        } else {
            line[lineLen] = '\0';
            Execute(line);
        }
        lineLen = 0;
        lineOverflow = false;
        return;
    }
    if (c == '\r') return;
    if (lineLen + 1 < sizeof(line)) {
        line[lineLen++] = c;
    } else {
        lineOverflow = true;
    }
}
