#pragma once

// DUE pin and port assignment. Change here if the wiring differs (see firmware/README.md).

#include <Arduino.h>

// PC control port: Serial = programming port (ATmega16U2). Must match the PC side --arduino-baud.
static const uint32_t kPcBaud = 115200;

// I2C: Wire = SDA pin 20, SCL pin 21 (1.5 kOhm pull-ups to 3.3 V on the board).

// RS485: Serial1 = TX1 pin 18, RX1 pin 19; transceiver DE and /RE tied together on this pin (HIGH = transmit).
static const uint8_t kRs485DirPin = 2;

static const uint32_t kI2cDefaultHz = 100000;
static const uint32_t kI2cMinHz = 10000;
static const uint32_t kI2cMaxHz = 400000;  // SAM3X TWI: standard and fast mode only

static const uint32_t kRs485DefaultBaud = 115200;
static const uint32_t kRs485MinBaud = 300;
