#include "diag.h"
#include <esp_heap_caps.h>
#include <esp_system.h>

const char *diag_reset_reason()
{
  static const char *s_reason = nullptr;
  if (!s_reason)
  {
    switch (esp_reset_reason())
    {
    case ESP_RST_POWERON:
    case ESP_RST_EXT:
    case ESP_RST_USB: s_reason = "power"; break;
    case ESP_RST_SW: s_reason = "software"; break;
    case ESP_RST_PANIC: s_reason = "panic"; break;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: s_reason = "watchdog"; break;
    case ESP_RST_BROWNOUT: s_reason = "brownout"; break;
    default: s_reason = "other"; break;
    }
  }
  return s_reason;
}

uint32_t diag_min_free_heap() { return (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL); }
