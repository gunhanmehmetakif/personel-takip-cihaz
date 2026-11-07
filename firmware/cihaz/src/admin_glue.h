/*******************************************************************************
 * admin_glue.h - the device side of the admin screens (ui_admin.cpp): PIN
 * check with the lockout rule of contract 2.5, menu actions, brightness /
 * volume with lazy NVS saving, the info page. Main loop task only.
 ******************************************************************************/
#pragma once

void admin_glue_begin(); // after ui_build() and settings_load(): registers the hooks with admin_begin()
void admin_glue_tick();  // main loop: admin_tick(), lazy settings save, delayed restart
