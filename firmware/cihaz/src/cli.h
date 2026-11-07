/*******************************************************************************
 * cli.h - serial console. Setup now lives on the touchscreen (ui_setup.cpp); the
 * commands below marked (dev) exist only in the dev build (DEV_ALLOW_PLAINTEXT_LAN).
 *
 *   wifi <ssid>        (dev) then the password on the next line (never echoed or logged)
 *   server <url>       (dev) http://192.168.1.20:8080 (private IPv4) or https://host
 *   pair <8 digits>    (dev) pairing code from the panel
 *   unpair             (dev) forget the pairing
 *   wsstest <wss url>  (dev) TLS + certificate bundle check against a public echo server
 *   ui open|close setup|wifi|pair|server   (dev) open the setup flow pages
 *   status             connection / time / queue summary (no secrets)
 *   a / t / e / T<yyyy-mm-dd hh:mm:ss>   bench: ack whole queue / beeps / set DS3231
 ******************************************************************************/
#pragma once

void cli_begin(bool queueOk);
void cli_poll();
