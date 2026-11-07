/*******************************************************************************
 * qr.h - the phone check-in QR on the idle screen (contract section 3).
 *
 * Content: <qrBaseUrl><deviceId>.<window>.<sig>, signed offline with HMAC-SHA256
 * over the decoded qrSecret. Drawn into ui_qr_area() (162 px). Without clock,
 * pairing, secret, server link or with the server's qr switch off, a fixed dummy
 * QR is shown dimmed (the idle screen's own overlay and caption explain it).
 * Main loop task only. qrSecret and the signature are never printed.
 ******************************************************************************/
#pragma once

void qr_begin();
void qr_tick();
