#include "url.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool ieq(const char *a, size_t n, const char *lit)
{
  return strlen(lit) == n && strncasecmp(a, lit, n) == 0;
}

bool url_parse(const char *url, UrlParts &out)
{
  memset(&out, 0, sizeof(out));
  if (!url) return false;
  const char *sep = strstr(url, "://");
  if (!sep) return false;
  size_t sl = (size_t)(sep - url);
  if (ieq(url, sl, "https")) { out.tls = true; out.ws = false; }
  else if (ieq(url, sl, "http")) { out.tls = false; out.ws = false; }
  else if (ieq(url, sl, "wss")) { out.tls = true; out.ws = true; }
  else if (ieq(url, sl, "ws")) { out.tls = false; out.ws = true; }
  else return false;

  const char *a = sep + 3;
  const char *end = a;
  while (*end && *end != '/' && *end != '?' && *end != '#') end++;
  const char *colon = nullptr;
  for (const char *p = a; p < end; p++)
  {
    if (*p == '@' || *p == '[' || *p == ']') return false;
    if (*p == ':') colon = p;
  }
  const char *hostEnd = colon ? colon : end;
  size_t hl = (size_t)(hostEnd - a);
  if (hl == 0 || hl >= sizeof(out.host)) return false;
  for (size_t i = 0; i < hl; i++)
  {
    char c = a[i];
    if (!(isalnum((unsigned char)c) || c == '.' || c == '-')) return false;
    out.host[i] = (char)tolower((unsigned char)c);
  }
  out.host[hl] = 0;

  out.port = out.tls ? 443 : 80;
  if (colon)
  {
    const char *d = colon + 1;
    if (d == end || end - d > 5) return false;
    uint32_t p = 0;
    for (; d < end; d++)
    {
      if (!isdigit((unsigned char)*d)) return false;
      p = p * 10 + (uint32_t)(*d - '0');
    }
    if (p == 0 || p > 65535) return false;
    out.port = (uint16_t)p;
  }

  if (*end == '#') end = end + strlen(end); // fragment never goes on the wire
  if (*end == 0) strcpy(out.path, "/");
  else
  {
    const char *frag = strchr(end, '#');
    size_t pl = frag ? (size_t)(frag - end) : strlen(end);
    if (pl >= sizeof(out.path)) return false;
    if (*end == '?')
    {
      if (pl + 1 >= sizeof(out.path)) return false;
      out.path[0] = '/';
      memcpy(out.path + 1, end, pl);
      out.path[pl + 1] = 0;
    }
    else
    {
      memcpy(out.path, end, pl);
      out.path[pl] = 0;
    }
  }
  return true;
}

bool url_is_private_ipv4(const char *host)
{
  int o[4];
  const char *p = host;
  for (int i = 0; i < 4; i++)
  {
    if (!isdigit((unsigned char)*p)) return false;
    const char *s = p;
    int v = 0;
    while (isdigit((unsigned char)*p))
    {
      v = v * 10 + (*p - '0');
      if (v > 255) return false;
      p++;
    }
    if (p - s > 1 && *s == '0') return false; // no leading zeros (octal ambiguity)
    if (p - s > 3) return false;
    o[i] = v;
    if (i < 3)
    {
      if (*p != '.') return false;
      p++;
    }
  }
  if (*p != 0) return false;
  if (o[0] == 10) return true;
  if (o[0] == 172 && o[1] >= 16 && o[1] <= 31) return true;
  return o[0] == 192 && o[1] == 168;
}

bool url_policy_ok(const UrlParts &u)
{
  if (u.tls) return true;
#ifdef DEV_ALLOW_PLAINTEXT_LAN
  return url_is_private_ipv4(u.host);
#else
  return false;
#endif
}

ServerUrlCheck url_normalize_server(const char *in, char *out, size_t cap)
{
  if (!in || !cap) return SRV_SYNTAX;
  while (*in == ' ') in++;
  char buf[128];
  size_t n = strlen(in);
  while (n && in[n - 1] == ' ') n--;
  bool hasScheme = strstr(in, "://") != nullptr;
  const char *prefix = hasScheme ? "" : "https://";
  if (n == 0 || strlen(prefix) + n >= sizeof(buf)) return SRV_SYNTAX;
  snprintf(buf, sizeof(buf), "%s%.*s", prefix, (int)n, in);
  UrlParts u;
  if (!url_parse(buf, u) || u.ws || strcmp(u.path, "/") != 0) return SRV_SYNTAX;
  if (!url_policy_ok(u)) return SRV_POLICY;
  int w = snprintf(out, cap, "%s://%s:%u", u.tls ? "https" : "http", u.host, (unsigned)u.port);
  return (w > 0 && (size_t)w < cap) ? SRV_OK : SRV_SYNTAX;
}
