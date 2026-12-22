/* WASM -> native handoff (TURBO_UI_ADAPTATIONS §7): --import bundles,
 * turbo://open URLs, and the opt-in loopback bridge. Self-contained pure
 * parsers plus a small POSIX socket server; no timui dependency, no shell,
 * no command execution. URL/import intent never executes arguments.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_HANDOFF_H
#define TIMUI_BORLAND_SAMPLE_HANDOFF_H
#include "turbo_c_adapter.h"

#ifndef TURBO_C_NO_HOST
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#endif

#define SAMPLE_HANDOFF_MAX_SOURCE (1024u * 1024u)
#define SAMPLE_HANDOFF_VERSION "0.5.0"
#define SAMPLE_BRIDGE_PORT 47101
#define SAMPLE_BRIDGE_ORIGIN "https://turbo.cabol.dev"

typedef struct {
  char lang[32];
  char file[65];
  char id[64];
  int has_cursor;
  uint32_t cursor_line, cursor_col;
  uint32_t breakpoints[16];
  size_t breakpoint_count;
  int check_mode; /* 0 checked, 1 unchecked. */
  int has_check_mode;
} SampleHandoff;

typedef struct {
  char lang[32];
  char file[65];
  char bundle[16];
  uint32_t line, col;
  int has_cursor;
  int mode; /* 0 checked, 1 unchecked. */
  int has_mode;
  uint32_t breakpoints[16];
  size_t breakpoint_count;
} SampleOpenUrl;

static const char *const sample_handoff_family_exts_[] = {
    ".cabol", ".pascard", ".abas", ".clog", ".karda", ".upc", ".upql", NULL};

/* Sanitised basename: 1..64 bytes, printable, no '/', '\\', NUL or control
 * bytes, no ".." anywhere, and a CABOL-family extension with a real stem. */
static inline int sample_handoff_basename_valid_n_(const char *name,
                                                   size_t len) {
  size_t i, ext_idx;
  int has_ext = 0;
  if (!name || !len || len > 64u)
    return 0;
  for (i = 0; i < len; ++i) {
    unsigned char c = (unsigned char)name[i];
    if (c < 0x20u || c == 0x7fu || c == '/' || c == '\\')
      return 0;
    if (c == '.' && i + 1u < len && name[i + 1u] == '.')
      return 0;
  }
  for (ext_idx = 0; sample_handoff_family_exts_[ext_idx]; ++ext_idx) {
    const char *ext = sample_handoff_family_exts_[ext_idx];
    size_t elen = strlen(ext);
    if (len > elen && !memcmp(name + len - elen, ext, elen)) {
      has_ext = 1;
      break;
    }
  }
  return has_ext;
}
static inline int sample_handoff_basename_valid_(const char *name) {
  if (!name)
    return 0;
  return sample_handoff_basename_valid_n_(name, strlen(name));
}
static inline int sample_handoff_copy_str_(char *dst, size_t cap,
                                           const char *src) {
  int n;
  if (!dst || !cap || !src)
    return 0;
  n = snprintf(dst, cap, "%s", src);
  return n >= 0 && (size_t)n < cap;
}
/* Resolves the output name in the current directory: the sanitised name
 * itself, or <stem>-imported<ext> when it exists and --force is not set. */
static inline int sample_handoff_resolve_name_(const char *name, int force,
                                               char *out, size_t cap) {
  const char *dot;
  size_t stem_len;
  int n;
  if (!sample_handoff_basename_valid_(name) || !out || !cap)
    return 0;
  if (force || access(name, F_OK) != 0)
    return sample_handoff_copy_str_(out, cap, name);
  dot = strrchr(name, '.');
  if (!dot || dot == name)
    return 0;
  stem_len = (size_t)(dot - name);
  n = snprintf(out, cap, "%.*s-imported%s", (int)stem_len, name, dot);
  if (n < 0 || (size_t)n >= cap)
    return 0;
  return access(out, F_OK) != 0;
}
/* Writes the imported source under the resolved name. Refuses to overwrite
 * an existing file unless force (O_EXCL otherwise). */
static inline int sample_handoff_write_source_(const SampleHandoff *meta,
                                               const char *source,
                                               size_t source_len, int force,
                                               char *out_name, size_t cap) {
  int fd, n;
  size_t done = 0;
  if (!meta || !source || source_len > SAMPLE_HANDOFF_MAX_SOURCE ||
      !sample_handoff_resolve_name_(meta->file, force, out_name, cap))
    return 0;
  fd = open(out_name, O_WRONLY | O_CREAT | (force ? O_TRUNC : O_EXCL), 0644);
  if (fd < 0)
    return 0;
  while (done < source_len) {
    ssize_t written = write(fd, source + done, source_len - done);
    if (written < 0) {
      if (errno == EINTR)
        continue;
      (void)close(fd);
      (void)unlink(out_name);
      return 0;
    }
    if (!written) {
      (void)close(fd);
      (void)unlink(out_name);
      return 0;
    }
    done += (size_t)written;
  }
  n = close(fd);
  if (n != 0) {
    (void)unlink(out_name);
    return 0;
  }
  return 1;
}

/* --- Minimal JSON field readers (exact key match, escape-aware strings) --- */
static inline const char *sample_handoff_find_key_(const char *json, size_t len,
                                                   const char *key) {
  size_t klen = strlen(key), i;
  if (!json || !key || len > 16u * 1024u * 1024u)
    return NULL;
  for (i = 0; i + klen + 2u < len; ++i) {
    size_t j, p;
    if (json[i] != '"' || memcmp(json + i + 1u, key, klen) != 0 ||
        json[i + 1u + klen] != '"')
      continue;
    p = i + 2u + klen;
    while (p < len && (json[p] == ' ' || json[p] == '\t' || json[p] == '\n' ||
                       json[p] == '\r'))
      ++p;
    if (p >= len || json[p] != ':')
      continue;
    ++p;
    while (p < len && (json[p] == ' ' || json[p] == '\t' || json[p] == '\n' ||
                       json[p] == '\r'))
      ++p;
    if (p < len)
      return json + p;
    (void)j;
    return NULL;
  }
  return NULL;
}
static inline int sample_handoff_hex4_(const char *p, uint32_t *out) {
  uint32_t v = 0;
  int i;
  if (!p || !out)
    return 0;
  for (i = 0; i < 4; ++i) {
    unsigned char c = (unsigned char)p[i];
    v <<= 4;
    if (c >= '0' && c <= '9')
      v |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f')
      v |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F')
      v |= (uint32_t)(c - 'A' + 10);
    else
      return 0;
  }
  *out = v;
  return 1;
}
/* Parses a JSON string at p (p[0] must be '"'), unescaping into out.
 * Returns 1 and sets *used to bytes consumed including both quotes. */
static inline int sample_handoff_parse_string_(const char *p, size_t avail,
                                               char *out, size_t cap,
                                               size_t *used) {
  size_t i = 1, o = 0;
  if (!p || !avail || p[0] != '"' || !out || !cap || !used)
    return 0;
  while (i < avail) {
    unsigned char c = (unsigned char)p[i];
    if (c == '"') {
      if (o >= cap)
        return 0;
      out[o] = 0;
      *used = i + 1u;
      return 1;
    }
    if (c == '\\') {
      char decoded[4];
      size_t dlen = 1;
      uint32_t cp = 0;
      if (i + 1u >= avail)
        return 0;
      switch (p[i + 1u]) {
      case '"':
        decoded[0] = '"';
        break;
      case '\\':
        decoded[0] = '\\';
        break;
      case '/':
        decoded[0] = '/';
        break;
      case 'b':
        decoded[0] = '\b';
        break;
      case 'f':
        decoded[0] = '\f';
        break;
      case 'n':
        decoded[0] = '\n';
        break;
      case 'r':
        decoded[0] = '\r';
        break;
      case 't':
        decoded[0] = '\t';
        break;
      case 'u':
        if (i + 6u > avail || !sample_handoff_hex4_(p + i + 2u, &cp))
          return 0;
        if (cp >= 0xd800u && cp <= 0xdfffu) {
          decoded[0] = '?';
        } else if (cp < 0x80u) {
          decoded[0] = (char)cp;
        } else if (cp < 0x800u) {
          decoded[0] = (char)(0xc0u | (cp >> 6));
          decoded[1] = (char)(0x80u | (cp & 0x3fu));
          dlen = 2;
        } else {
          decoded[0] = (char)(0xe0u | (cp >> 12));
          decoded[1] = (char)(0x80u | ((cp >> 6) & 0x3fu));
          decoded[2] = (char)(0x80u | (cp & 0x3fu));
          dlen = 3;
        }
        i += 4u;
        break;
      default:
        return 0;
      }
      if (o + dlen >= cap)
        return 0;
      memcpy(out + o, decoded, dlen);
      o += dlen;
      i += 2u;
      continue;
    }
    if (c < 0x20u || o + 1u >= cap)
      return 0;
    out[o++] = (char)c;
    ++i;
  }
  return 0;
}
static inline int sample_handoff_get_string_(const char *json, size_t len,
                                             const char *key, char *out,
                                             size_t cap) {
  const char *p = sample_handoff_find_key_(json, len, key);
  size_t used = 0;
  if (!p)
    return 0;
  return sample_handoff_parse_string_(p, len - (size_t)(p - json), out, cap,
                                      &used);
}
static inline int sample_handoff_get_uint_at_(const char *p, size_t avail,
                                              uint32_t *out) {
  uint64_t v = 0;
  size_t i = 0;
  if (!p || !avail || !out || p[0] < '0' || p[0] > '9')
    return 0;
  while (i < avail && p[i] >= '0' && p[i] <= '9') {
    v = v * 10u + (uint64_t)(p[i] - '0');
    if (v > UINT32_MAX)
      return 0;
    ++i;
  }
  *out = (uint32_t)v;
  return 1;
}
static inline int sample_handoff_get_uint_(const char *json, size_t len,
                                           const char *key, uint32_t *out) {
  const char *p = sample_handoff_find_key_(json, len, key);
  if (!p)
    return 0;
  return sample_handoff_get_uint_at_(p, len - (size_t)(p - json), out);
}
static inline int sample_handoff_lang_valid_(const char *lang) {
  size_t i, len;
  if (!lang)
    return 0;
  len = strlen(lang);
  if (!len || len >= 32u)
    return 0;
  for (i = 0; i < len; ++i) {
    unsigned char c = (unsigned char)lang[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-'))
      return 0;
  }
  return 1;
}
static inline int sample_handoff_contains_(const char *haystack, size_t len,
                                           const char *needle) {
  size_t nlen = strlen(needle), i;
  if (!haystack || !needle || nlen > len)
    return 0;
  for (i = 0; i + nlen <= len; ++i) {
    if (memcmp(haystack + i, needle, nlen) == 0)
      return 1;
  }
  return 0;
}
/* Fills cursor/breakpoints/check-mode from a JSON text (bundle or manifest
 * handoff object). Scoped searches run in a bounded window after `from`. */
static inline void sample_handoff_fill_common_(const char *json, size_t len,
                                               const char *from, size_t window,
                                               SampleHandoff *meta) {
  const char *cursor_at, *bp_at;
  char mode_text[32];
  size_t avail;
  if (!json || !meta)
    return;
  if (from && window) {
    size_t off = (size_t)(from - json);
    avail = len - off < window ? len - off : window;
    if (sample_handoff_get_uint_(from, avail, "line", &meta->cursor_line) &&
        sample_handoff_get_uint_(from, avail, "col", &meta->cursor_col))
      meta->has_cursor = 1;
  } else {
    cursor_at = sample_handoff_find_key_(json, len, "cursor");
    if (cursor_at) {
      avail = len - (size_t)(cursor_at - json);
      if (avail > 256u)
        avail = 256u;
      if (sample_handoff_get_uint_(cursor_at, avail, "line",
                                   &meta->cursor_line) &&
          sample_handoff_get_uint_(cursor_at, avail, "col", &meta->cursor_col))
        meta->has_cursor = 1;
    }
  }
  bp_at = sample_handoff_find_key_(from && window ? from : json,
                                   from && window
                                       ? (len - (size_t)(from - json) < window
                                              ? len - (size_t)(from - json)
                                              : window)
                                       : len,
                                   "breakpoints");
  if (bp_at) {
    size_t total = len - (size_t)(bp_at - json);
    size_t i = 0;
    if (total > 4096u)
      total = 4096u;
    if (bp_at[0] == '[') {
      ++i;
      while (i < total && bp_at[i] != ']') {
        uint32_t v;
        if (bp_at[i] == ',' || bp_at[i] == ' ' || bp_at[i] == '\t' ||
            bp_at[i] == '\n' || bp_at[i] == '\r') {
          ++i;
          continue;
        }
        if (!sample_handoff_get_uint_at_(bp_at + i, total - i, &v))
          break;
        if (v && meta->breakpoint_count < 16u)
          meta->breakpoints[meta->breakpoint_count++] = v;
        while (i < total && bp_at[i] >= '0' && bp_at[i] <= '9')
          ++i;
      }
    }
  }
  if (sample_handoff_get_string_(json, len, "checkMode", mode_text,
                                 sizeof mode_text)) {
    if (!strcmp(mode_text, "unchecked")) {
      meta->check_mode = 1;
      meta->has_check_mode = 1;
    } else if (!strcmp(mode_text, "checked")) {
      meta->check_mode = 0;
      meta->has_check_mode = 1;
    }
  }
  if (!meta->has_check_mode) {
    const char *flags = sample_handoff_find_key_(json, len, "flags");
    size_t scan = flags ? len - (size_t)(flags - json) : 0;
    if (flags && scan > 8192u)
      scan = 8192u;
    if (flags && scan >= 13u &&
        sample_handoff_contains_(flags, scan, "--unchecked=")) {
      meta->check_mode = 1;
      meta->has_check_mode = 1;
    }
  }
}
/* Parses a turbo-bundle/1 JSON text. source (<= 1 MiB) lands in the caller
 * buffer with a NUL terminator; returns 1 only on full validation. */
static inline int sample_handoff_parse_json_(const char *json, size_t len,
                                             SampleHandoff *meta, char *source,
                                             size_t source_cap,
                                             size_t *source_len_out) {
  char format[48];
  size_t slen;
  if (!json || !len || !meta || !source || !source_cap || !source_len_out)
    return 0;
  memset(meta, 0, sizeof *meta);
  if (!sample_handoff_get_string_(json, len, "format", format, sizeof format) ||
      strcmp(format, "turbo-bundle/1") != 0)
    return 0;
  if (!sample_handoff_get_string_(json, len, "lang", meta->lang,
                                  sizeof meta->lang) ||
      !sample_handoff_lang_valid_(meta->lang))
    return 0;
  if (!sample_handoff_get_string_(json, len, "file", meta->file,
                                  sizeof meta->file) ||
      !sample_handoff_basename_valid_(meta->file))
    return 0;
  (void)sample_handoff_get_string_(json, len, "id", meta->id, sizeof meta->id);
  if (!sample_handoff_get_string_(json, len, "source", source, source_cap))
    return 0;
  slen = strlen(source);
  if (slen > SAMPLE_HANDOFF_MAX_SOURCE)
    return 0;
  sample_handoff_fill_common_(json, len, NULL, 0, meta);
  *source_len_out = slen;
  return 1;
}
/* --- Store-only ZIP reader (central directory; compressed entries refuse) ---
 */
static inline uint16_t sample_handoff_rd16_(const unsigned char *p) {
  return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static inline uint32_t sample_handoff_rd32_(const unsigned char *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}
static inline int sample_handoff_zip_extract_(const unsigned char *zip,
                                              size_t len, const char *name,
                                              char *out, size_t cap,
                                              size_t *out_len) {
  size_t eocd, cd_off, cd_size, count, i;
  if (!zip || len < 22u || !name || !out || !cap || !out_len)
    return 0;
  eocd = len;
  for (i = len - 22u;; --i) {
    if (sample_handoff_rd32_(zip + i) == 0x06054b50u) {
      eocd = i;
      break;
    }
    if (i == 0)
      break;
    if (len - i > 65558u)
      break;
  }
  if (eocd == len)
    return 0;
  count = sample_handoff_rd16_(zip + eocd + 10u);
  cd_size = sample_handoff_rd32_(zip + eocd + 12u);
  cd_off = sample_handoff_rd32_(zip + eocd + 16u);
  if (!count || cd_off > len || cd_size > len - cd_off)
    return 0;
  {
    size_t pos = cd_off, name_len = strlen(name), found = 0;
    size_t idx;
    for (idx = 0; idx < count; ++idx) {
      uint16_t method, nlen_, elen, clen;
      uint32_t comp, uncomp, local_off;
      const unsigned char *entry_name;
      if (pos + 46u > len || sample_handoff_rd32_(zip + pos) != 0x02014b50u)
        return 0;
      method = sample_handoff_rd16_(zip + pos + 10u);
      comp = sample_handoff_rd32_(zip + pos + 20u);
      uncomp = sample_handoff_rd32_(zip + pos + 24u);
      nlen_ = sample_handoff_rd16_(zip + pos + 28u);
      elen = sample_handoff_rd16_(zip + pos + 30u);
      clen = sample_handoff_rd16_(zip + pos + 32u);
      local_off = sample_handoff_rd32_(zip + pos + 42u);
      if (method != 0 || comp != uncomp)
        return 0; /* Store-only: any compressed entry refuses the bundle. */
      if (pos + 46u + nlen_ > len)
        return 0;
      entry_name = zip + pos + 46u;
      if ((size_t)nlen_ == name_len && !memcmp(entry_name, name, name_len)) {
        uint16_t lnlen, lelen;
        size_t data_off;
        if (local_off + 30u > len ||
            sample_handoff_rd32_(zip + local_off) != 0x04034b50u)
          return 0;
        lnlen = sample_handoff_rd16_(zip + local_off + 26u);
        lelen = sample_handoff_rd16_(zip + local_off + 28u);
        data_off = (size_t)local_off + 30u + lnlen + lelen;
        if (data_off > len || uncomp >= cap || uncomp > len - data_off)
          return 0;
        memcpy(out, zip + data_off, uncomp);
        out[uncomp] = 0;
        *out_len = uncomp;
        found = 1;
      }
      pos += 46u + nlen_ + elen + clen;
      if (pos > cd_off + cd_size)
        return 0;
    }
    return found;
  }
}
/* Parses a cabol-artifact-bundle/1 ZIP from memory: manifest.json must
 * declare the format; the contract source entry is extracted (only) into
 * the caller buffer. Compressed entries refuse. */
static inline int sample_handoff_parse_zip_(const unsigned char *zip,
                                            size_t len, SampleHandoff *meta,
                                            char *source, size_t source_cap,
                                            size_t *source_len_out) {
  char *manifest;
  char format[48];
  const char *contract_at, *handoff_at;
  size_t man_cap = 256u * 1024u, man_len = 0;
  if (!zip || !meta || !source || !source_cap || !source_len_out)
    return 0;
  memset(meta, 0, sizeof *meta);
  manifest = (char *)malloc(man_cap);
  if (!manifest)
    return 0;
  if (!sample_handoff_zip_extract_(zip, len, "manifest.json", manifest, man_cap,
                                   &man_len)) {
    free(manifest);
    return 0;
  }
  if (!sample_handoff_get_string_(manifest, man_len, "format", format,
                                  sizeof format) ||
      strcmp(format, "cabol-artifact-bundle/1") != 0) {
    free(manifest);
    return 0;
  }
  contract_at = sample_handoff_find_key_(manifest, man_len, "contract");
  if (contract_at) {
    size_t avail = man_len - (size_t)(contract_at - manifest);
    if (avail > 1024u)
      avail = 1024u;
    if (!sample_handoff_get_string_(contract_at, avail, "file", meta->file,
                                    sizeof meta->file) ||
        !sample_handoff_get_string_(contract_at, avail, "language", meta->lang,
                                    sizeof meta->lang))
      meta->file[0] = 0;
    if (meta->file[0] && !sample_handoff_lang_valid_(meta->lang))
      meta->lang[0] = 0;
  }
  if (!meta->file[0] &&
      !sample_handoff_get_string_(manifest, man_len, "file", meta->file,
                                  sizeof meta->file)) {
    free(manifest);
    return 0;
  }
  if (!meta->lang[0])
    (void)sample_handoff_get_string_(manifest, man_len, "lang", meta->lang,
                                     sizeof meta->lang);
  if (!sample_handoff_basename_valid_(meta->file)) {
    free(manifest);
    return 0;
  }
  handoff_at = sample_handoff_find_key_(manifest, man_len, "handoff");
  if (handoff_at) {
    size_t avail = man_len - (size_t)(handoff_at - manifest);
    if (avail > 4096u)
      avail = 4096u;
    (void)sample_handoff_get_string_(handoff_at, avail, "id", meta->id,
                                     sizeof meta->id);
    sample_handoff_fill_common_(manifest, man_len, handoff_at, avail, meta);
  } else {
    sample_handoff_fill_common_(manifest, man_len, NULL, 0, meta);
  }
  free(manifest);
  if (!sample_handoff_zip_extract_(zip, len, meta->file, source, source_cap,
                                   source_len_out))
    return 0;
  if (*source_len_out > SAMPLE_HANDOFF_MAX_SOURCE)
    return 0;
  return 1;
}
/* Bounded whole-file read for import candidates (<= cap bytes). */
static inline int sample_handoff_read_file_(const char *path, size_t cap,
                                            unsigned char **out,
                                            size_t *out_len) {
  int fd;
  struct stat info;
  unsigned char *buf;
  size_t done = 0;
  if (!path || !cap || !out || !out_len)
    return 0;
  *out = NULL;
  *out_len = 0;
  fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return 0;
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
      (uint64_t)info.st_size > cap) {
    (void)close(fd);
    return 0;
  }
  buf = (unsigned char *)malloc((size_t)info.st_size + 1u);
  if (!buf) {
    (void)close(fd);
    return 0;
  }
  while (done < (size_t)info.st_size) {
    ssize_t n = read(fd, buf + done, (size_t)info.st_size - done);
    if (n < 0) {
      if (errno == EINTR)
        continue;
      free(buf);
      (void)close(fd);
      return 0;
    }
    if (!n)
      break;
    done += (size_t)n;
  }
  if (close(fd) != 0 || done != (size_t)info.st_size) {
    free(buf);
    return 0;
  }
  buf[done] = 0;
  *out = buf;
  *out_len = done;
  return 1;
}
static inline int sample_handoff_has_suffix_(const char *s,
                                             const char *suffix) {
  size_t slen, xlen;
  if (!s || !suffix)
    return 0;
  slen = strlen(s);
  xlen = strlen(suffix);
  return slen >= xlen && !strcmp(s + slen - xlen, suffix);
}
/* --import=<SRC> for local bundles. Returns 1 on success (source written
 * under out_name in the cwd), 0 on refusal. HTTPS bundle URLs are handled
 * by the caller (print-and-exit-2); see sample_handoff_is_bundle_url_. */
static inline int sample_handoff_import_file_(const char *path, int force,
                                              SampleHandoff *meta,
                                              char *out_name, size_t out_cap,
                                              char *source, size_t source_cap,
                                              size_t *source_len_out) {
  unsigned char *data = NULL;
  size_t len = 0;
  int ok = 0;
  if (!path || !path[0] || !meta || !source || !source_cap || !source_len_out)
    return 0;
  if (!sample_handoff_read_file_(path, 8u * 1024u * 1024u, &data, &len))
    return 0;
  if (sample_handoff_has_suffix_(path, ".turbo.zip") ||
      sample_handoff_has_suffix_(path, "-bundle.zip"))
    ok = sample_handoff_parse_zip_(data, len, meta, source, source_cap,
                                   source_len_out);
  else if (sample_handoff_has_suffix_(path, ".turbo.json"))
    ok = sample_handoff_parse_json_((const char *)data, len, meta, source,
                                    source_cap, source_len_out);
  free(data);
  if (!ok)
    return 0;
  return sample_handoff_write_source_(meta, source, *source_len_out, force,
                                      out_name, out_cap);
}
static inline int sample_handoff_id10_valid_(const char *s, size_t len) {
  size_t i;
  if (!s || len != 10u)
    return 0;
  for (i = 0; i < len; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-'))
      return 0;
  }
  return 1;
}
/* https://turbo.cabol.dev/b/<id10> — the only accepted bundle URL. */
static inline int sample_handoff_is_bundle_url_(const char *url, char *id10,
                                                size_t cap) {
  static const char prefix[] = "https://turbo.cabol.dev/b/";
  size_t plen = sizeof prefix - 1u;
  if (!url || !id10 || cap < 11u || strncmp(url, prefix, plen) != 0)
    return 0;
  if (!sample_handoff_id10_valid_(url + plen, strlen(url + plen)))
    return 0;
  memcpy(id10, url + plen, 11u);
  return 1;
}
static inline int sample_handoff_https_command_(const char *url, char *out,
                                                size_t cap) {
  int n;
  if (!url || !out || !cap)
    return 0;
  n = snprintf(out, cap,
               "curl -fsSL %s -o bundle.turbo.json && "
               "turbo --import=bundle.turbo.json",
               url);
  return n >= 0 && (size_t)n < cap;
}
/* --- turbo://open?... intent parser (never executes anything) --- */
static inline int sample_handoff_pct_decode_(const char *s, size_t len,
                                             char *out, size_t cap) {
  size_t i, o = 0;
  if (!s || !out || !cap)
    return 0;
  for (i = 0; i < len; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '%') {
      if (i + 2u >= len)
        return 0;
      {
        const char *d = s + i + 1u;
        unsigned char a = (unsigned char)d[0], b = (unsigned char)d[1];
        unsigned va, vb;
        va = (a >= '0' && a <= '9')   ? (unsigned)(a - '0')
             : (a >= 'a' && a <= 'f') ? (unsigned)(a - 'a' + 10)
             : (a >= 'A' && a <= 'F') ? (unsigned)(a - 'A' + 10)
                                      : 16u;
        vb = (b >= '0' && b <= '9')   ? (unsigned)(b - '0')
             : (b >= 'a' && b <= 'f') ? (unsigned)(b - 'a' + 10)
             : (b >= 'A' && b <= 'F') ? (unsigned)(b - 'A' + 10)
                                      : 16u;
        if (va > 15u || vb > 15u)
          return 0;
        c = (unsigned char)((va << 4) | vb);
      }
      if (c == 0)
        return 0;
      i += 2u;
    } else if (c == '+') {
      c = ' ';
    }
    if (o + 1u >= cap)
      return 0;
    out[o++] = (char)c;
  }
  out[o] = 0;
  return 1;
}
static inline int sample_handoff_parse_open_url_(const char *url,
                                                 SampleOpenUrl *out) {
  static const char prefix[] = "turbo://open?";
  const char *p;
  size_t remain;
  int have_lang = 0, have_file = 0, have_bundle = 0;
  if (!url || !out)
    return 0;
  memset(out, 0, sizeof *out);
  if (strncmp(url, prefix, sizeof prefix - 1u) != 0)
    return 0;
  p = url + sizeof prefix - 1u;
  remain = strlen(p);
  if (!remain)
    return 0;
  while (remain) {
    const char *amp = memchr(p, '&', remain);
    size_t seg = amp ? (size_t)(amp - p) : remain;
    const char *eq = memchr(p, '=', seg);
    char key[24], value[160];
    size_t klen;
    if (!eq || seg == 0)
      return 0;
    klen = (size_t)(eq - p);
    if (klen >= sizeof key)
      return 0;
    memcpy(key, p, klen);
    key[klen] = 0;
    if (!sample_handoff_pct_decode_(eq + 1, seg - klen - 1u, value,
                                    sizeof value))
      return 0;
    if (!strcmp(key, "lang")) {
      if (!sample_handoff_lang_valid_(value) ||
          !sample_handoff_copy_str_(out->lang, sizeof out->lang, value))
        return 0;
      have_lang = 1;
    } else if (!strcmp(key, "file")) {
      if (!sample_handoff_basename_valid_(value) ||
          !sample_handoff_copy_str_(out->file, sizeof out->file, value))
        return 0;
      have_file = 1;
    } else if (!strcmp(key, "bundle")) {
      if (!sample_handoff_id10_valid_(value, strlen(value)) ||
          !sample_handoff_copy_str_(out->bundle, sizeof out->bundle, value))
        return 0;
      have_bundle = 1;
    } else if (!strcmp(key, "line") || !strcmp(key, "col")) {
      uint32_t v;
      if (!sample_handoff_get_uint_at_(value, strlen(value), &v) || !v ||
          strlen(value) > 10u)
        return 0;
      if (key[0] == 'l')
        out->line = v;
      else
        out->col = v;
      out->has_cursor = 1;
    } else if (!strcmp(key, "mode")) {
      if (!strcmp(value, "unchecked")) {
        out->mode = 1;
        out->has_mode = 1;
      } else if (!strcmp(value, "checked")) {
        out->mode = 0;
        out->has_mode = 1;
      } else
        return 0;
    } else if (!strcmp(key, "bp")) {
      const char *q = value;
      out->breakpoint_count = 0;
      if (!*q)
        return 0;
      while (*q) {
        uint32_t v;
        size_t used = 0;
        if (!sample_handoff_get_uint_at_(q, strlen(q), &v) || !v)
          return 0;
        while (q[used] >= '0' && q[used] <= '9')
          ++used;
        if (out->breakpoint_count < 16u)
          out->breakpoints[out->breakpoint_count++] = v;
        q += used;
        if (*q == ',') {
          ++q;
          if (!*q)
            return 0;
        } else if (*q) {
          return 0;
        }
      }
    }
    /* Unknown keys are ignored (forward compatibility). */
    if (!amp)
      break;
    p = amp + 1;
    remain -= seg + 1u;
    if (!remain)
      return 0;
  }
  if (!out->line)
    out->line = 1;
  if (!out->col)
    out->col = 1;
  return have_lang && have_file && have_bundle;
}
/* Looks for ~/Downloads/<stem>.<lang>.turbo.{zip,json} whose bundle id
 * starts with the URL id10. home may be NULL to use $HOME. */
static inline int sample_handoff_find_download_(const char *home,
                                                const SampleOpenUrl *url,
                                                char *out, size_t cap) {
  static const char *const suffixes[] = {".turbo.zip", ".turbo.json", NULL};
  char stem[65];
  const char *dot;
  size_t i;
  if (!url || !out || !cap)
    return 0;
  if (!home || !home[0])
    home = getenv("HOME");
  if (!home || !home[0])
    return 0;
  dot = strrchr(url->file, '.');
  if (!dot || dot == url->file || (size_t)(dot - url->file) >= sizeof stem)
    return 0;
  memcpy(stem, url->file, (size_t)(dot - url->file));
  stem[(size_t)(dot - url->file)] = 0;
  for (i = 0; suffixes[i]; ++i) {
    char candidate[TURBO_C_PATH_BYTES + 1u];
    unsigned char *data = NULL;
    SampleHandoff meta;
    char *source;
    size_t len = 0, slen = 0;
    int n = snprintf(candidate, sizeof candidate, "%s/Downloads/%s.%s%s", home,
                     stem, url->lang, suffixes[i]);
    if (n < 0 || (size_t)n >= sizeof candidate || access(candidate, F_OK) != 0)
      continue;
    if (!sample_handoff_read_file_(candidate, 8u * 1024u * 1024u, &data, &len))
      continue;
    memset(&meta, 0, sizeof meta);
    source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
    if (!source) {
      free(data);
      return 0;
    }
    if (suffixes[i][7] == 'z')
      sample_handoff_parse_zip_(data, len, &meta, source,
                                SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen);
    else
      sample_handoff_parse_json_((const char *)data, len, &meta, source,
                                 SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen);
    free(data);
    free(source);
    if (!strncmp(meta.id, url->bundle, strlen(url->bundle))) {
      if (!sample_handoff_copy_str_(out, cap, candidate))
        return 0;
      return 1;
    }
  }
  return 0;
}
/* Terminal confirmation for turbo://open imports: "y"/"yes" accepts. */
static inline int sample_handoff_confirm_(const char *file, FILE *input,
                                          FILE *output) {
  char line[64];
  int n;
  if (!file || !input || !output)
    return 0;
  n = fprintf(output, "Open %s from turbo.cabol.dev? [y/N] ", file);
  if (n < 0)
    return 0;
  (void)fflush(output);
  if (!fgets(line, sizeof line, input))
    return 0;
  return line[0] == 'y' || line[0] == 'Y';
}
/* --- Local bridge 127.0.0.1:47101 (opt-in; no other routes) --- */
typedef struct {
  char method[16];
  char path[96];
  char origin[160];
  int has_origin;
  long content_length; /* -1 when absent. */
  const char *body;
  size_t body_len;
} SampleBridgeRequest;
typedef struct {
  int fd;
  SampleHandoff pending;
  char pending_source[SAMPLE_HANDOFF_MAX_SOURCE + 1u];
  size_t pending_len;
  int has_pending;
} SampleBridge;
static inline int sample_handoff_ieq_n_(const char *a, const char *b,
                                        size_t n) {
  size_t i;
  if (!a || !b)
    return 0;
  for (i = 0; i < n; ++i) {
    unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
    if (ca >= 'A' && ca <= 'Z')
      ca = (unsigned char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z')
      cb = (unsigned char)(cb - 'A' + 'a');
    if (ca != cb)
      return 0;
  }
  return 1;
}
static inline int sample_bridge_parse_request_(const char *req, size_t len,
                                               SampleBridgeRequest *out) {
  size_t header_end = 0, line_end, i, body_off;
  int crlf = 1;
  if (!req || !len || !out)
    return 0;
  memset(out, 0, sizeof *out);
  out->content_length = -1;
  for (i = 0; i + 3u < len; ++i) {
    if (!memcmp(req + i, "\r\n\r\n", 4)) {
      header_end = i;
      crlf = 1;
      break;
    }
  }
  if (!header_end) {
    for (i = 0; i + 1u < len; ++i) {
      if (!memcmp(req + i, "\n\n", 2)) {
        header_end = i;
        crlf = 0;
        break;
      }
    }
  }
  if (!header_end && memcmp(req, "\r\n\r\n", 4) != 0)
    return 0;
  body_off = header_end + (header_end ? (crlf ? 4u : 2u) : 4u);
  if (body_off > len)
    return 0;
  line_end = 0;
  while (line_end < len && req[line_end] != '\n')
    ++line_end;
  {
    size_t mlen = 0, plen = 0, p;
    while (mlen < line_end && req[mlen] != ' ')
      ++mlen;
    if (!mlen || mlen >= sizeof out->method)
      return 0;
    memcpy(out->method, req, mlen);
    out->method[mlen] = 0;
    p = mlen + 1u;
    while (p < line_end && req[p] == ' ')
      ++p;
    while (p + plen < line_end && req[p + plen] != ' ' && req[p + plen] != '\r')
      ++plen;
    if (!plen || plen >= sizeof out->path)
      return 0;
    memcpy(out->path, req + p, plen);
    out->path[plen] = 0;
  }
  i = line_end + 1u;
  while (i < body_off) {
    size_t eol = i;
    while (eol < body_off && req[eol] != '\n')
      ++eol;
    {
      size_t llen = eol - i;
      if (llen && req[i + llen - 1u] == '\r')
        --llen;
      if (llen > 7u && sample_handoff_ieq_n_(req + i, "Origin:", 7)) {
        size_t v = i + 7u, vlen;
        while (v < i + llen && req[v] == ' ')
          ++v;
        vlen = i + llen - v;
        if (vlen >= sizeof out->origin)
          return 0;
        memcpy(out->origin, req + v, vlen);
        out->origin[vlen] = 0;
        out->has_origin = 1;
      } else if (llen > 15u &&
                 sample_handoff_ieq_n_(req + i, "Content-Length:", 15)) {
        size_t v = i + 15u;
        long parsed = 0;
        int any = 0;
        while (v < i + llen && req[v] == ' ')
          ++v;
        while (v < i + llen && req[v] >= '0' && req[v] <= '9') {
          parsed = parsed * 10 + (req[v] - '0');
          if (parsed > 64L * 1024L * 1024L)
            return 0;
          ++v;
          any = 1;
        }
        if (!any)
          return 0;
        out->content_length = parsed;
      }
    }
    i = eol + 1u;
  }
  out->body = req + body_off;
  out->body_len = len - body_off;
  if (out->content_length >= 0 && out->body_len > (size_t)out->content_length)
    out->body_len = (size_t)out->content_length;
  return 1;
}
static inline int
sample_bridge_write_response_(char *out, size_t cap, int status,
                              const char *status_text, const char *origin_ok,
                              int preflight, const char *body) {
  size_t blen = body ? strlen(body) : 0;
  int n;
  if (!out || !cap || !status_text)
    return 0;
  n = snprintf(
      out, cap,
      "HTTP/1.1 %d %s\r\n"
      "Content-Type: application/json\r\n"
      "Content-Length: %zu\r\n"
      "%s%s%s\r\n"
      "%s",
      status, status_text, blen,
      origin_ok ? "Access-Control-Allow-Origin: " SAMPLE_BRIDGE_ORIGIN "\r\n"
                : "",
      origin_ok && preflight ? "Access-Control-Allow-Methods: GET, POST\r\n"
                               "Access-Control-Allow-Headers: content-type\r\n"
                               "Access-Control-Allow-Private-Network: true\r\n"
                             : "",
      "", body ? body : "");
  return n >= 0 && (size_t)n < cap;
}
/* Handles one parsed request. On a valid POST /v1/open, queued meta/source
 * are filled and *queued_out is set. Returns the HTTP status code. */
static inline int sample_bridge_handle_(const SampleBridgeRequest *req,
                                        char *resp, size_t resp_cap,
                                        SampleHandoff *queued_meta,
                                        char *queued_source, size_t queued_cap,
                                        size_t *queued_len, int *queued_out) {
  int origin_ok;
  const char *body = "{\"error\":\"bad request\"}";
  int status = 400;
  const char *text = "Bad Request";
  char small_body[256];
  if (queued_out)
    *queued_out = 0;
  if (!req || !resp || !resp_cap)
    return 0;
  origin_ok = req->has_origin && !strcmp(req->origin, SAMPLE_BRIDGE_ORIGIN);
  if (req->has_origin && !origin_ok) {
    (void)sample_bridge_write_response_(resp, resp_cap, 403, "Forbidden", NULL,
                                        0, "{\"error\":\"forbidden origin\"}");
    return 403;
  }
  if (!strcmp(req->method, "OPTIONS")) {
    if (strncmp(req->path, "/v1/", 4) != 0) {
      status = 404;
      text = "Not Found";
      body = "{\"error\":\"not found\"}";
    } else {
      (void)sample_bridge_write_response_(
          resp, resp_cap, 200, "OK", origin_ok ? SAMPLE_BRIDGE_ORIGIN : NULL, 1,
          "{}");
      return 200;
    }
  } else if (!strcmp(req->path, "/v1/health")) {
    if (strcmp(req->method, "GET") != 0) {
      status = 405;
      text = "Method Not Allowed";
      body = "{\"error\":\"method not allowed\"}";
    } else {
      status = 200;
      text = "OK";
      body = "{\"ok\":true,\"version\":\"" SAMPLE_HANDOFF_VERSION
             "\",\"editions\":[\"TurboCABOL\",\"TurboPasCard\","
             "\"TurboAdaBasic\",\"TurboCardaLog\",\"TurboKarda\","
             "\"TurboUplC\",\"TurboCardaQL\",\"TurboSPADA\","
             "\"TurboForthano\",\"TurboLamAda\",\"TurboLinAda\","
             "\"TurboAdaTalk\",\"TurboObjUplC\"]}";
    }
  } else if (!strcmp(req->path, "/v1/open")) {
    if (strcmp(req->method, "POST") != 0) {
      status = 405;
      text = "Method Not Allowed";
      body = "{\"error\":\"method not allowed\"}";
    } else if (req->content_length > (long)SAMPLE_HANDOFF_MAX_SOURCE ||
               req->body_len > SAMPLE_HANDOFF_MAX_SOURCE) {
      status = 413;
      text = "Payload Too Large";
      body = "{\"error\":\"bundle exceeds 1 MiB\"}";
    } else if (!queued_meta || !queued_source || !queued_len ||
               !sample_handoff_parse_json_(req->body, req->body_len,
                                           queued_meta, queued_source,
                                           queued_cap, queued_len)) {
      status = 400;
      text = "Bad Request";
      body = "{\"error\":\"invalid turbo-bundle/1\"}";
    } else {
      int n = snprintf(small_body, sizeof small_body, "{\"queued\":\"%.10s\"}",
                       queued_meta->id);
      if (n < 0 || (size_t)n >= sizeof small_body) {
        status = 400;
        text = "Bad Request";
      } else {
        if (queued_out)
          *queued_out = 1;
        (void)sample_bridge_write_response_(
            resp, resp_cap, 202, "Accepted",
            origin_ok ? SAMPLE_BRIDGE_ORIGIN : NULL, 0, small_body);
        return 202;
      }
    }
  } else {
    status = 404;
    text = "Not Found";
    body = "{\"error\":\"not found\"}";
  }
  (void)sample_bridge_write_response_(resp, resp_cap, status, text,
                                      origin_ok ? SAMPLE_BRIDGE_ORIGIN : NULL,
                                      0, body);
  return status;
}
#ifndef TURBO_C_NO_HOST
static inline int sample_bridge_open_(SampleBridge *bridge, int port) {
  struct sockaddr_in addr;
  int flags, one = 1;
  if (!bridge || port <= 0 || port > 65535)
    return 0;
  memset(bridge, 0, sizeof *bridge);
  bridge->fd = -1;
  bridge->fd = socket(AF_INET, SOCK_STREAM, 0);
  if (bridge->fd < 0)
    return 0;
  (void)setsockopt(bridge->fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)port);
  addr.sin_addr.s_addr = htonl(0x7f000001u); /* 127.0.0.1 only. */
  if (bind(bridge->fd, (struct sockaddr *)&addr, sizeof addr) != 0 ||
      listen(bridge->fd, 4) != 0) {
    (void)close(bridge->fd);
    bridge->fd = -1;
    return 0;
  }
  flags = fcntl(bridge->fd, F_GETFL, 0);
  if (flags < 0 || fcntl(bridge->fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    (void)close(bridge->fd);
    bridge->fd = -1;
    return 0;
  }
  return 1;
}
/* Non-blocking poll: accepts and answers at most one request. Returns 1
 * when a request was handled; a valid POST /v1/open queues the bundle. */
static inline int sample_bridge_poll_(SampleBridge *bridge) {
  struct sockaddr_in peer;
  socklen_t plen = sizeof peer;
  int client, flags;
  char *buf;
  char resp[4096];
  size_t cap = SAMPLE_HANDOFF_MAX_SOURCE + 16384u, used = 0;
  SampleBridgeRequest req;
  SampleHandoff meta;
  size_t qlen = 0;
  int queued = 0, status;
  if (!bridge || bridge->fd < 0)
    return 0;
  client = accept(bridge->fd, (struct sockaddr *)&peer, &plen);
  if (client < 0)
    return 0;
  flags = fcntl(client, F_GETFL, 0);
  if (flags >= 0)
    (void)fcntl(client, F_SETFL, flags | O_NONBLOCK);
  buf = (char *)malloc(cap);
  if (!buf) {
    (void)close(client);
    return 0;
  }
  {
    struct pollfd pfd;
    pfd.fd = client;
    pfd.events = POLLIN;
    pfd.revents = 0;
    (void)poll(&pfd, 1, 250);
  }
  for (;;) {
    ssize_t n;
    if (used >= cap)
      break;
    n = read(client, buf + used, cap - used);
    if (n > 0) {
      used += (size_t)n;
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    break; /* EAGAIN or peer close: answer what arrived. */
  }
  memset(&meta, 0, sizeof meta);
  if (used && sample_bridge_parse_request_(buf, used, &req)) {
    status = sample_bridge_handle_(
        &req, resp, sizeof resp, &meta, bridge->pending_source,
        SAMPLE_HANDOFF_MAX_SOURCE + 1u, &qlen, &queued);
    if (queued) {
      bridge->pending = meta;
      bridge->pending_len = qlen;
      bridge->pending_source[qlen] = 0;
      bridge->has_pending = 1;
    }
    (void)status;
    {
      size_t off = 0, rlen = strlen(resp);
      while (off < rlen) {
        ssize_t n = write(client, resp + off, rlen - off);
        if (n < 0) {
          if (errno == EINTR)
            continue;
          break;
        }
        if (!n)
          break;
        off += (size_t)n;
      }
    }
    free(buf);
    (void)close(client);
    return 1;
  }
  free(buf);
  (void)close(client);
  return 1;
}
static inline void sample_bridge_close_(SampleBridge *bridge) {
  if (!bridge)
    return;
  if (bridge->fd >= 0)
    (void)close(bridge->fd);
  bridge->fd = -1;
  bridge->has_pending = 0;
  bridge->pending_len = 0;
}
static inline int sample_bridge_take_pending_(SampleBridge *bridge,
                                              SampleHandoff *meta, char *source,
                                              size_t cap, size_t *len_out) {
  if (!bridge || !bridge->has_pending || !meta || !source || !len_out ||
      cap <= bridge->pending_len)
    return 0;
  *meta = bridge->pending;
  memcpy(source, bridge->pending_source, bridge->pending_len);
  source[bridge->pending_len] = 0;
  *len_out = bridge->pending_len;
  bridge->has_pending = 0;
  bridge->pending_len = 0;
  memset(&bridge->pending, 0, sizeof bridge->pending);
  return 1;
}
#endif
#endif
