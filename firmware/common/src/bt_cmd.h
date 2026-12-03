#pragma once

// Board-side handler of the PC text protocol (docs/PROTOCOL.md), shared by every board firmware.
// It only parses commands and formats replies; the board specific work goes through bt_hw.h.
//
// Usage (main loop):
//   BtCmdInit(WriteToPc);
//   while (a byte arrived from the PC) BtCmdFeed(byte);
//   BtHwPoll();

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Writes len bytes to the PC control port.
typedef void (*BtWriteFn)(const char* text, size_t len);

void BtCmdInit(BtWriteFn write);

// Feed one byte received from the PC. A complete line ('\n', optional '\r') is executed at once and answered with
// exactly one reply line.
void BtCmdFeed(char c);

#ifdef __cplusplus
}
#endif
