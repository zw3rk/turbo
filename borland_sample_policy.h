/* Command-line argument parsing, canonical language aliases, and printable
 * control-code sanitization.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_POLICY_H
#define TIMUI_BORLAND_SAMPLE_POLICY_H
#ifndef TIMUI_H
#error "include timui.h before this sample helper"
#endif
#include "turbo_c_adapter.h"
typedef struct {
  const char *path;
  const char *lang;
  uint64_t frames, compile_timeout_ms;
  int demo, ascii, cancel_compile, help, read_only, emacs_keys;
  /* 0 = Checked (defensive), 1 = --unchecked (ledger-trust). */
  int check_mode, check_mode_set;
  /* WASM -> native handoff (borland_sample_handoff.h). Borrows argv. */
  const char *import_path;
  int force;
  const char *open_url;
  int bridge;
} BorlandSampleArgs;

static inline int borland_sample_number_(const char *text, uint64_t limit,
                                         uint64_t *out) {
  uint64_t n = 0;
  size_t i = 0;
  if (!text || !text[0])
    return 0;
  while (text[i]) {
    unsigned char c = (unsigned char)text[i++];
    if (c < '0' || c > '9' || n > limit / 10u)
      return 0;
    n = n * 10u + (uint64_t)(c - '0');
    if (n > limit)
      return 0;
  }
  if (!n)
    return 0;
  *out = n;
  return 1;
}

#define BORLAND_SAMPLE_LANG_C11_ALIASES "c", "c11", "C", "C11"
#define BORLAND_SAMPLE_LANG_HASKELL_ALIASES "haskell", "hs", "Haskell"
#define BORLAND_SAMPLE_LANG_SCHEME_ALIASES                                     \
  "scheme", "chez", "ss", "scm", "Scheme"
#define BORLAND_SAMPLE_LANG_PROLOG_ALIASES "prolog", "pl", "Prolog"
#define BORLAND_SAMPLE_LANG_CABOL_ALIASES                                      \
  "cabol", "CABOL", "Cabol", "turbocabol", "TurboCABOL"
#define BORLAND_SAMPLE_LANG_PASCARD_ALIASES                                    \
  "pascard", "PASCARD", "PasCard", "turbopascard", "TurboPasCard"
#define BORLAND_SAMPLE_LANG_ADABASIC_ALIASES                                   \
  "adabasic", "ADABASIC", "AdaBasic", "abas", "turboadabasic", "TurboAdaBasic"
#define BORLAND_SAMPLE_LANG_CARDALOG_ALIASES                                   \
  "cardalog", "CARDALOG", "CardaLog", "clog", "turbocardalog", "TurboCardaLog"
#define BORLAND_SAMPLE_LANG_KARDA_ALIASES                                      \
  "karda", "KARDA", "Karda", "turbokarda", "TurboKarda"
#define BORLAND_SAMPLE_LANG_UPLC_ALIASES                                       \
  "uplc", "uplcc", "upc", "UplC", "turbouplc", "TurboUplC"
#define BORLAND_SAMPLE_LANG_CARDAQL_ALIASES                                    \
  "cardaql", "CARDAQL", "CardaQL", "upql", "turbocardaql", "TurboCardaQL"
#define BORLAND_SAMPLE_LANG_SPADA_ALIASES                                      \
  "spada", "SPADA", "Spada", "ada", "turbospada", "TurboSPADA"
#define BORLAND_SAMPLE_LANG_FORTHANO_ALIASES                                   \
  "forthano", "FORTHANO", "Forthano", "4th", "turboforthano", "TurboForthano"
#define BORLAND_SAMPLE_LANG_LAMADA_ALIASES                                     \
  "lamada", "LAMADA", "LamAda", "lama", "turbolamada", "TurboLamAda"
#define BORLAND_SAMPLE_LANG_LINADA_ALIASES                                     \
  "linada", "LINADA", "LinAda", "lina", "turbolinada", "TurboLinAda"
#define BORLAND_SAMPLE_LANG_ADATALK_ALIASES                                    \
  "adatalk", "ADATALK", "AdaTalk", "atalk", "turboadatalk", "TurboAdaTalk"
#define BORLAND_SAMPLE_LANG_OBJUPLC_ALIASES                                    \
  "objuplc", "OBJUPLC", "Obj-uplC", "obj-uplc", "turboobjuplc", "TurboObjUplC"
/* Deliberately no "cobol" alias: --lang cobol stays rejected. */
#define BORLAND_SAMPLE_ALL_LANG_ALIASES                                        \
  BORLAND_SAMPLE_LANG_C11_ALIASES, BORLAND_SAMPLE_LANG_HASKELL_ALIASES,        \
      BORLAND_SAMPLE_LANG_SCHEME_ALIASES, BORLAND_SAMPLE_LANG_PROLOG_ALIASES,  \
      BORLAND_SAMPLE_LANG_CABOL_ALIASES, BORLAND_SAMPLE_LANG_PASCARD_ALIASES,  \
      BORLAND_SAMPLE_LANG_ADABASIC_ALIASES,                                    \
      BORLAND_SAMPLE_LANG_CARDALOG_ALIASES, BORLAND_SAMPLE_LANG_KARDA_ALIASES, \
      BORLAND_SAMPLE_LANG_UPLC_ALIASES, BORLAND_SAMPLE_LANG_CARDAQL_ALIASES,   \
      BORLAND_SAMPLE_LANG_SPADA_ALIASES, BORLAND_SAMPLE_LANG_FORTHANO_ALIASES, \
      BORLAND_SAMPLE_LANG_LAMADA_ALIASES, BORLAND_SAMPLE_LANG_LINADA_ALIASES,  \
      BORLAND_SAMPLE_LANG_ADATALK_ALIASES, BORLAND_SAMPLE_LANG_OBJUPLC_ALIASES

/* Validates --lang / TIMUI_LANG identifiers against built-in profiles. */
static inline int borland_sample_lang_valid_(const char *lang) {
  static const char *const valid[] = {BORLAND_SAMPLE_ALL_LANG_ALIASES};
  size_t i;
  if (!lang || !lang[0])
    return 0;
  for (i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
    if (!strcmp(lang, valid[i]))
      return 1;
  }
  return 0;
}

/* Argument/path borrows last through main. Invalid syntax never changes out.
 * --demo intentionally edits and saves its explicit path; --frames bounds a
 * normal capture without injecting commands or performing implicit saves. */
static inline TurboCResult borland_sample_parse_args(int argc,
                                                     const char *const *argv,
                                                     const char *default_path,
                                                     BorlandSampleArgs *out) {
  BorlandSampleArgs value;
  int i, explicit_path = 0, literal_path = 0;
  if (argc < 1 || !argv || !out || !turbo_c_path_valid_(default_path))
    return TURBO_C_INVALID_ARGUMENT;
  memset(&value, 0, sizeof value);
  value.path = default_path;
  value.compile_timeout_ms = 30000;
  for (i = 1; i < argc; ++i) {
    const char *arg = argv[i];
    if (!arg)
      return TURBO_C_INVALID_ARGUMENT;
    if (!literal_path && arg[0] == '-') {
      if (!strcmp(arg, "--"))
        literal_path = 1;
      else if (!strcmp(arg, "--help"))
        value.help = 1;
      else if (!strcmp(arg, "--demo"))
        value.demo = 1;
      else if (!strcmp(arg, "--ascii"))
        value.ascii = 1;
      else if (!strcmp(arg, "--read-only"))
        value.read_only = 1;
      else if (!strcmp(arg, "--keys")) {
        if (++i >= argc || !argv[i])
          return TURBO_C_INVALID_ARGUMENT;
        if (!strcmp(argv[i], "emacs"))
          value.emacs_keys = 1;
        else if (!strcmp(argv[i], "borland"))
          value.emacs_keys = 0;
        else
          return TURBO_C_INVALID_ARGUMENT;
      } else if (!strcmp(arg, "--cancel-compile"))
        value.cancel_compile = 1;
      else if (!strcmp(arg, "--unchecked")) {
        value.check_mode = 1;
        value.check_mode_set = 1;
      } else if (!strcmp(arg, "--checked")) {
        value.check_mode = 0;
        value.check_mode_set = 1;
      } else if (!strcmp(arg, "--force")) {
        value.force = 1;
      } else if (!strcmp(arg, "--bridge")) {
        value.bridge = 1;
      } else if (!strcmp(arg, "--import")) {
        if (++i >= argc || !argv[i] || !argv[i][0] ||
            !turbo_c_path_valid_(argv[i]))
          return TURBO_C_INVALID_ARGUMENT;
        value.import_path = argv[i];
      } else if (!strncmp(arg, "--import=", 9)) {
        if (!arg[9] || !turbo_c_path_valid_(arg + 9))
          return TURBO_C_INVALID_ARGUMENT;
        value.import_path = arg + 9;
      } else if (!strcmp(arg, "--open-url")) {
        if (++i >= argc || !argv[i] || !argv[i][0])
          return TURBO_C_INVALID_ARGUMENT;
        value.open_url = argv[i];
      } else if (!strncmp(arg, "--open-url=", 11)) {
        if (!arg[11])
          return TURBO_C_INVALID_ARGUMENT;
        value.open_url = arg + 11;
      } else if (!strcmp(arg, "--lang")) {
        if (++i >= argc || !borland_sample_lang_valid_(argv[i]))
          return TURBO_C_INVALID_ARGUMENT;
        value.lang = argv[i];
      } else if (!strncmp(arg, "--lang=", 7)) {
        if (!borland_sample_lang_valid_(arg + 7))
          return TURBO_C_INVALID_ARGUMENT;
        value.lang = arg + 7;
      } else if (!strcmp(arg, "--frames")) {
        if (++i >= argc ||
            !borland_sample_number_(argv[i], 100000, &value.frames))
          return TURBO_C_INVALID_ARGUMENT;
      } else if (!strcmp(arg, "--compile-timeout-ms")) {
        if (++i >= argc ||
            !borland_sample_number_(argv[i], 600000, &value.compile_timeout_ms))
          return TURBO_C_INVALID_ARGUMENT;
      } else
        return TURBO_C_INVALID_ARGUMENT;
    } else {
      if (explicit_path || !turbo_c_path_valid_(arg))
        return TURBO_C_INVALID_ARGUMENT;
      value.path = arg;
      explicit_path = 1;
    }
  }
  if ((value.demo && (!explicit_path || value.read_only)) ||
      (value.cancel_compile && !value.demo))
    return TURBO_C_INVALID_ARGUMENT;
  *out = value;
  return TURBO_C_OK;
}

/* Keep canonical UTF-8 text; show ASCII controls as caret notation and invalid
 * bytes/C1 controls as '?'. Newlines remain layout delimiters, tabs become
 * spaces. This result belongs in cell drawing, never raw terminal writes.
 * Capacity truncates before a codepoint/replacement and always NUL-terminates.
 * Source/output storage must not overlap. */
static inline size_t borland_sample_printable(const char *bytes, size_t length,
                                              char *out, size_t capacity) {
  size_t i = 0, used = 0;
  if (!out || !capacity || (!bytes && length))
    return 0;
  while (i < length) {
    unsigned char c = (unsigned char)bytes[i];
    char encoded[4];
    const char *text = bytes + i;
    size_t input = 1, count = 1;
    if (c == '\t') {
      encoded[0] = ' ';
      text = encoded;
    } else if ((c < 32u && c != '\n') || c == 127u) {
      encoded[0] = '^';
      encoded[1] = c == 127u ? '?' : (char)(c + 64u);
      text = encoded;
      count = 2;
    } else if (c >= 128u) {
      uint32_t cp = 0;
      int n = timui_utf8_decode(bytes + i, length - i, &cp);
      int canonical = timui_utf8_encode(cp, encoded);
      if (n > 0 && canonical == n && !memcmp(encoded, bytes + i, (size_t)n)) {
        input = (size_t)n;
        count = input;
        if (cp < 160u) {
          encoded[0] = '?';
          text = encoded;
          count = 1;
        }
      } else {
        encoded[0] = '?';
        text = encoded;
      }
    }
    if (count >= capacity - used)
      break;
    memcpy(out + used, text, count);
    used += count;
    i += input;
  }
  out[used] = 0;
  return used;
}

/* Strips ANSI CSI/OSC escapes and CLI build headers, normalizes newlines, and
 * copies UTF-8-valid printable text into dst without splitting codepoints. */
static inline size_t borland_sample_ed_clean(const char *src, size_t len,
                                             char *dst, size_t cap) {
  size_t i = 0, j = 0, start = 0;
  if (!dst || cap == 0)
    return 0;
  if (!src && len > 0) {
    dst[0] = '\0';
    return 0;
  }
  while (i < len && j + 1 < cap) {
    unsigned char c = (unsigned char)src[i];
    if (c == 0x1bu && i + 1 < len && src[i + 1] == '[') {
      i += 2;
      while (i < len &&
             ((unsigned char)src[i] < 0x40u || (unsigned char)src[i] > 0x7eu))
        ++i;
      if (i < len)
        ++i;
    } else if (c == 0x1bu && i + 1 < len && src[i + 1] == ']') {
      i += 2;
      while (i < len && src[i] != '\a' &&
             !(src[i] == 0x1bu && i + 1 < len && src[i + 1] == '\\'))
        ++i;
      if (i < len && src[i] == '\a')
        ++i;
      else if (i + 1 < len && src[i] == 0x1bu && src[i + 1] == '\\')
        i += 2;
    } else if (c == '\r') {
      if (!(i + 1 < len && src[i + 1] == '\n'))
        dst[j++] = '\n';
      ++i;
    } else if (c == '\n' || c == '\t' || (c >= 0x20u && c < 0x7fu)) {
      dst[j++] = (char)c;
      ++i;
    } else if (c >= 0x80u) {
      uint32_t cp = 0;
      int adv = timui_utf8_decode(src + i, len - i, &cp);
      if (adv > 0 && cp >= 160u && cp != 0xFFFDu) {
        if (j + (size_t)adv >= cap)
          break;
        memcpy(dst + j, src + i, (size_t)adv);
        j += (size_t)adv;
        i += (size_t)adv;
      } else {
        if (cp != 0xFFFDu)
          dst[j++] = ' ';
        ++i;
      }
    } else {
      dst[j++] = ' ';
      ++i;
    }
  }
  while (start < j && (dst[start] == '\n' || dst[start] == ' '))
    ++start;
  if (j - start >= 7 && !memcmp(dst + start, "> build", 7)) {
    const char *nl = (const char *)memchr(dst + start, '\n', j - start);
    start = nl ? (size_t)(nl - dst + 1) : j;
    while (start < j && (dst[start] == '\n' || dst[start] == ' '))
      ++start;
  }
  if (start > 0 && start < j)
    memmove(dst, dst + start, j - start);
  j -= start;
  while (j > 0 &&
         (dst[j - 1] == ' ' || dst[j - 1] == '\n' || dst[j - 1] == '\t'))
    --j;
  dst[j] = '\0';
  return j;
}
#endif
