#pragma once

// Hardware layer that every board firmware implements (DUE: bt_due.ino, STM32: later).
// bt_cmd.c parses the PC protocol and calls only these functions, so it never touches a peripheral itself.
// All functions are called from the main loop, never from an interrupt.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    kBtHwOk = 0,
    kBtHwNack,     // I2C address or data byte not acknowledged      -> ERR NACK
    kBtHwTimeout,  // nothing received yet                            -> ERR TIMEOUT (after the fetch timeout)
    kBtHwBadArg,   // valid for the protocol, but not for this board  -> ERR BAD_ARG
    kBtHwError     // any other hardware failure                      -> ERR HW_ERROR
} BtHwResult;

// Firmware id answered to PING, without spaces.
const char* BtHwId(void);

uint32_t BtHwMillis(void);

// Background work that must run often (e.g. draining the RS485 receive FIFO, detecting the end of a frame).
// Called from the main loop and while a FETCH command waits.
void BtHwPoll(void);

// Back to the power-up state: I2C master at the default speed, no slave armed,
// RS485 at 115200 8N1, receiver not armed, all buffers empty.
void BtHwReset(void);

// ---- I2C (addresses are 7-bit)
BtHwResult BtHwI2cSetSpeed(uint32_t hz);
// Listen on addr; reply/replyLen is what the board answers when the master reads.
BtHwResult BtHwI2cSlaveArm(uint8_t addr, const uint8_t* reply, size_t replyLen);
// kBtHwOk and the bytes of the last master write since arming (or the last take), kBtHwTimeout if none yet.
BtHwResult BtHwI2cSlaveTake(uint8_t* out, size_t capacity, size_t* outLen);
// len == 0 is an address-only probe.
BtHwResult BtHwI2cMasterWrite(uint8_t addr, const uint8_t* data, size_t len);
BtHwResult BtHwI2cMasterRead(uint8_t addr, uint8_t* out, size_t len);

// ---- RS485
// dataBits 5-9, parity 'N' / 'E' / 'O', stopBits 1-2 (already checked by bt_cmd.c).
BtHwResult BtHwRs485Config(uint32_t baud, uint8_t dataBits, char parity, uint8_t stopBits);
// Start accepting frames; drops anything received before.
void BtHwRs485RxArm(void);
// Sends one frame and returns after the last bit left the line (driver enable handled here).
BtHwResult BtHwRs485Send(const uint8_t* data, size_t len);
// kBtHwOk and one complete frame, kBtHwTimeout if no complete frame yet, kBtHwError if it was too long.
BtHwResult BtHwRs485Take(uint8_t* out, size_t capacity, size_t* outLen);

#ifdef __cplusplus
}
#endif
