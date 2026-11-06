/*******************************************************************************
 * cli.h - serial setup console (temporary until the touchscreen wizard, C2).
 *
 *   wifi <ssid>        then the password on the next line (never echoed or logged)
 *   server <url>       http://192.168.1.20:8080 (dev build, private IPv4) or https://host
 *   pair <8 digits>    pairing code from the panel
 *   unpair             forget the pairing
 *   status             connection / time / queue summary (no secrets)
 *   wsstest <wss url>  TLS + certificate bundle check against a public echo server
 *   a / t / e / T<yyyy-mm-dd hh:mm:ss>   bench: ack whole queue / beeps / set DS3231
 ******************************************************************************/
#pragma once

void cli_begin(bool queueOk);
void cli_poll();
