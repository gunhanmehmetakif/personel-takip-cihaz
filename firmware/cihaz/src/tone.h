/*******************************************************************************
 * tone.h - beeps through the MAX98357A, played by its own core-0 task so a
 * 140 ms beep never stalls NFC polling.
 *
 *   MAX98357A BCLK -> IO9 (P2)   LRC -> IO14 (P2)   DIN -> IO16 (P3)   VIN 5V
 *
 * The on-board NS4168 (IO2/41/42) is not used; main.cpp parks those pins low.
 * The I2S clocks run only while a tone plays: with BCLK gone the MAX98357A
 * drops into standby and an idle amp makes no hiss.
 ******************************************************************************/
#pragma once
#include <stdint.h>

enum ToneKind : uint8_t
{
  TONE_READ, // short tick: card read, answer pending
  TONE_IN,   // spoken "Hos geldin": check-in recorded
  TONE_OUT,  // spoken "Gule gule": check-out recorded
  TONE_ERR,  // low single tone: inactive staff / unusable card / conflict
  TONE_BIRTHDAY, // birthday song (13.26 s clip)
  TONE_UNKNOWN,  // spoken "kimsin sen" clip (4.87 s): unknown card
};

void tone_begin();
void tone_play(ToneKind kind);
void tone_set_enabled(bool on);
void tone_set_volume(uint8_t percent); // 0-100
// Ends the playing sound at once (I2S stops, amp parks). Thread-safe. tone_play() also cuts the playing sound.
void tone_stop();
