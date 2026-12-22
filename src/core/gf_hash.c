/*
 * gf_hash.c — FNV-1a 32-bit hashing plus stdio-free UTF-8 and number formatters.
 *
 * Usage:
 *   Provides gf_hash_bytes()/gf_hash_str()/gf_hash_u32() for widget ID scoping,
 *   UTF-8 decode/encode/erase helpers for rendering and gf_input_text(), and
 *   minimal int32/float formatting without linking stdio printf/snprintf.
 */

#include "gf_internal.h"

#define GF_FNV1A_OFFSET 2166136261u
#define GF_FNV1A_PRIME  16777619u

uint32_t gf_hash_bytes(const void* data, size_t len, uint32_t seed)
{
  const uint8_t* bytes = (const uint8_t*) data;
  uint32_t       h     = (seed == 0u) ? GF_FNV1A_OFFSET : seed;
  for (size_t i = 0; i < len; ++i) {
    h ^= (uint32_t) bytes[i];
    h *= GF_FNV1A_PRIME;
  }
  return h;
}

uint32_t gf_hash_str(const char* str, uint32_t seed)
{
  uint32_t h = (seed == 0u) ? GF_FNV1A_OFFSET : seed;
  if (!str) {
    return h;
  }
  for (const unsigned char* p = (const unsigned char*) str; *p != '\0'; ++p) {
    h ^= (uint32_t) (*p);
    h *= GF_FNV1A_PRIME;
  }
  return h;
}

uint32_t gf_hash_u32(uint32_t val, uint32_t seed)
{
  uint8_t b[4];
  b[0] = (uint8_t) (val & 0xFFu);
  b[1] = (uint8_t) ((val >> 8) & 0xFFu);
  b[2] = (uint8_t) ((val >> 16) & 0xFFu);
  b[3] = (uint8_t) ((val >> 24) & 0xFFu);
  return gf_hash_bytes(b, 4, seed);
}

size_t gf_cstr_len(const char* s)
{
  size_t n = 0;
  if (!s) {
    return 0;
  }
  while (s[n] != '\0') {
    ++n;
  }
  return n;
}

void gf_cstr_copy(char* dst, size_t dst_cap, const char* src)
{
  if (!dst || dst_cap == 0) {
    return;
  }
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t i = 0;
  while (i + 1 < dst_cap && src[i] != '\0') {
    dst[i] = src[i];
    ++i;
  }
  dst[i] = '\0';
}

uint32_t gf_utf8_next(const char** p, const char* end)
{
  if (!p || !*p || *p >= end) {
    return 0;
  }
  const unsigned char* s  = (const unsigned char*) (*p);
  const unsigned char* e  = (const unsigned char*) end;
  uint32_t             c0 = s[0];
  if (c0 < 0x80u) {
    *p += 1;
    return c0;
  }
  if ((c0 & 0xE0u) == 0xC0u && (s + 1) < e && (s[1] & 0xC0u) == 0x80u) {
    *p += 2;
    return ((c0 & 0x1Fu) << 6) | ((uint32_t) s[1] & 0x3Fu);
  }
  if ((c0 & 0xF0u) == 0xE0u && (s + 2) < e && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u) {
    *p += 3;
    return ((c0 & 0x0Fu) << 12) | (((uint32_t) s[1] & 0x3Fu) << 6) | ((uint32_t) s[2] & 0x3Fu);
  }
  if (
    (c0 & 0xF8u) == 0xF0u && (s + 3) < e && (s[1] & 0xC0u) == 0x80u && (s[2] & 0xC0u) == 0x80u
    && (s[3] & 0xC0u) == 0x80u
  ) {
    *p += 4;
    return ((c0 & 0x07u) << 18) | (((uint32_t) s[1] & 0x3Fu) << 12) | (((uint32_t) s[2] & 0x3Fu) << 6)
         | ((uint32_t) s[3] & 0x3Fu);
  }
  *p += 1;
  return 0xFFFDu;
}

size_t gf_utf8_prev(const char* buf, size_t len)
{
  if (!buf || len == 0) {
    return 0;
  }
  size_t i = len - 1;
  while (i > 0 && (((unsigned char) buf[i]) & 0xC0u) == 0x80u) {
    --i;
  }
  return i;
}

size_t gf_utf8_encode(uint32_t cp, char* out, size_t out_cap)
{
  if (!out) {
    return 0;
  }
  if (cp < 0x80u) {
    if (out_cap < 1) {
      return 0;
    }
    out[0] = (char) cp;
    return 1;
  }
  if (cp < 0x800u) {
    if (out_cap < 2) {
      return 0;
    }
    out[0] = (char) (0xC0u | (cp >> 6));
    out[1] = (char) (0x80u | (cp & 0x3Fu));
    return 2;
  }
  if (cp < 0x10000u) {
    if (out_cap < 3) {
      return 0;
    }
    out[0] = (char) (0xE0u | (cp >> 12));
    out[1] = (char) (0x80u | ((cp >> 6) & 0x3Fu));
    out[2] = (char) (0x80u | (cp & 0x3Fu));
    return 3;
  }
  if (cp <= 0x10FFFFu) {
    if (out_cap < 4) {
      return 0;
    }
    out[0] = (char) (0xF0u | (cp >> 18));
    out[1] = (char) (0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char) (0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (char) (0x80u | (cp & 0x3Fu));
    return 4;
  }
  return 0;
}

size_t gf_fmt_i32(int32_t value, char* buf, size_t cap)
{
  if (!buf || cap == 0) {
    return 0;
  }
  char     tmp[16];
  size_t   pos = 0;
  uint32_t u   = 0;
  bool     neg = false;
  if (value < 0) {
    neg = true;
    /* Avoid UB on INT32_MIN. */
    u   = (uint32_t) (-(value + 1)) + 1u;
  }
  else {
    u = (uint32_t) value;
  }
  if (u == 0u) {
    tmp[pos++] = '0';
  }
  else {
    while (u > 0u && pos < sizeof(tmp)) {
      tmp[pos++] = (char) ('0' + (u % 10u));
      u /= 10u;
    }
  }
  size_t out = 0;
  if (neg && out + 1 < cap) {
    buf[out++] = '-';
  }
  while (pos > 0 && out + 1 < cap) {
    buf[out++] = tmp[--pos];
  }
  buf[out] = '\0';
  return out;
}

size_t gf_fmt_f32(float value, int decimals, char* buf, size_t cap)
{
  if (!buf || cap == 0) {
    return 0;
  }
  if (decimals < 0) {
    decimals = 0;
  }
  if (decimals > 5) {
    decimals = 5;
  }
  if (value != value) {
    gf_cstr_copy(buf, cap, "NaN");
    return gf_cstr_len(buf);
  }
  bool  neg = value < 0.0f;
  float av  = neg ? -value : value;
  if (av > 2147483000.0f) {
    gf_cstr_copy(buf, cap, neg ? "-inf" : "inf");
    return gf_cstr_len(buf);
  }
  uint32_t scale = 1u;
  for (int i = 0; i < decimals; ++i) {
    scale *= 10u;
  }
  double   scaled_d = (double) av * (double) scale + 0.5;
  uint64_t scaled   = (uint64_t) scaled_d;
  uint64_t whole    = scaled / (uint64_t) scale;
  uint64_t frac     = scaled % (uint64_t) scale;

  size_t out        = 0;
  if (neg && (whole > 0 || frac > 0) && out + 1 < cap) {
    buf[out++] = '-';
  }
  char   tmp[24];
  size_t pos = 0;
  if (whole == 0) {
    tmp[pos++] = '0';
  }
  else {
    while (whole > 0 && pos < sizeof(tmp)) {
      tmp[pos++] = (char) ('0' + (whole % 10u));
      whole /= 10u;
    }
  }
  while (pos > 0 && out + 1 < cap) {
    buf[out++] = tmp[--pos];
  }
  if (decimals > 0 && out + 1 < cap) {
    buf[out++] = '.';
    char ftmp[8];
    for (int i = decimals - 1; i >= 0; --i) {
      ftmp[i] = (char) ('0' + (frac % 10u));
      frac /= 10u;
    }
    for (int i = 0; i < decimals && out + 1 < cap; ++i) {
      buf[out++] = ftmp[i];
    }
  }
  buf[out] = '\0';
  return out;
}
