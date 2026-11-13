// See pn532.h for the wiring table.
#include "pn532.h"

void Pn532::pinsInit()
{
  if (_rstPin >= 0)
  {
    pinMode(_rstPin, OUTPUT_OPEN_DRAIN);
    digitalWrite(_rstPin, HIGH);
  }
  if (_irqPin >= 0) pinMode(_irqPin, INPUT_PULLUP);
}

void Pn532::hwReset()
{
  if (_rstPin < 0) return;
  pinMode(_rstPin, OUTPUT_OPEN_DRAIN);
  digitalWrite(_rstPin, LOW);
  delay(10);
  digitalWrite(_rstPin, HIGH);
  delay(10);
}

bool Pn532::resetWired()
{
  if (_rstPin < 0) return _resetWired = false;
  digitalWrite(_rstPin, LOW);
  delay(5);
  _resetWired = !present();
  digitalWrite(_rstPin, HIGH);
  delay(10);
  return _resetWired;
}

bool Pn532::present()
{
  _w.beginTransmission(ADDR);
  return _w.endTransmission() == 0;
}

bool Pn532::ready()
{
  if (_w.requestFrom((uint16_t)ADDR, (size_t)1, true) != 1) return false;
  return (_w.read() & 1) != 0;
}

bool Pn532::waitReady(uint32_t timeoutMs)
{
  uint32_t t0 = millis();
  if (_useIrq)
  {
    do
    {
      if (digitalRead(_irqPin) == LOW)
      {
        _irqMisses = 0;
        return true;
      }
      delay(1);
    } while (millis() - t0 < timeoutMs);
    bool statusReady = ready();
    if (statusReady && ++_irqMisses >= 3)
    {
      _useIrq = false;
      _irqMisses = 0;
      Serial.println("pn532: IRQ yanit vermiyor, yoklamaya donuldu");
    }
    return statusReady;
  }
  if (_detectingIrq)
  {
    // Watch the pin before any status read: reading the status byte releases IRQ.
    uint32_t watch = timeoutMs < 60 ? timeoutMs : 60;
    while (millis() - t0 < watch)
    {
      if (digitalRead(_irqPin) == LOW)
      {
        _irqSeen = true;
        return true;
      }
      delay(1);
    }
  }
  do
  {
    if (ready()) return true;
    delay(12); // AN10449 2.4.3: status polling below 100 Hz
  } while (millis() - t0 < timeoutMs);
  return false;
}

bool Pn532::detectIrq()
{
  _useIrq = false;
  _irqMisses = 0;
  if (_irqPin < 0) return false;
  static const uint8_t cmd[] = {0x02};
  uint8_t resp[8];
  size_t respLen = 0;
  _detectingIrq = true;
  _irqSeen = false;
  int idlePin = digitalRead(_irqPin);
  int result = command(cmd, sizeof(cmd), resp, sizeof(resp), &respLen, 100);
  Serial.printf("pn532: irq pin bos=%d hazir=%d\n", idlePin, _irqSeen ? 0 : 1);
  _detectingIrq = false;
  _useIrq = result == PN_OK && _irqSeen;
  return _useIrq;
}

// Reads the status byte plus `want` bytes into _rx; returns how many arrived.
size_t Pn532::readRaw(size_t want)
{
  if (want + 1 > sizeof(_rx)) want = sizeof(_rx) - 1;
  size_t got = _w.requestFrom((uint16_t)ADDR, want + 1, true);
  size_t i = 0;
  while (i < got && _w.available()) _rx[i++] = (uint8_t)_w.read();
  return i;
}

int Pn532::command(const uint8_t *cmd, size_t cmdLen, uint8_t *resp, size_t respMax,
                   size_t *respLen, uint32_t timeoutMs)
{
  if (respLen) *respLen = 0;
  size_t len = 1 + cmdLen; // TFI + command + data
  if (len > 0xFE || len + 7 > sizeof(_tx)) return PN_ERR_BIG;

  size_t n = 0;
  _tx[n++] = 0x00;
  _tx[n++] = 0x00;
  _tx[n++] = 0xFF;
  _tx[n++] = (uint8_t)len;
  _tx[n++] = (uint8_t)(~len + 1);
  _tx[n++] = 0xD4;
  uint8_t sum = 0xD4;
  for (size_t i = 0; i < cmdLen; i++)
  {
    _tx[n++] = cmd[i];
    sum += cmd[i];
  }
  _tx[n++] = (uint8_t)(~sum + 1);
  _tx[n++] = 0x00;

  _w.beginTransmission(ADDR);
  _w.write(_tx, n);
  if (_w.endTransmission() != 0) return PN_ERR_WRITE;

  if (!waitReady(30)) return PN_ERR_NOACK;
  static const uint8_t ack[6] = {0x00, 0x00, 0xFF, 0x00, 0xFF, 0x00};
  if (readRaw(6) < 7 || memcmp(_rx + 1, ack, 6) != 0) return PN_ERR_NOACK;

  if (!waitReady(timeoutMs)) return PN_ERR_TIMEOUT;
  size_t want = respMax + 9; // preamble..LCS (5) + TFI/code (2) + DCS/postamble (2)
  size_t got = readRaw(want);
  if (got < 9) return PN_ERR_FRAME;

  const uint8_t *f = _rx + 1;
  if (f[0] != 0x00 || f[1] != 0x00 || f[2] != 0xFF) return PN_ERR_FRAME;
  uint8_t flen = f[3];
  if ((uint8_t)(flen + f[4]) != 0) return PN_ERR_FRAME;
  if (flen == 1 && f[5] == 0x7F) return PN_ERR_APP;
  if (flen < 2) return PN_ERR_FRAME;
  if ((size_t)flen + 7 > got - 1) return PN_ERR_BIG; // truncated by respMax
  uint8_t s = 0;
  for (size_t i = 0; i < flen; i++) s += f[5 + i];
  s += f[5 + flen];
  if (s != 0) return PN_ERR_FRAME;
  if (f[5] != 0xD5 || f[6] != (uint8_t)(cmd[0] + 1)) return PN_ERR_FRAME;

  size_t plen = flen - 2;
  if (plen > respMax) return PN_ERR_BIG;
  memcpy(resp, f + 7, plen);
  if (respLen) *respLen = plen;
  return PN_OK;
}
