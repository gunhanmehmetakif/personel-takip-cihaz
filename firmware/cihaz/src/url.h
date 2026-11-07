/*******************************************************************************
 * url.h - minimal URL parsing and the transport policy of contract section 0.
 *
 * TLS (https / wss) is always allowed. Plaintext (http / ws) exists only in a
 * DEV_ALLOW_PLAINTEXT_LAN build and only towards a literal private IPv4 address.
 ******************************************************************************/
#pragma once
#include <stddef.h>
#include <stdint.h>

struct UrlParts
{
  bool tls;       // https / wss
  bool ws;        // ws / wss (else http / https)
  char host[64];
  uint16_t port;
  char path[96];  // starts with '/', may carry a query
};

// Syntax only: scheme://host[:port][/path]. No userinfo, no IPv6 literals.
bool url_parse(const char *url, UrlParts &out);

// 10/8, 172.16/12, 192.168/16, written as four plain decimal octets.
bool url_is_private_ipv4(const char *host);

// Transport policy. Always false for plaintext in a release build.
bool url_policy_ok(const UrlParts &u);

// Server base address typed by hand (setup screen / serial): a missing scheme means https://. Accepts only
// scheme://host[:port] with an empty path, writes the canonical "scheme://host:port" and applies the policy.
enum ServerUrlCheck : uint8_t
{
  SRV_OK,
  SRV_SYNTAX, // not a usable address
  SRV_POLICY, // well formed but the transport policy refuses it (plaintext)
};
ServerUrlCheck url_normalize_server(const char *in, char *out, size_t cap);
