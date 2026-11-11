#include "settings.h"
#include <Preferences.h>
#include <string.h>
#include "attendance.h"
#include "roster.h"

Settings g_set;

static const char *NS = "cfg";

static void getStr(Preferences &p, const char *key, char *dst, size_t cap)
{
  dst[0] = 0;
  if (p.isKey(key)) p.getString(key, dst, cap);
}

static void putStr(Preferences &p, const char *key, const char *v)
{
  if (v[0]) p.putString(key, v);
  else p.remove(key);
}

static void defaults()
{
  memset(&g_set, 0, sizeof(g_set));
  g_set.brightness = 80;
  g_set.volume = 60;
  g_set.resultScreenSec = 3;
  g_set.qrEnabled = true;
  g_set.qrPeriodSec = 20;
  g_set.pinLen = 4;
}

void settings_load()
{
  defaults();
  Preferences p;
  if (!p.begin(NS, true)) return;
  getStr(p, "ssid", g_set.ssid, sizeof(g_set.ssid));
  getStr(p, "pass", g_set.pass, sizeof(g_set.pass));
  getStr(p, "server", g_set.server, sizeof(g_set.server));
  getStr(p, "devId", g_set.deviceId, sizeof(g_set.deviceId));
  getStr(p, "devName", g_set.deviceName, sizeof(g_set.deviceName));
  getStr(p, "token", g_set.token, sizeof(g_set.token));
  getStr(p, "qrSecret", g_set.qrSecret, sizeof(g_set.qrSecret));
  getStr(p, "wsUrl", g_set.wsUrl, sizeof(g_set.wsUrl));
  getStr(p, "qrBase", g_set.qrBaseUrl, sizeof(g_set.qrBaseUrl));
  g_set.paired = g_set.deviceId[0] && g_set.token[0] && g_set.wsUrl[0];

  g_set.stateVersion = p.getUInt("stVer", 0);
  getStr(p, "dispName", g_set.displayName, sizeof(g_set.displayName));
  g_set.brightness = p.getUChar("bri", g_set.brightness);
  g_set.volume = p.getUChar("vol", g_set.volume);
  g_set.resultScreenSec = p.getUChar("resSec", g_set.resultScreenSec);
  g_set.qrEnabled = p.getBool("qrEn", g_set.qrEnabled);
  g_set.qrPeriodSec = p.getUChar("qrPer", g_set.qrPeriodSec);
  getStr(p, "pinSalt", g_set.pinSalt, sizeof(g_set.pinSalt));
  getStr(p, "pinHash", g_set.pinHash, sizeof(g_set.pinHash));
  g_set.pinLen = p.getUChar("pinLen", g_set.pinLen);
  getStr(p, "fwLat", g_set.fwLatest, sizeof(g_set.fwLatest));
  getStr(p, "fwMin", g_set.fwMin, sizeof(g_set.fwMin));
  p.end();
  if (g_set.pinLen < 4 || g_set.pinLen > 6) g_set.pinLen = 4;
  if (g_set.brightness > 100) g_set.brightness = 100;
  if (g_set.volume > 100) g_set.volume = 100;
  if (g_set.resultScreenSec < 1 || g_set.resultScreenSec > 10) g_set.resultScreenSec = 3;
}

void settings_save_wifi()
{
  Preferences p;
  if (!p.begin(NS, false)) return;
  putStr(p, "ssid", g_set.ssid);
  putStr(p, "pass", g_set.pass);
  p.end();
}

void settings_save_server()
{
  roster_clear();
  att_clear();
  Preferences p;
  if (!p.begin(NS, false)) return;
  putStr(p, "server", g_set.server);
  p.end();
}

void settings_save_pairing()
{
  Preferences p;
  if (!p.begin(NS, false)) return;
  putStr(p, "devId", g_set.deviceId);
  putStr(p, "devName", g_set.deviceName);
  putStr(p, "token", g_set.token);
  putStr(p, "qrSecret", g_set.qrSecret);
  putStr(p, "wsUrl", g_set.wsUrl);
  putStr(p, "qrBase", g_set.qrBaseUrl);
  p.end();
  g_set.paired = g_set.deviceId[0] && g_set.token[0] && g_set.wsUrl[0];
}

void settings_clear_pairing()
{
  roster_clear();
  att_clear();
  g_set.deviceId[0] = g_set.deviceName[0] = g_set.token[0] = g_set.qrSecret[0] = 0;
  g_set.wsUrl[0] = g_set.qrBaseUrl[0] = 0;
  g_set.stateVersion = 0;
  g_set.pinSalt[0] = g_set.pinHash[0] = 0;
  g_set.pinLen = 4;
  g_set.paired = false;
  Preferences p;
  if (!p.begin(NS, false)) return;
  static const char *keys[] = {"devId", "devName", "token", "qrSecret", "wsUrl", "qrBase", "stVer", "pinSalt", "pinHash", "pinLen"};
  for (const char *k : keys) p.remove(k);
  p.end();
}

bool settings_clear_all()
{
  roster_clear();
  att_clear();
  Preferences p;
  bool ok = p.begin(NS, false) && p.clear();
  p.end();
  defaults();
  return ok;
}

void settings_save_state()
{
  Preferences p;
  if (!p.begin(NS, false)) return;
  p.putUInt("stVer", g_set.stateVersion);
  putStr(p, "dispName", g_set.displayName);
  p.putUChar("bri", g_set.brightness);
  p.putUChar("vol", g_set.volume);
  p.putUChar("resSec", g_set.resultScreenSec);
  p.putBool("qrEn", g_set.qrEnabled);
  p.putUChar("qrPer", g_set.qrPeriodSec);
  putStr(p, "pinSalt", g_set.pinSalt);
  putStr(p, "pinHash", g_set.pinHash);
  p.putUChar("pinLen", g_set.pinLen);
  putStr(p, "fwLat", g_set.fwLatest);
  putStr(p, "fwMin", g_set.fwMin);
  p.end();
}
