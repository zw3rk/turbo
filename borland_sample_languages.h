/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Pluggable Language Profiles (C11, Haskell, Chez Scheme, Prolog), Workbench
 * Profiles, and Language Resolver. */
#ifndef TIMUI_BORLAND_SAMPLE_LANGUAGES_H
#define TIMUI_BORLAND_SAMPLE_LANGUAGES_H

#define SAMPLE_ARRAY_LEN_(a) (sizeof(a) / sizeof((a)[0]))

static bool sample_intel_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_intel_is_ident_char_(char c) {
  return sample_intel_is_ident_start_(c) || (c >= '0' && c <= '9');
}

static inline size_t sample_skip_ws_(const char *line, size_t len, size_t pos) {
  while (pos < len && (line[pos] == ' ' || line[pos] == '\t'))
    ++pos;
  return pos;
}

static inline size_t sample_scan_ident_(const char *line, size_t len,
                                        size_t pos, bool (*is_char)(char)) {
  while (pos < len && is_char(line[pos]))
    ++pos;
  return pos;
}

static inline size_t sample_scan_ident_utf8_(const char *s, size_t len,
                                             size_t pos,
                                             bool (*is_char)(char)) {
  while (pos < len && (is_char(s[pos]) || (unsigned char)s[pos] >= 128u))
    ++pos;
  return pos;
}

static inline size_t sample_match_kw_ws_(const char *line, size_t len,
                                         size_t pos, const char *kw) {
  size_t kl = strlen(kw);
  if (pos + kl <= len && !memcmp(line + pos, kw, kl) &&
      (pos + kl == len || line[pos + kl] == ' ' || line[pos + kl] == '\t'))
    return sample_skip_ws_(line, len, pos + kl);
  return 0;
}

typedef struct {
  const char *kw;
  SampleSymbolKind kind;
} SampleKwKind;

static inline size_t sample_match_kw_kind_(const char *line, size_t len,
                                           size_t pos,
                                           const SampleKwKind *table,
                                           size_t table_len,
                                           SampleSymbolKind *out_kind) {
  for (size_t k = 0; k < table_len; ++k) {
    size_t next = sample_match_kw_ws_(line, len, pos, table[k].kw);
    if (next) {
      *out_kind = table[k].kind;
      return next;
    }
  }
  return 0;
}

static inline bool sample_kw_match_(const char *s, size_t len,
                                    const char *const *kw, size_t count) {
  size_t i;
  if (!s || !len || !kw)
    return false;
  for (i = 0; i < count; ++i) {
    if (kw[i] && strlen(kw[i]) == len && !memcmp(s, kw[i], len))
      return true;
  }
  return false;
}

#define SAMPLE_KW_MATCH_(s, len, table)                                        \
  sample_kw_match_((s), (len), (table), SAMPLE_ARRAY_LEN_(table))

static void sample_intel_copy_trimmed_(char *dst, size_t cap, const char *src,
                                       size_t len) {
  size_t i = 0, j = 0;
  bool last_space = true;
  if (!cap)
    return;
  while (i < len && j + 1 < cap) {
    char c = src[i++];
    if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
      if (!last_space && j + 1 < cap) {
        dst[j++] = ' ';
        last_space = true;
      }
    } else if ((unsigned char)c >= 0x20) {
      dst[j++] = c;
      last_space = false;
    }
  }
  if (j > 0 && dst[j - 1] == ' ')
    --j;
  dst[j] = '\0';
}

static inline bool sample_symbol_is_dup_(const SampleSymbol *out, size_t count,
                                         const char *name, size_t len) {
  return count > 0 && strlen(out[count - 1].name) == len &&
         !memcmp(out[count - 1].name, name, len);
}

static const char *sample_symbol_kind_tag_(SampleSymbolKind kind) {
  static const char *const tags[] = {"fn",   "struct", "enum",
                                     "type", "macro",  "hdr"};
  return (size_t)kind < SAMPLE_ARRAY_LEN_(tags) ? tags[kind] : "sym";
}

typedef struct {
  const TimuiBorlandTextSnapshot *snap;
  size_t next_idx, line_idx, lstart, len, indent;
  const char *line;
} SampleLineIter;

static inline bool sample_line_next_(SampleLineIter *it) {
  if (!it || !it->snap || !it->snap->bytes.ptr)
    return false;
  while (it->next_idx < it->snap->line_count) {
    size_t idx = it->next_idx++, lstart = 0, lend = 0, ldend = 0;
    if (timui_borland_text_line(it->snap, idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    it->line_idx = idx;
    it->lstart = lstart;
    it->line = it->snap->bytes.ptr + lstart;
    it->len = lend - lstart;
    it->indent = sample_skip_ws_(it->line, it->len, 0);
    return true;
  }
  return false;
}

static inline void sample_symbol_push_at_(SampleSymbol *out, size_t *count,
                                          size_t cap, const SampleLineIter *it,
                                          size_t id_start, size_t id_len,
                                          size_t sig_off,
                                          SampleSymbolKind kind) {
  SampleSymbol *sym;
  size_t nlen;
  if (!out || !count || *count >= cap || !it || !it->line || !id_len)
    return;
  sym = &out[(*count)++];
  nlen = id_len < sizeof(sym->name) - 1u ? id_len : sizeof(sym->name) - 1u;
  memcpy(sym->name, it->line + id_start, nlen);
  sym->name[nlen] = '\0';
  sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature),
                             it->line + sig_off, it->len - sig_off);
  sym->line = it->line_idx;
  sym->byte_offset = it->lstart + id_start;
  sym->kind = kind;
}

static inline size_t sample_lex_quoted_(const char *s, size_t len, size_t off,
                                        char quote) {
  ++off;
  while (off < len) {
    if (s[off] == '\\' && off + 1u < len) {
      off += 2u;
      continue;
    }
    if (s[off] == quote) {
      ++off;
      break;
    }
    ++off;
  }
  return off;
}

static inline size_t sample_lex_line_comment_(const char *s, size_t len,
                                              size_t off) {
  while (off < len && s[off] != '\r' && s[off] != '\n')
    ++off;
  return off;
}

static inline size_t sample_lex_block_comment_(const char *s, size_t len,
                                               size_t off, const char *open2,
                                               const char *close2, bool nest) {
  size_t depth = 1;
  off += 2;
  while (off < len && depth > 0) {
    if (nest && off + 1 < len && s[off] == open2[0] && s[off + 1] == open2[1]) {
      ++depth;
      off += 2;
    } else if (off + 1 < len && s[off] == close2[0] &&
               s[off + 1] == close2[1]) {
      --depth;
      off += 2;
    } else {
      ++off;
    }
  }
  return off;
}

static inline size_t sample_lex_skip_ws_(const char *s, size_t len,
                                         size_t off) {
  while (off < len &&
         (s[off] == ' ' || s[off] == '\t' || s[off] == '\r' || s[off] == '\n'))
    ++off;
  return off;
}

static inline size_t sample_lex_number_(const char *s, size_t len, size_t off,
                                        const char *extra_chars) {
  while (off < len) {
    char nc = s[off];
    if ((nc >= '0' && nc <= '9') || (nc >= 'a' && nc <= 'f') ||
        (nc >= 'A' && nc <= 'F') ||
        (extra_chars && strchr(extra_chars, nc) != NULL))
      ++off;
    else
      break;
  }
  return off;
}

static inline size_t sample_lex_utf8_step_(const char *s, size_t len,
                                           size_t off) {
  if ((unsigned char)s[off] >= 128u) {
    uint32_t cp = 0;
    int n = timui_utf8_decode(s + off, len - off, &cp);
    return off + (n > 0 ? (size_t)n : 1u);
  }
  return off + 1u;
}

static inline void sample_lex_emit_(const TimuiBorlandTextSnapshot *s,
                                    TimuiBorlandDecoration *spans,
                                    size_t *count, size_t begin, size_t end,
                                    TimuiBorlandSyntaxRole role) {
  if (role == TIMUI_BORLAND_SYNTAX_PLAIN || begin >= end)
    return;
  if (spans) {
    spans[*count] = (TimuiBorlandDecoration){s->document_id,
                                             s->generation,
                                             s->revision,
                                             begin,
                                             end,
                                             TIMUI_BORLAND_DECORATION_SYNTAX,
                                             role,
                                             0};
  }
  ++(*count);
}

static inline void sample_scan_block_comment_(const char *line, size_t len,
                                              int *depth, const char *open2,
                                              const char *close2,
                                              const char *line_comment) {
  size_t p = 0;
  size_t lc_len = line_comment ? strlen(line_comment) : 0;
  while (p < len) {
    if (*depth == 0 && lc_len > 0 && p + lc_len <= len &&
        !memcmp(line + p, line_comment, lc_len))
      break;
    if (p + 1 < len && line[p] == open2[0] && line[p + 1] == open2[1]) {
      (*depth)++;
      p += 2;
    } else if (*depth > 0 && p + 1 < len && line[p] == close2[0] &&
               line[p + 1] == close2[1]) {
      (*depth)--;
      p += 2;
    } else {
      p++;
    }
  }
}

/* =========================================================================
 * 1. C11 PROFILE
 * ========================================================================= */

static const char *const sample_c11_keywords_[] = {
    "include",  "define",   "ifdef",   "ifndef", "endif",  "pragma", "struct",
    "typedef",  "enum",     "union",   "static", "inline", "const",  "unsigned",
    "uint64_t", "uint32_t", "size_t",  "int",    "char",   "void",   "bool",
    "true",     "false",    "NULL",    "return", "sizeof", "switch", "case",
    "break",    "continue", "default", "while",  "for",    "if",     "else"};

static bool sample_intel_is_c_keyword_(const char *s, size_t len) {
  return SAMPLE_KW_MATCH_(s, len, sample_c11_keywords_);
}

/* Fast structural AST / symbol outline parser for C11 source buffers.
 * Populates up to `cap` symbols in `out` and returns the count. */
static size_t sample_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                    SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int brace_depth = 0;
  bool in_block_comment = false;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    /* Preprocessor directives at top level or indented */
    if (!in_block_comment && it.indent < it.len && it.line[it.indent] == '#') {
      size_t d = sample_skip_ws_(it.line, it.len, it.indent + 1);
      d = sample_match_kw_ws_(it.line, it.len, d, "define");
      if (d && d < it.len && sample_intel_is_ident_start_(it.line[d])) {
        size_t id_end =
            sample_scan_ident_(it.line, it.len, d, sample_intel_is_ident_char_);
        sample_symbol_push_at_(out, &count, cap, &it, d, id_end - d, it.indent,
                               SAMPLE_SYM_MACRO);
      }
    }
    /* Top-level C declarations and function definitions (brace_depth == 0). */
    if (!in_block_comment && brace_depth == 0 && it.indent == 0 && it.len > 0 &&
        it.line[0] != '#' &&
        !(it.len >= 2 && it.line[0] == '/' &&
          (it.line[1] == '/' || it.line[1] == '*'))) {
      static const SampleKwKind kC11Types[] = {{"typedef", SAMPLE_SYM_TYPEDEF},
                                               {"struct", SAMPLE_SYM_STRUCT},
                                               {"enum", SAMPLE_SYM_ENUM}};
      SampleSymbolKind tkind = SAMPLE_SYM_TYPEDEF;
      size_t p = sample_match_kw_kind_(it.line, it.len, 0, kC11Types,
                                       SAMPLE_ARRAY_LEN_(kC11Types), &tkind);
      if (p) {
        if (tkind == SAMPLE_SYM_TYPEDEF) {
          static const char *const kSub[] = {"struct", "enum", "union"};
          for (size_t si = 0; si < SAMPLE_ARRAY_LEN_(kSub); ++si) {
            size_t p2 = sample_match_kw_ws_(it.line, it.len, p, kSub[si]);
            if (p2) {
              p = p2;
              break;
            }
          }
        }
        size_t id_end =
            sample_scan_ident_(it.line, it.len, p, sample_intel_is_ident_char_);
        if (id_end > p && sample_intel_is_ident_start_(it.line[p]))
          sample_symbol_push_at_(out, &count, cap, &it, p, id_end - p, 0,
                                 tkind);
      } else {
        /* Top-level function definition: identifier followed by '('. */
        const char *paren = (const char *)memchr(it.line, '(', it.len);
        const char *semi = (const char *)memchr(it.line, ';', it.len);
        const char *eq = (const char *)memchr(it.line, '=', it.len);
        if (paren && (!semi || semi > paren) && (!eq || eq > paren)) {
          size_t name_end = (size_t)(paren - it.line);
          while (name_end > 0 && (it.line[name_end - 1] == ' ' ||
                                  it.line[name_end - 1] == '\t'))
            --name_end;
          size_t name_start = name_end;
          while (name_start > 0 &&
                 sample_intel_is_ident_char_(it.line[name_start - 1]))
            --name_start;
          if (name_end > name_start &&
              sample_intel_is_ident_start_(it.line[name_start]) &&
              !sample_intel_is_c_keyword_(it.line + name_start,
                                          name_end - name_start)) {
            sample_symbol_push_at_(out, &count, cap, &it, name_start,
                                   name_end - name_start, 0,
                                   SAMPLE_SYM_FUNCTION);
          }
        }
      }
    }
    /* Update brace depth & comment state across the line */
    char quote = 0;
    for (size_t i = 0; i < it.len; ++i) {
      char c = it.line[i], next = (i + 1 < it.len) ? it.line[i + 1] : '\0';
      if (in_block_comment) {
        if (c == '*' && next == '/') {
          in_block_comment = false;
          ++i;
        }
      } else if (quote) {
        if (c == '\\' && i + 1 < it.len)
          ++i;
        else if (c == quote)
          quote = 0;
      } else if (c == '/' && next == '/') {
        break;
      } else if (c == '/' && next == '*') {
        in_block_comment = true;
        ++i;
      } else if (c == '"' || c == '\'') {
        quote = c;
      } else if (c == '{') {
        ++brace_depth;
      } else if (c == '}' && brace_depth > 0) {
        --brace_depth;
      }
    }
  }
  return count;
}

static const SampleStdDoc sample_std_docs_[] = {
    {"printf", "int printf(const char *fmt, ...) — <stdio.h> Formatted output"},
    {"fprintf", "int fprintf(FILE *stream, const char *fmt, ...) — <stdio.h> "
                "Stream output"},
    {"snprintf", "int snprintf(char *buf, size_t size, const char *fmt, ...) — "
                 "<stdio.h> Bounded format"},
    {"puts", "int puts(const char *s) — <stdio.h> Write string and newline"},
    {"fgets",
     "char *fgets(char *s, int size, FILE *stream) — <stdio.h> Read line"},
    {"fopen",
     "FILE *fopen(const char *path, const char *mode) — <stdio.h> Open stream"},
    {"fclose", "int fclose(FILE *stream) — <stdio.h> Close stream"},
    {"fread", "size_t fread(void *ptr, size_t size, size_t nmemb, FILE "
              "*stream) — <stdio.h>"},
    {"fwrite", "size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE "
               "*stream) — <stdio.h>"},
    {"malloc", "void *malloc(size_t size) — <stdlib.h> Allocate heap memory"},
    {"calloc", "void *calloc(size_t nmemb, size_t size) — <stdlib.h> "
               "Zero-initialized allocation"},
    {"realloc", "void *realloc(void *ptr, size_t size) — <stdlib.h> Resize "
                "heap allocation"},
    {"free", "void free(void *ptr) — <stdlib.h> Release heap memory"},
    {"exit", "void exit(int status) — <stdlib.h> Terminate process"},
    {"abort", "void abort(void) — <stdlib.h> Abnormal process termination"},
    {"getenv",
     "char *getenv(const char *name) — <stdlib.h> Read environment variable"},
    {"memcpy", "void *memcpy(void *dst, const void *src, size_t n) — "
               "<string.h> Copy bytes"},
    {"memmove", "void *memmove(void *dst, const void *src, size_t n) — "
                "<string.h> Overlap-safe copy"},
    {"memset",
     "void *memset(void *s, int c, size_t n) — <string.h> Fill memory"},
    {"memcmp", "int memcmp(const void *s1, const void *s2, size_t n) — "
               "<string.h> Compare bytes"},
    {"strlen", "size_t strlen(const char *s) — <string.h> String byte length"},
    {"strcmp",
     "int strcmp(const char *s1, const char *s2) — <string.h> Compare strings"},
    {"strncmp", "int strncmp(const char *s1, const char *s2, size_t n) — "
                "<string.h> Bounded compare"},
    {"strchr",
     "char *strchr(const char *s, int c) — <string.h> Locate char in string"},
    {"strstr", "char *strstr(const char *haystack, const char *needle) — "
               "<string.h> Locate substring"},
    {"assert",
     "void assert(scalar expression) — <assert.h> Diagnostic assertion"},
    {"main", "int main(int argc, char **argv) — Program entry point"}};

static const char *const sample_c11_extensions_[] = {".c", ".h", NULL};
static const char *const sample_c11_aliases_[] = {
    BORLAND_SAMPLE_LANG_C11_ALIASES, NULL};

static const SampleLanguageProfile sample_language_c11_ = {
    "C11",
    "c",
    "clangd",
    "CC",
    "cc",
    "CFLAGS",
    "lldb",
    .extensions = sample_c11_extensions_,
    sample_c11_aliases_,
    sample_intel_is_ident_start_,
    sample_intel_is_ident_char_,
    timui_borland_syntax_c,
    sample_outline_parse_,
    sample_std_docs_,
    SAMPLE_ARRAY_LEN_(sample_std_docs_),
    sample_c11_keywords_,
    SAMPLE_ARRAY_LEN_(sample_c11_keywords_),
    .irc_channel = "#c11"};

/* =========================================================================
 * 2. HASKELL PROFILE
 * ========================================================================= */

static const char *const sample_haskell_extensions_[] = {".hs", ".lhs", NULL};
static const char *const sample_haskell_aliases_[] = {
    BORLAND_SAMPLE_LANG_HASKELL_ALIASES, NULL};

static bool sample_haskell_is_ident_char_(char c) {
  return sample_intel_is_ident_start_(c) || (c >= '0' && c <= '9') || c == '\'';
}

static size_t
sample_haskell_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                              SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    /* Track nested {- ... -} across line */
    sample_scan_block_comment_(it.line, it.len, &comment_depth, "{-", "-}",
                               "--");

    if (comment_depth > 0 || it.len == 0 || it.indent > 0 ||
        (it.len >= 2 && it.line[0] == '-' && it.line[1] == '-'))
      continue;

    /* Check data, newtype, type */
    static const SampleKwKind kHaskellTypes[] = {
        {"data", SAMPLE_SYM_STRUCT},
        {"newtype", SAMPLE_SYM_STRUCT},
        {"type", SAMPLE_SYM_TYPEDEF},
    };
    SampleSymbolKind tkind = SAMPLE_SYM_STRUCT;
    size_t td = sample_match_kw_kind_(it.line, it.len, 0, kHaskellTypes,
                                      SAMPLE_ARRAY_LEN_(kHaskellTypes), &tkind);
    if (td && td < it.len && sample_intel_is_ident_start_(it.line[td])) {
      size_t id_end = sample_scan_ident_(it.line, it.len, td,
                                         sample_haskell_is_ident_char_);
      sample_symbol_push_at_(out, &count, cap, &it, td, id_end - td, 0, tkind);
      continue;
    }

    /* Check class */
    size_t cd = sample_match_kw_ws_(it.line, it.len, 0, "class");
    if (cd) {
      size_t k;
      for (k = cd; k + 2 <= it.len; ++k) {
        if (it.line[k] == '=' && it.line[k + 1] == '>') {
          cd = sample_skip_ws_(it.line, it.len, k + 2);
          break;
        }
      }
      if (cd < it.len && sample_intel_is_ident_start_(it.line[cd])) {
        size_t id_end = sample_scan_ident_(it.line, it.len, cd,
                                           sample_haskell_is_ident_char_);
        sample_symbol_push_at_(out, &count, cap, &it, cd, id_end - cd, 0,
                               SAMPLE_SYM_STRUCT);
        continue;
      }
    }

    /* Function or value binding at column 0 */
    if (sample_intel_is_ident_start_(it.line[0])) {
      size_t d =
          sample_scan_ident_(it.line, it.len, 0, sample_haskell_is_ident_char_);
      static const char *const ignored[] = {"module", "import", "instance",
                                            "default", "foreign"};
      if (SAMPLE_KW_MATCH_(it.line, d, ignored))
        continue;
      bool is_binding = false;
      size_t k;
      for (k = d; k < it.len; ++k) {
        if ((k + 1 < it.len && it.line[k] == ':' && it.line[k + 1] == ':') ||
            it.line[k] == '=') {
          is_binding = true;
          break;
        }
        if (it.line[k] == '-' && k + 1 < it.len && it.line[k + 1] == '-')
          break;
      }
      if (is_binding && !sample_symbol_is_dup_(out, count, it.line, d))
        sample_symbol_push_at_(out, &count, cap, &it, 0, d, 0,
                               SAMPLE_SYM_FUNCTION);
    }
  }
  return count;
}

static const SampleStdDoc sample_haskell_docs_[] = {
    {"map", "(a -> b) -> [a] -> [b] — Prelude list map"},
    {"filter", "(a -> Bool) -> [a] -> [a] — Prelude list filter"},
    {"foldr", "(a -> b -> b) -> b -> [t a] -> b — Right associative fold"},
    {"foldl'", "(b -> a -> b) -> b -> [t a] -> b — Strict left fold"},
    {"putStrLn", "String -> IO () — Write string and newline to stdout"},
    {"print", "Show a => a -> IO () — Print showable value to stdout"},
    {"readFile", "FilePath -> IO String — Read file content lazily"},
    {"writeFile", "FilePath -> String -> IO () — Write string to file"},
    {"fmap", "Functor f => (a -> b) -> f a -> f b — Functor mapping"},
    {"pure", "Applicative f => a -> f a — Lift value into applicative"}};

static const char *const sample_haskell_keywords_[] = {
    "module",  "where", "import",   "qualified", "data", "type",
    "newtype", "class", "instance", "deriving",  "let",  "in",
    "do",      "case",  "of",       "if",        "then", "else"};

static const SampleLanguageProfile sample_language_haskell_ = {
    "Haskell",
    "haskell",
    "haskell-language-server-wrapper",
    "GHC",
    "ghc",
    "GHCFLAGS",
    NULL,
    .extensions = sample_haskell_extensions_,
    sample_haskell_aliases_,
    sample_intel_is_ident_start_,
    sample_haskell_is_ident_char_,
    timui_borland_syntax_haskell,
    sample_haskell_outline_parse_,
    sample_haskell_docs_,
    SAMPLE_ARRAY_LEN_(sample_haskell_docs_),
    sample_haskell_keywords_,
    SAMPLE_ARRAY_LEN_(sample_haskell_keywords_),
    .irc_channel = "#haskell"};

/* =========================================================================
 * 3. CHEZ SCHEME PROFILE
 * ========================================================================= */

static const char *const sample_scheme_extensions_[] = {".ss", ".scm", ".sls",
                                                        NULL};
static const char *const sample_scheme_aliases_[] = {
    BORLAND_SAMPLE_LANG_SCHEME_ALIASES, NULL};

static bool sample_scheme_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c != '\0' && strchr("!$%&*/:<=>?^_~", c) != NULL);
}

static bool sample_scheme_is_ident_char_(char c) {
  return sample_scheme_is_ident_start_(c) || (c >= '0' && c <= '9') ||
         (c != '\0' && strchr("+-.@", c) != NULL);
}

static const char *const sample_scheme_keywords_[] = {
    "define",
    "define-syntax",
    "define-record-type",
    "lambda",
    "case-lambda",
    "let",
    "let*",
    "letrec",
    "letrec*",
    "let-values",
    "let*-values",
    "if",
    "cond",
    "case",
    "and",
    "or",
    "begin",
    "set!",
    "quote",
    "quasiquote",
    "unquote",
    "unquote-splicing",
    "syntax-rules",
    "syntax-case",
    "library",
    "import",
    "export",
    "call/cc",
    "call-with-current-continuation",
    "values",
    "call-with-values",
    "dynamic-wind",
    "else",
    "=>"};

typedef size_t (*SampleLexStepFn)(const char *src, size_t len, size_t off,
                                  TimuiBorlandSyntaxRole *out_role);

static size_t sample_lex_pass_(const TimuiBorlandTextSnapshot *s,
                               TimuiBorlandDecoration *spans, char line_comment,
                               const char *bopen, const char *bclose, bool nest,
                               SampleLexStepFn step_fn) {
  size_t off = 0, count = 0, len = s->length;
  const char *p = s->bytes.ptr;
  while (off < len) {
    size_t begin = off;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    unsigned char c = (unsigned char)p[off];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      off = sample_lex_skip_ws_(p, len, off + 1);
      continue;
    }
    if (c == (unsigned char)line_comment) {
      off = sample_lex_line_comment_(p, len, off + 1);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (off + 1 < len && p[off] == bopen[0] && p[off + 1] == bopen[1]) {
      off = sample_lex_block_comment_(p, len, off, bopen, bclose, nest);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"') {
      off = sample_lex_quoted_(p, len, off, '"');
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else {
      size_t next = step_fn(p, len, off, &role);
      off = next > off ? next : sample_lex_utf8_step_(p, len, off);
    }
    sample_lex_emit_(s, spans, &count, begin, off, role);
  }
  return count;
}

static inline TimuiBorlandResult sample_syntax_two_pass_(
    const TimuiBorlandTextSnapshot *snap, TimuiBorlandScratch *scratch,
    const TimuiBorlandDecoration **out_spans, size_t *out_count,
    char line_comment, const char *bopen, const char *bclose, bool nest,
    SampleLexStepFn step_fn) {
  size_t count;
  TimuiBorlandDecoration *spans = NULL;
  if (!snap || !scratch || !out_spans || !out_count || !step_fn)
    return TIMUI_BORLAND_INVALID_ARGUMENT;
  if (snap->length == 0 || !snap->bytes.ptr) {
    *out_spans = NULL;
    *out_count = 0;
    return TIMUI_BORLAND_OK;
  }
  count =
      sample_lex_pass_(snap, NULL, line_comment, bopen, bclose, nest, step_fn);
  if (count > 0) {
    spans = (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
        scratch, count * sizeof(*spans), sizeof(uint64_t));
    if (!spans)
      return TIMUI_BORLAND_LIMIT;
    (void)sample_lex_pass_(snap, spans, line_comment, bopen, bclose, nest,
                           step_fn);
  }
  *out_spans = spans;
  *out_count = count;
  return TIMUI_BORLAND_OK;
}

static size_t sample_scheme_lex_step_(const char *p, size_t len, size_t off,
                                      TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  if (c == '#' && off + 1 < len && strchr("tfTFbodxBODX", p[off + 1]) != NULL) {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_scan_ident_(p, len, off + 2, sample_scheme_is_ident_char_);
  }
  if ((c >= '0' && c <= '9') || ((c == '+' || c == '-') && off + 1 < len &&
                                 p[off + 1] >= '0' && p[off + 1] <= '9')) {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1, ".+-/iI");
  }
  if (c == '+' || c == '-' || sample_scheme_is_ident_start_((char)c) ||
      c >= 128) {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1, sample_scheme_is_ident_char_);
    if (SAMPLE_KW_MATCH_(p + off, end - off, sample_scheme_keywords_))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_scheme_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_two_pass_(snap, scratch, out_spans, out_count, ';', "#|",
                                 "|#", true, sample_scheme_lex_step_);
}

static size_t sample_scheme_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    size_t p = it.indent;
    /* Update #| ... |# comment depth */
    sample_scan_block_comment_(it.line, it.len, &comment_depth, "#|", "|#",
                               ";");
    if (comment_depth > 0 || p >= it.len || it.line[p] != '(')
      continue;

    size_t d = sample_skip_ws_(it.line, it.len, p + 1);

    /* (define-syntax name ...), (define-record-type name ...), (define name
     * ...) */
    static const SampleKwKind kSchemeDefs[] = {
        {"define-syntax", SAMPLE_SYM_MACRO},
        {"define-record-type", SAMPLE_SYM_STRUCT},
        {"define", SAMPLE_SYM_FUNCTION},
    };
    SampleSymbolKind skind = SAMPLE_SYM_FUNCTION;
    size_t pos = sample_match_kw_kind_(it.line, it.len, d, kSchemeDefs,
                                       SAMPLE_ARRAY_LEN_(kSchemeDefs), &skind);
    if (pos) {
      if (pos < it.len && it.line[pos] == '(' && skind != SAMPLE_SYM_MACRO)
        pos = sample_skip_ws_(it.line, it.len, pos + 1);
      if (pos < it.len && (sample_scheme_is_ident_start_(it.line[pos]) ||
                           (unsigned char)it.line[pos] >= 128u)) {
        size_t id_end = sample_scan_ident_utf8_(it.line, it.len, pos,
                                                sample_scheme_is_ident_char_);
        sample_symbol_push_at_(out, &count, cap, &it, pos, id_end - pos, p,
                               skind);
        continue;
      }
    }

    /* (library (name ...) ...) */
    size_t ld = sample_match_kw_ws_(it.line, it.len, d, "library");
    if (ld && ld < it.len && it.line[ld] == '(') {
      size_t id_start = ld, paren_depth = 1;
      ++ld;
      while (ld < it.len && paren_depth > 0) {
        if (it.line[ld] == '(')
          paren_depth++;
        else if (it.line[ld] == ')')
          paren_depth--;
        ++ld;
      }
      sample_symbol_push_at_(out, &count, cap, &it, id_start, ld - id_start, p,
                             SAMPLE_SYM_HEADER);
    }
  }
  return count;
}

static const SampleStdDoc sample_scheme_docs_[] = {
    {"car", "(car pair) — Return first element of pair"},
    {"cdr", "(cdr pair) — Return second element of pair"},
    {"cons", "(cons a d) — Construct new pair from a and d"},
    {"list", "(list obj ...) — Construct list of arguments"},
    {"map", "(map proc list1 list2 ...) — Apply proc element-wise"},
    {"for-each", "(for-each proc list1 list2 ...) — Apply proc for effect"},
    {"apply", "(apply proc arg ... rest) — Apply proc to argument list"},
    {"call/cc", "(call/cc proc) — Call with current continuation"},
    {"values", "(values obj ...) — Return multiple values"},
    {"display", "(display obj [port]) — Write human-readable representation"},
    {"newline", "(newline [port]) — Write newline to port"},
    {"format", "(format fmt obj ...) — Chez Scheme formatted string"}};

static const SampleLanguageProfile sample_language_scheme_ = {
    "Scheme",
    "scheme",
    "scheme-langserver",
    "SCHEME",
    "scheme",
    "SCHEMEFLAGS",
    NULL,
    .extensions = sample_scheme_extensions_,
    sample_scheme_aliases_,
    sample_scheme_is_ident_start_,
    sample_scheme_is_ident_char_,
    sample_syntax_scheme_,
    sample_scheme_outline_parse_,
    sample_scheme_docs_,
    SAMPLE_ARRAY_LEN_(sample_scheme_docs_),
    sample_scheme_keywords_,
    SAMPLE_ARRAY_LEN_(sample_scheme_keywords_),
    .irc_channel = "#scheme"};

/* =========================================================================
 * 4. PROLOG PROFILE
 * ========================================================================= */

static const char *const sample_prolog_extensions_[] = {".pl", ".pro", NULL};
static const char *const sample_prolog_aliases_[] = {
    BORLAND_SAMPLE_LANG_PROLOG_ALIASES, NULL};

static const char *const sample_prolog_keywords_[] = {
    "module", "use_module", "dynamic", "discontiguous", "multifile", "is",
    "mod",    "div",        "rem",     "true",          "fail",      "false",
    "halt",   "repeat",     "findall", "bagof",         "setof",     "maplist",
    "member", "append",     "length",  "write",         "writeln",   "format",
    "nl",     "consult",    "trace",   "spy",           "nospy"};

static size_t sample_prolog_lex_step_(const char *p, size_t len, size_t off,
                                      TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '\'');
  }
  if ((c == ':' || c == '?') && off + 1 < len && p[off + 1] == '-') {
    *role = TIMUI_BORLAND_SYNTAX_PREPROC;
    return off + 2;
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1, ".xXoObB_");
  }
  if (sample_intel_is_ident_start_((char)c) || c >= 128) {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1, sample_intel_is_ident_char_);
    if ((c >= 'A' && c <= 'Z') || c == '_')
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    else if (SAMPLE_KW_MATCH_(p + off, end - off, sample_prolog_keywords_))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_prolog_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_two_pass_(snap, scratch, out_spans, out_count, '%', "/*",
                                 "*/", false, sample_prolog_lex_step_);
}

static size_t sample_prolog_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    /* Update block comment state */
    sample_scan_block_comment_(it.line, it.len, &comment_depth, "/*", "*/",
                               "%");

    if (comment_depth > 0 || it.len == 0 || it.indent > 0 || it.line[0] == '%')
      continue;

    /* Check :- module(name, ...) */
    if (it.len >= 2 && it.line[0] == ':' && it.line[1] == '-') {
      size_t d = sample_skip_ws_(it.line, it.len, 2);
      if (d + 6 <= it.len && !memcmp(it.line + d, "module", 6) &&
          (d + 6 == it.len || it.line[d + 6] == ' ' || it.line[d + 6] == '\t' ||
           it.line[d + 6] == '(')) {
        d = sample_skip_ws_(it.line, it.len, d + 6);
        if (d < it.len && it.line[d] == '(') {
          d = sample_skip_ws_(it.line, it.len, d + 1);
          size_t id_start = d;
          if (d < it.len && it.line[d] == '\'') {
            id_start = ++d;
            while (d < it.len && it.line[d] != '\'')
              ++d;
          } else {
            d = sample_scan_ident_(it.line, it.len, d,
                                   sample_intel_is_ident_char_);
          }
          if (d > id_start)
            sample_symbol_push_at_(out, &count, cap, &it, id_start,
                                   d - id_start, 0, SAMPLE_SYM_HEADER);
        }
      }
      continue;
    }

    /* Top-level predicate clause at column 0 */
    if (it.line[0] >= 'a' && it.line[0] <= 'z') {
      size_t d =
          sample_scan_ident_(it.line, it.len, 0, sample_intel_is_ident_char_);
      size_t k = sample_skip_ws_(it.line, it.len, d);
      if (k < it.len &&
          (it.line[k] == '(' || it.line[k] == '.' ||
           (k + 1 < it.len && it.line[k] == ':' && it.line[k + 1] == '-'))) {
        static const char *const ignored[] = {"use_module", "dynamic", "module",
                                              "initialization"};
        if (!SAMPLE_KW_MATCH_(it.line, d, ignored) &&
            !sample_symbol_is_dup_(out, count, it.line, d))
          sample_symbol_push_at_(out, &count, cap, &it, 0, d, 0,
                                 SAMPLE_SYM_FUNCTION);
      }
    }
  }
  return count;
}

static const SampleStdDoc sample_prolog_docs_[] = {
    {"member", "member(?Elem, ?List) — True if Elem is a member of List"},
    {"append", "append(?List1, ?List2, ?List1AndList2) — Concatenate lists"},
    {"length", "length(?List, ?Int) — True if Int is the length of List"},
    {"reverse", "reverse(?List1, ?List2) — True if List2 is reverse of List1"},
    {"findall", "findall(+Template, :Goal, -Bag) — Collect all solutions"},
    {"bagof", "bagof(+Template, :Goal, -Bag) — Collect solutions by key"},
    {"setof", "setof(+Template, :Goal, -Set) — Sorted duplicate-free bagof"},
    {"maplist", "maplist(:Goal, ?List) — True if Goal succeeds on elements"},
    {"format", "format(+Format, :Arguments) — Formatted text output"},
    {"writeln", "writeln(+Term) — Write Term followed by newline"},
    {"consult", "consult(+File) — Load and compile Prolog source file"},
    {"trace", "trace/0 — Turn on the interactive Prolog debugger"}};

static const SampleLanguageProfile sample_language_prolog_ = {
    "Prolog",
    "prolog",
    "swipl",
    "SWIPL",
    "swipl",
    "SWIPLFLAGS",
    NULL,
    .extensions = sample_prolog_extensions_,
    sample_prolog_aliases_,
    sample_intel_is_ident_start_,
    sample_intel_is_ident_char_,
    sample_syntax_prolog_,
    sample_prolog_outline_parse_,
    sample_prolog_docs_,
    SAMPLE_ARRAY_LEN_(sample_prolog_docs_),
    sample_prolog_keywords_,
    SAMPLE_ARRAY_LEN_(sample_prolog_keywords_),
    .irc_channel = "#prolog"};

/* =========================================================================
 * 5. WORKBENCH PROFILES & LANGUAGE RESOLVER
 * ========================================================================= */

/* Default turbo_c language set; Haskell requires explicit --lang haskell. */
static const SampleLanguageProfile *const sample_turbo_c_languages_[] = {
    &sample_language_c11_, &sample_language_scheme_, &sample_language_prolog_};

static const SampleLanguageProfile *const sample_all_languages_[] = {
    &sample_language_c11_, &sample_language_haskell_, &sample_language_scheme_,
    &sample_language_prolog_};

static const SampleWorkbenchProfile sample_profile_turbo_c_ = {
    "turbo_c",
    "Turbo C",
    "About Turbo C",
    "Turbo C IDE",
    "new.c",
    sample_turbo_c_languages_,
    SAMPLE_ARRAY_LEN_(sample_turbo_c_languages_),
    &sample_language_c11_,
    true};

static const SampleWorkbenchProfile sample_profile_editor_ = {
    "borland_editor",
    "Borland Editor",
    "About Text Editor",
    "Text Editor",
    "untitled.txt",
    sample_all_languages_,
    SAMPLE_ARRAY_LEN_(sample_all_languages_),
    NULL,
    false};

static const SampleWorkbenchProfile sample_profile_haskell_ = {
    "turbo_haskell",
    "Turbo Haskell",
    "About Turbo Haskell",
    "Turbo Haskell IDE",
    "Main.hs",
    &sample_all_languages_[1],
    1u,
    &sample_language_haskell_,
    true};

static const SampleWorkbenchProfile sample_profile_scheme_ = {
    "turbo_scheme",
    "Turbo Scheme",
    "About Turbo Scheme",
    "Turbo Scheme IDE",
    "new.ss",
    &sample_all_languages_[2],
    1u,
    &sample_language_scheme_,
    true};

static const SampleWorkbenchProfile sample_profile_prolog_ = {
    "turbo_prolog",
    "Turbo Prolog",
    "About Turbo Prolog",
    "Turbo Prolog IDE",
    "new.pl",
    &sample_all_languages_[3],
    1u,
    &sample_language_prolog_,
    true};

static inline bool
sample_language_matches_path_(const SampleLanguageProfile *lang,
                              const char *path) {
  if (!lang || !lang->extensions || !path)
    return false;
  size_t plen = strlen(path);
  for (size_t i = 0; lang->extensions[i] != NULL; ++i) {
    size_t slen = strlen(lang->extensions[i]);
    if (plen >= slen && !memcmp(path + plen - slen, lang->extensions[i], slen))
      return true;
  }
  return false;
}

static inline const SampleLanguageProfile *
sample_language_by_name_(const char *name) {
  size_t i, a;
  if (!name || !name[0])
    return NULL;
  for (i = 0; i < SAMPLE_ARRAY_LEN_(sample_all_languages_); ++i) {
    const SampleLanguageProfile *lang = sample_all_languages_[i];
    if (!lang || !lang->aliases)
      continue;
    for (a = 0; lang->aliases[a]; ++a) {
      if (!strcmp(name, lang->aliases[a]))
        return lang;
    }
  }
  return NULL;
}

static const SampleWorkbenchProfile *const sample_tool_profiles_[] = {
    &sample_profile_turbo_c_, &sample_profile_haskell_, &sample_profile_scheme_,
    &sample_profile_prolog_};

static inline const SampleWorkbenchProfile *
sample_workbench_profile_for_lang_(const SampleWorkbenchProfile *base,
                                   const SampleLanguageProfile *lang) {
  size_t i;
  if (!base || !base->has_toolchain || !lang)
    return base;
  for (i = 0; i < SAMPLE_ARRAY_LEN_(sample_tool_profiles_); ++i) {
    if (sample_tool_profiles_[i]->default_language == lang)
      return sample_tool_profiles_[i];
  }
  return base;
}

static inline const SampleLanguageProfile *
sample_workbench_language_for_path_(const SampleWorkbenchProfile *profile,
                                    const SampleLanguageProfile *override_lang,
                                    const char *path) {
  if (override_lang)
    return override_lang;
  if (profile && path) {
    size_t i;
    for (i = 0; i < profile->language_count; ++i) {
      if (sample_language_matches_path_(profile->languages[i], path))
        return profile->languages[i];
    }
  }
  return profile ? profile->default_language : NULL;
}

/* Resolves compiler binary and flags for the language profile, or NULL. */
static inline const char *
sample_lang_compiler_(const SampleLanguageProfile *lang) {
  if (!lang)
    lang = &sample_language_c11_;
  if (lang->compiler_env) {
    const char *env_cc = getenv(lang->compiler_env);
    return (env_cc && env_cc[0]) ? env_cc : lang->compiler_bin;
  }
  return lang->compiler_bin ? lang->compiler_bin : "cc";
}

static inline const char *
sample_lang_irc_channel_(const SampleLanguageProfile *lang) {
  return (lang && lang->irc_channel) ? lang->irc_channel
                                     : sample_language_c11_.irc_channel;
}

static inline const char *
sample_lang_cflags_(const SampleLanguageProfile *lang) {
  return (lang && lang->cflags_env) ? getenv(lang->cflags_env) : NULL;
}

#undef SAMPLE_KW_MATCH_
#undef SAMPLE_ARRAY_LEN_

#endif /* TIMUI_BORLAND_SAMPLE_LANGUAGES_H */
