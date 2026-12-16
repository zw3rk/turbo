/* Source Map V3 line-level decoder for `.uplc.map` files (Wave 4, §10).
 * Pure and allocation-free: reads only the "mappings" string (escape-aware),
 * Base64-VLQ decodes it, and records for each generated line the source line
 * (field 3, cumulative) of its first segment, or -1 when the line has no
 * mapped first segment. Curated C11: no VLAs, bounded loops.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_UPLC_MAP_H
#define TIMUI_BORLAND_SAMPLE_UPLC_MAP_H

/* Decodes `json[0..len)` into `u2s[0..n)`. Returns the number of generated
 * lines filled (<= n; fewer when the map ends first), or -1 on malformed
 * input (no "mappings" string, invalid Base64-VLQ, a segment with 2-3 or
 * more than 5 fields, a negative cumulative source line, or an unterminated
 * string). `n == 0` fills nothing and returns 0. */
static inline int sample_uplc_map_decode_(const char *json, size_t len,
                                          int *u2s, size_t n);

static inline int sample_uplc_map_b64_(char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return c - 'a' + 26;
  if (c >= '0' && c <= '9')
    return c - '0' + 52;
  if (c == '+')
    return 62;
  if (c == '/')
    return 63;
  return -1;
}

/* One effective character of the raw mappings span at *pos (JSON escapes
 * resolved), advancing *pos past it. Returns -1 on a bad escape. */
static inline int sample_uplc_map_char_(const char *s, size_t len,
                                        size_t *pos) {
  char c;
  if (*pos >= len)
    return -1;
  c = s[*pos];
  if (c != '\\') {
    ++(*pos);
    return (unsigned char)c;
  }
  if (*pos + 1u >= len)
    return -1;
  c = s[*pos + 1u];
  *pos += 2u;
  switch (c) {
  case '"':
  case '\\':
  case '/':
    return (unsigned char)c;
  case 'n':
    return '\n';
  case 't':
    return '\t';
  case 'r':
    return '\r';
  case 'b':
    return '\b';
  case 'f':
    return '\f';
  default:
    return -1;
  }
}

static inline bool sample_uplc_map_vlq_(const char *s, size_t len, size_t *pos,
                                        int *out) {
  uint32_t value = 0;
  int shift = 0;
  for (;;) {
    int c = sample_uplc_map_char_(s, len, pos);
    int digit;
    if (c < 0)
      return false;
    digit = sample_uplc_map_b64_((char)c);
    if (digit < 0 || shift >= 30)
      return false;
    value |= (uint32_t)(digit & 31) << shift;
    shift += 5;
    if (!(digit & 32)) {
      *out = (value & 1u) ? -(int)(value >> 1u) : (int)(value >> 1u);
      return true;
    }
    if (shift >= 35)
      return false;
  }
}

/* Finds the raw (still escaped) span of the "mappings" string value. */
static inline bool sample_uplc_map_find_(const char *json, size_t len,
                                         const char **start, size_t *span_len) {
  static const char kKey[] = "\"mappings\"";
  size_t i;
  if (!json || len < sizeof(kKey) - 1u)
    return false;
  for (i = 0; i + sizeof(kKey) - 1u <= len; ++i) {
    size_t p, q;
    if (memcmp(json + i, kKey, sizeof(kKey) - 1u))
      continue;
    p = i + sizeof(kKey) - 1u;
    while (p < len && (json[p] == ' ' || json[p] == '\t' || json[p] == '\n' ||
                       json[p] == '\r'))
      ++p;
    if (p >= len || json[p] != ':')
      continue;
    ++p;
    while (p < len && (json[p] == ' ' || json[p] == '\t' || json[p] == '\n' ||
                       json[p] == '\r'))
      ++p;
    if (p >= len || json[p] != '"')
      continue;
    q = p + 1u;
    while (q < len) {
      if (json[q] == '\\') {
        q += 2u;
        continue;
      }
      if (json[q] == '"')
        break;
      ++q;
    }
    if (q >= len)
      return false;
    *start = json + p + 1u;
    *span_len = q - (p + 1u);
    return true;
  }
  return false;
}

static inline int sample_uplc_map_decode_(const char *json, size_t len,
                                          int *u2s, size_t n) {
  const char *m = NULL;
  size_t mlen = 0, pos = 0, gen_line = 0;
  int src_index = 0, src_line = 0, src_col = 0;
  if (!json || !u2s)
    return -1;
  if (!n)
    return 0;
  if (!sample_uplc_map_find_(json, len, &m, &mlen))
    return -1;
  for (;;) {
    int first_src = -1;
    bool first_seg = true;
    while (pos < mlen && m[pos] != ';') {
      int fields[5];
      int nf = 0, generated_col;
      bool mapped;
      while (pos < mlen && m[pos] != ',' && m[pos] != ';') {
        int v;
        if (!sample_uplc_map_vlq_(m, mlen, &pos, &v) || nf >= 5)
          return -1;
        fields[nf++] = v;
      }
      if (!nf)
        return -1;
      generated_col = fields[0];
      (void)generated_col; /* resets per line; only validated as VLQ */
      if (nf == 1) {
        mapped = false;
      } else if (nf == 4 || nf == 5) {
        src_index += fields[1];
        src_line += fields[2];
        src_col += fields[3];
        if (src_line < 0)
          return -1;
        mapped = true;
      } else {
        return -1;
      }
      (void)src_index;
      (void)src_col;
      if (first_seg)
        first_src = mapped ? src_line : -1;
      first_seg = false;
      if (pos < mlen && m[pos] == ',')
        ++pos;
    }
    u2s[gen_line++] = first_src;
    if (gen_line >= n)
      return (int)n;
    if (pos >= mlen)
      break;
    ++pos; /* consume ';' */
    if (pos >= mlen) {
      /* Trailing ';': one final empty generated line. */
      u2s[gen_line++] = -1;
      break;
    }
  }
  return (int)gen_line;
}

/* First generated line mapped to `source_line` (0-based), or -1. */
static inline int sample_uplc_map_s2u_(const int *u2s, size_t n,
                                       int source_line) {
  size_t i;
  if (!u2s || source_line < 0)
    return -1;
  for (i = 0; i < n; ++i)
    if (u2s[i] == source_line)
      return (int)i;
  return -1;
}

#endif /* TIMUI_BORLAND_SAMPLE_UPLC_MAP_H */
