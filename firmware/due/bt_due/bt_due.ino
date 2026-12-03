// BoardInterfaceTest firmware for the Arduino DUE (test board side).
// Answers the PC text protocol (docs/PROTOCOL.md) on the programming port.
// The protocol handling is in the shared bt_common library (firmware/common), the DUE hardware in bt_hw_due.cpp.
// Wiring and build steps: firmware/README.md

#include <bt_cmd.h>
#include <bt_hw.h>

#include "bt_due_config.h"

static void WriteToPc(const char* text, size_t len) { Serial.write(reinterpret_cast<const uint8_t*>(text), len); }

void setup() {
    Serial.begin(kPcBaud);
    BtHwReset();
    BtCmdInit(WriteToPc);
}

void loop() {
    while (Serial.available() > 0) {
        BtCmdFeed(static_cast<char>(Serial.read()));
    }
    BtHwPoll();
}
