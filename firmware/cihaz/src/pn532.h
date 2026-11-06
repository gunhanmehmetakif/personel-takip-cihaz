/*******************************************************************************
 * pn532.h - minimal PN532 I2C host-frame driver (no IRQ, no RESET pin).
 *
 * Wiring (P4 connector, DIP switches on I2C):
 *   PN532 SDA -> IO17 (Wire1)    PN532 SCL -> IO18 (Wire1)    VCC 3.3V, GND
 *   IRQ and RST are not connected; readiness is read from the I2C status byte.
 *
 * Why not Adafruit_PN532: its I2C constructor takes uint8_t irq/reset pins,
 * the reply of InListPassiveTarget (which carries the ATS) is not exposed, and
 * ISO-DEP / FeliCa need raw frames anyway.
 ******************************************************************************/
#pragma once
#include <Arduino.h>
#include <Wire.h>

enum Pn532Err : int
{
  PN_OK = 0,
  PN_ERR_WRITE = -1,   // no ACK on the I2C address
  PN_ERR_NOACK = -2,   // chip never acknowledged the command frame
  PN_ERR_TIMEOUT = -3, // no response frame in time
  PN_ERR_FRAME = -4,   // malformed frame / checksum
  PN_ERR_APP = -5,     // chip answered with its error frame (0x7F)
  PN_ERR_BIG = -6,     // frame does not fit
};

class Pn532
{
public:
  static const uint8_t ADDR = 0x24;

  explicit Pn532(TwoWire &wire) : _w(wire) {}

  bool present();

  // cmd[0] is the PN532 command code. On success resp holds the bytes after
  // the response code (0xD5, cmd+1) and *respLen their count.
  int command(const uint8_t *cmd, size_t cmdLen, uint8_t *resp, size_t respMax,
              size_t *respLen, uint32_t timeoutMs);

private:
  bool ready();
  bool waitReady(uint32_t timeoutMs);
  size_t readRaw(size_t want);

  TwoWire &_w;
  uint8_t _tx[64];
  uint8_t _rx[320];
};
