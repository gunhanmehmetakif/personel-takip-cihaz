// diag.h - boot / heap diagnostics for the status report.
#pragma once
#include <stdint.h>

// "power" / "software" / "panic" / "watchdog" / "brownout" / "other"; read once on first call.
const char *diag_reset_reason();
// Lowest internal free heap since boot, bytes.
uint32_t diag_min_free_heap();
