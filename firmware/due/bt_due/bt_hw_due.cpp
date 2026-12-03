// bt_hw.h for the Arduino DUE (SAM core 1.6.12): Wire as I2C, Serial1 + a direction pin as RS485.
// Not verified on real hardware yet.

#include <Arduino.h>
#include <Wire.h>
#include <bt_hw.h>

#include "bt_due_config.h"

namespace {

const size_t kWireBufferLength = BUFFER_LENGTH;  // SAM Wire: 32 bytes per transfer
const size_t kFrameCapacity = 255;               // longest RS485 frame of the protocol
const uint32_t kQuickTimeoutMs = 20;
const uint32_t kMinIdleUs = 2000;
const uint32_t kIdleChars = 10;  // a frame ends after this many character times of silence

// ---- I2C state
bool slaveMode = false;
uint8_t slaveReply[kWireBufferLength];
size_t slaveReplyLen = 0;
volatile bool slaveHasRx = false;  // written in the TWI interrupt
volatile size_t slaveRxLen = 0;
volatile uint8_t slaveRx[kWireBufferLength];

// ---- RS485 state
bool rs485Started = false;
bool rxArmed = false;
bool inFrame = false;
bool frameReady = false;
bool frameOverflow = false;
uint8_t frame[kFrameCapacity];
size_t frameLen = 0;
uint32_t lastByteUs = 0;
uint32_t idleUs = kMinIdleUs;

// ---- I2C -------------------------------------------------------------------

// TWI interrupt: the master finished writing to us (STOP or repeated START).
void OnSlaveReceive(int count) {
    (void)count;
    size_t len = 0;
    while (Wire.available() > 0 && len < kWireBufferLength) {
        slaveRx[len++] = static_cast<uint8_t>(Wire.read());
    }
    slaveRxLen = len;
    slaveHasRx = true;
}

// TWI interrupt: the master starts reading from us. Bytes past slaveReplyLen go out as 'x' (SAM Wire behavior).
void OnSlaveRequest() { Wire.write(slaveReply, slaveReplyLen); }

void ClearSlaveState() {
    noInterrupts();
    slaveHasRx = false;
    slaveRxLen = 0;
    interrupts();
    slaveReplyLen = 0;
}

void BecomeMaster() {
    if (!slaveMode) return;
    Wire.begin();  // TWI_ConfigureMaster: software reset, slave mode off, keeps the clock from setClock()
    slaveMode = false;
    ClearSlaveState();
}

// Address-only write (SMBus quick command). SAM Wire cannot do this: endTransmission() always sends one byte.
BtHwResult QuickWrite(uint8_t addr) {
    Twi* twi = WIRE_INTERFACE;
    twi->TWI_MMR = TWI_MMR_DADR(addr);  // MREAD = 0 (write), no internal address
    twi->TWI_IADR = 0;
    twi->TWI_CR = TWI_CR_QUICK;

    bool nack = false;
    const uint32_t start = millis();
    for (;;) {
        const uint32_t sr = twi->TWI_SR;  // reading clears NACK, so collect it on every read
        if ((sr & TWI_SR_NACK) != 0) nack = true;
        if ((sr & TWI_SR_TXCOMP) != 0) break;
        if (millis() - start > kQuickTimeoutMs) return kBtHwError;
    }
    if (nack) return kBtHwNack;
    return kBtHwOk;
}

// ---- RS485 -----------------------------------------------------------------

void ClearFrame() {
    inFrame = false;
    frameReady = false;
    frameOverflow = false;
    frameLen = 0;
}

void DropReceived() {
    while (Serial1.available() > 0) Serial1.read();
}

void StartRs485(uint32_t baud, uint32_t bitsPerChar) {
    // end() waits for TXEMPTY, which never comes while the USART clock is still off (before the first begin()).
    if (rs485Started) Serial1.end();
    Serial1.begin(baud);  // 8N1
    rs485Started = true;
    const uint32_t charUs = (bitsPerChar * 1000000UL + baud - 1) / baud;
    idleUs = charUs * kIdleChars;
    if (idleUs < kMinIdleUs) idleUs = kMinIdleUs;
    DropReceived();
    ClearFrame();
}

}  // namespace

// ---------------------------------------------------------------------------
// bt_hw.h
// ---------------------------------------------------------------------------

const char* BtHwId(void) { return "BT-DUE/0.1.0-basic"; }

uint32_t BtHwMillis(void) { return millis(); }

void BtHwPoll(void) {
    while (Serial1.available() > 0) {
        const uint8_t b = static_cast<uint8_t>(Serial1.read());
        if (!rxArmed || frameReady) continue;  // nobody listening, or the last frame is not fetched yet: drop
        if (frameLen < kFrameCapacity) {
            frame[frameLen++] = b;
        } else {
            frameOverflow = true;
        }
        inFrame = true;
        lastByteUs = micros();
    }
    if (inFrame && micros() - lastByteUs >= idleUs) {
        inFrame = false;
        frameReady = true;
    }
}

void BtHwReset(void) {
    pinMode(kRs485DirPin, OUTPUT);
    digitalWrite(kRs485DirPin, LOW);  // receive

    Wire.begin();
    Wire.setClock(kI2cDefaultHz);
    slaveMode = false;
    ClearSlaveState();

    rxArmed = false;
    StartRs485(kRs485DefaultBaud, 10);
}

// ---- I2C

BtHwResult BtHwI2cSetSpeed(uint32_t hz) {
    if (hz < kI2cMinHz || hz > kI2cMaxHz) return kBtHwBadArg;
    Wire.setClock(hz);
    return kBtHwOk;
}

BtHwResult BtHwI2cSlaveArm(uint8_t addr, const uint8_t* reply, size_t replyLen) {
    if (replyLen > kWireBufferLength) return kBtHwBadArg;
    ClearSlaveState();
    memcpy(slaveReply, reply, replyLen);
    slaveReplyLen = replyLen;
    Wire.begin(addr);
    Wire.onReceive(OnSlaveReceive);
    Wire.onRequest(OnSlaveRequest);
    slaveMode = true;
    return kBtHwOk;
}

BtHwResult BtHwI2cSlaveTake(uint8_t* out, size_t capacity, size_t* outLen) {
    noInterrupts();
    if (!slaveHasRx) {
        interrupts();
        return kBtHwTimeout;
    }
    size_t len = slaveRxLen;
    if (len > capacity) len = capacity;
    for (size_t i = 0; i < len; ++i) out[i] = slaveRx[i];
    slaveHasRx = false;
    interrupts();
    *outLen = len;
    return kBtHwOk;
}

BtHwResult BtHwI2cMasterWrite(uint8_t addr, const uint8_t* data, size_t len) {
    if (len > kWireBufferLength) return kBtHwBadArg;
    BecomeMaster();
    if (len == 0) return QuickWrite(addr);

    Wire.beginTransmission(addr);
    Wire.write(data, len);
    const uint8_t error = Wire.endTransmission();
    if (error == 0) return kBtHwOk;
    if (error == 2 || error == 3) return kBtHwNack;  // 2: address (or first byte), 3: data byte
    return kBtHwError;
}

BtHwResult BtHwI2cMasterRead(uint8_t addr, uint8_t* out, size_t len) {
    if (len == 0 || len > kWireBufferLength) return kBtHwBadArg;
    BecomeMaster();
    const uint8_t got = Wire.requestFrom(addr, static_cast<uint8_t>(len));
    for (size_t i = 0; i < got; ++i) out[i] = static_cast<uint8_t>(Wire.read());
    if (got == 0) return kBtHwNack;  // SAM Wire stops at the address NACK and returns 0
    if (got != len) return kBtHwError;
    return kBtHwOk;
}

// ---- RS485

BtHwResult BtHwRs485Config(uint32_t baud, uint8_t dataBits, char parity, uint8_t stopBits) {
    // First round: 8N1 only (see docs/OPEN_ITEMS.md).
    if (dataBits != 8 || parity != 'N' || stopBits != 1) return kBtHwBadArg;
    if (baud < kRs485MinBaud || baud > VARIANT_MCK / 16) return kBtHwBadArg;
    StartRs485(baud, 10);
    return kBtHwOk;
}

void BtHwRs485RxArm(void) {
    DropReceived();
    ClearFrame();
    rxArmed = true;
}

BtHwResult BtHwRs485Send(const uint8_t* data, size_t len) {
    digitalWrite(kRs485DirPin, HIGH);  // driver on, receiver off (DE and /RE tied)
    Serial1.write(data, len);
    Serial1.flush();  // SAM core: waits until the shift register is empty (TXEMPTY)
    digitalWrite(kRs485DirPin, LOW);

    // Half duplex: whatever the floating receiver picked up while we were sending is not a frame.
    DropReceived();
    ClearFrame();
    return kBtHwOk;
}

BtHwResult BtHwRs485Take(uint8_t* out, size_t capacity, size_t* outLen) {
    if (!frameReady) return kBtHwTimeout;
    if (frameOverflow || frameLen > capacity) {
        ClearFrame();
        return kBtHwError;
    }
    memcpy(out, frame, frameLen);
    *outLen = frameLen;
    ClearFrame();
    return kBtHwOk;
}
