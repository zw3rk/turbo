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

/* ASCII case-insensitive keyword match for the CABOL-family lexers
 * (their keywords are case-insensitive in the committed cabol sources);
 * existing C/Haskell/Scheme/Prolog profiles keep exact-case matching. */
static inline bool sample_kw_imatch_(const char *s, size_t len,
                                     const char *const *kw, size_t count) {
  size_t i, j;
  if (!s || !len || !kw)
    return false;
  for (i = 0; i < count; ++i) {
    if (!kw[i] || strlen(kw[i]) != len)
      continue;
    for (j = 0; j < len; ++j) {
      char a = s[j], b = kw[i][j];
      if (a >= 'a' && a <= 'z')
        a = (char)(a - 'a' + 'A');
      if (b >= 'a' && b <= 'z')
        b = (char)(b - 'a' + 'A');
      if (a != b)
        break;
    }
    if (j == len)
      return true;
  }
  return false;
}

static inline bool sample_imatch_at_(const char *line, size_t len, size_t pos,
                                     const char *word) {
  size_t wl = strlen(word), j;
  if (pos + wl > len)
    return false;
  for (j = 0; j < wl; ++j) {
    char a = line[pos + j], b = word[j];
    if (a >= 'a' && a <= 'z')
      a = (char)(a - 'a' + 'A');
    if (b >= 'a' && b <= 'z')
      b = (char)(b - 'a' + 'A');
    if (a != b)
      return false;
  }
  return true;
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

static inline bool sample_line_next_(SampleLineIter *it,
                                     const SampleSymbol *out, size_t count,
                                     size_t cap) {
  if (!it || !it->snap || !it->snap->bytes.ptr || !out || count >= cap)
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

static inline bool
sample_symbol_push_ident_(SampleSymbol *out, size_t *count, size_t cap,
                          const SampleLineIter *it, size_t pos, size_t sig_off,
                          SampleSymbolKind kind, bool (*is_start)(char),
                          bool (*is_char)(char)) {
  if (!pos || pos >= it->len ||
      (!is_start(it->line[pos]) && (unsigned char)it->line[pos] < 128u))
    return false;
  size_t end = sample_scan_ident_utf8_(it->line, it->len, pos + 1u, is_char);
  sample_symbol_push_at_(out, count, cap, it, pos, end - pos, sig_off, kind);
  return true;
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

static inline bool sample_scan_block_comment_(const SampleLineIter *it,
                                              int *depth, const char *open2,
                                              const char *close2,
                                              const char *line_comment) {
  const char *line = it->line;
  size_t p = 0, len = it->len, lc_len = line_comment ? strlen(line_comment) : 0;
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
  return *depth > 0 || it->indent >= len ||
         (lc_len > 0 && it->indent + lc_len <= len &&
          !memcmp(line + it->indent, line_comment, lc_len));
}

#define SAMPLE_LANG_PROFILE_(name, lid, lsp, cenv, cbin, cf, dbg, ext, alias,  \
                             istart, ichar, tok, outl, docs, kw, irc, cverb,   \
                             cout, rverb, kverb, lenv, dapenv, dapbin)         \
  {(name),                                                                     \
   (lid),                                                                      \
   (lsp),                                                                      \
   (cenv),                                                                     \
   (cbin),                                                                     \
   (cf),                                                                       \
   (dbg),                                                                      \
   (ext),                                                                      \
   (alias),                                                                    \
   (istart),                                                                   \
   (ichar),                                                                    \
   (tok),                                                                      \
   (outl),                                                                     \
   (docs),                                                                     \
   SAMPLE_ARRAY_LEN_(docs),                                                    \
   (kw),                                                                       \
   SAMPLE_ARRAY_LEN_(kw),                                                      \
   (irc),                                                                      \
   (cverb),                                                                    \
   (cout),                                                                     \
   (rverb),                                                                    \
   (kverb),                                                                    \
   (lenv),                                                                     \
   (dapenv),                                                                   \
   (dapbin)}

/* =========================================================================
 * 1. C11 PROFILE
 * ========================================================================= */

static const char *const sample_c11_keywords_[] = {
    "include",  "define",   "ifdef",   "ifndef", "endif",  "pragma", "struct",
    "typedef",  "enum",     "union",   "static", "inline", "const",  "unsigned",
    "uint64_t", "uint32_t", "size_t",  "int",    "char",   "void",   "bool",
    "true",     "false",    "NULL",    "return", "sizeof", "switch", "case",
    "break",    "continue", "default", "while",  "for",    "if",     "else"};

/* Fast structural AST / symbol outline parser for C11 source buffers.
 * Populates up to `cap` symbols in `out` and returns the count. */
static size_t sample_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                    SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int brace_depth = 0;
  bool in_block_comment = false;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    /* Preprocessor directives at top level or indented */
    if (!in_block_comment && it.indent < it.len && it.line[it.indent] == '#') {
      size_t d = sample_skip_ws_(it.line, it.len, it.indent + 1);
      d = sample_match_kw_ws_(it.line, it.len, d, "define");
      (void)sample_symbol_push_ident_(
          out, &count, cap, &it, d, it.indent, SAMPLE_SYM_MACRO,
          sample_intel_is_ident_start_, sample_intel_is_ident_char_);
    }
    /* Top-level C declarations and function definitions (brace_depth == 0). */
    if (!in_block_comment && brace_depth == 0 && it.indent == 0 && it.len > 0 &&
        it.line[0] != '#') {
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
        (void)sample_symbol_push_ident_(out, &count, cap, &it, p, 0, tkind,
                                        sample_intel_is_ident_start_,
                                        sample_intel_is_ident_char_);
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
              !SAMPLE_KW_MATCH_(it.line + name_start, name_end - name_start,
                                sample_c11_keywords_)) {
            sample_symbol_push_at_(out, &count, cap, &it, name_start,
                                   name_end - name_start, 0,
                                   SAMPLE_SYM_FUNCTION);
          }
        }
      }
    }
    /* Update brace depth & comment state across the line */
    for (size_t i = 0; i < it.len; ++i) {
      char c = it.line[i], next = (i + 1 < it.len) ? it.line[i + 1] : '\0';
      if (in_block_comment) {
        if (c == '*' && next == '/') {
          in_block_comment = false;
          ++i;
        }
      } else if (c == '/' && next == '/') {
        break;
      } else if (c == '/' && next == '*') {
        in_block_comment = true;
        ++i;
      } else if (c == '"' || c == '\'') {
        i = sample_lex_quoted_(it.line, it.len, i, c) - 1u;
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

static const SampleLanguageProfile sample_language_c11_ = SAMPLE_LANG_PROFILE_(
    "C11", "c", "clangd", "CC", "cc", "CFLAGS", "lldb", sample_c11_extensions_,
    sample_c11_aliases_, sample_intel_is_ident_start_,
    sample_intel_is_ident_char_, timui_borland_syntax_c, sample_outline_parse_,
    sample_std_docs_, sample_c11_keywords_, "#c11", NULL, NULL, NULL, NULL,
    NULL, NULL, NULL);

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
  while (sample_line_next_(&it, out, count, cap)) {
    if (sample_scan_block_comment_(&it, &comment_depth, "{-", "-}", "--") ||
        it.indent > 0)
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
    if (sample_symbol_push_ident_(out, &count, cap, &it, td, 0, tkind,
                                  sample_intel_is_ident_start_,
                                  sample_haskell_is_ident_char_))
      continue;

    /* Check class */
    size_t cd = sample_match_kw_ws_(it.line, it.len, 0, "class");
    if (cd) {
      for (size_t k = cd; k + 2 <= it.len; ++k) {
        if (it.line[k] == '=' && it.line[k + 1] == '>') {
          cd = sample_skip_ws_(it.line, it.len, k + 2);
          break;
        }
      }
      if (sample_symbol_push_ident_(
              out, &count, cap, &it, cd, 0, SAMPLE_SYM_STRUCT,
              sample_intel_is_ident_start_, sample_haskell_is_ident_char_))
        continue;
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

static const SampleLanguageProfile sample_language_haskell_ =
    SAMPLE_LANG_PROFILE_(
        "Haskell", "haskell", "haskell-language-server-wrapper", "GHC", "ghc",
        "GHCFLAGS", NULL, sample_haskell_extensions_, sample_haskell_aliases_,
        sample_intel_is_ident_start_, sample_haskell_is_ident_char_,
        timui_borland_syntax_haskell, sample_haskell_outline_parse_,
        sample_haskell_docs_, sample_haskell_keywords_, "#haskell", NULL, NULL,
        NULL, NULL, NULL, NULL, NULL);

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
      while (++off < len && (p[off] == ' ' || p[off] == '\t' ||
                             p[off] == '\r' || p[off] == '\n')) {
      }
      continue;
    }
    if (c == (unsigned char)line_comment) {
      while (++off < len && p[off] != '\r' && p[off] != '\n') {
      }
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (off + 1 < len && p[off] == bopen[0] && p[off + 1] == bopen[1]) {
      size_t depth = 1;
      for (off += 2; off < len && depth > 0;) {
        if (nest && off + 1 < len && p[off] == bopen[0] &&
            p[off + 1] == bopen[1]) {
          ++depth;
          off += 2;
        } else if (off + 1 < len && p[off] == bclose[0] &&
                   p[off + 1] == bclose[1]) {
          --depth;
          off += 2;
        } else {
          ++off;
        }
      }
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"') {
      off = sample_lex_quoted_(p, len, off, '"');
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else {
      size_t next = step_fn(p, len, off, &role);
      if (next > off) {
        off = next;
      } else if (c >= 128u) {
        uint32_t cp = 0;
        int n = timui_utf8_decode(p + off, len - off, &cp);
        off += (n > 0 ? (size_t)n : 1u);
      } else {
        ++off;
      }
    }
    if (role != TIMUI_BORLAND_SYNTAX_PLAIN && begin < off) {
      if (spans) {
        spans[count] = (TimuiBorlandDecoration){s->document_id,
                                                s->generation,
                                                s->revision,
                                                begin,
                                                off,
                                                TIMUI_BORLAND_DECORATION_SYNTAX,
                                                role,
                                                0};
      }
      ++count;
    }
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
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent;
    if (sample_scan_block_comment_(&it, &comment_depth, "#|", "|#", ";") ||
        it.line[p] != '(')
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
      if (sample_symbol_push_ident_(out, &count, cap, &it, pos, p, skind,
                                    sample_scheme_is_ident_start_,
                                    sample_scheme_is_ident_char_))
        continue;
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

static const SampleLanguageProfile sample_language_scheme_ =
    SAMPLE_LANG_PROFILE_(
        "Scheme", "scheme", "scheme-langserver", "SCHEME", "scheme",
        "SCHEMEFLAGS", NULL, sample_scheme_extensions_, sample_scheme_aliases_,
        sample_scheme_is_ident_start_, sample_scheme_is_ident_char_,
        sample_syntax_scheme_, sample_scheme_outline_parse_,
        sample_scheme_docs_, sample_scheme_keywords_, "#scheme", NULL, NULL,
        NULL, NULL, NULL, NULL, NULL);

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
  while (sample_line_next_(&it, out, count, cap)) {
    if (sample_scan_block_comment_(&it, &comment_depth, "/*", "*/", "%") ||
        it.indent > 0)
      continue;

    /* Check :- module(name, ...) */
    if (it.len >= 2 && it.line[0] == ':' && it.line[1] == '-') {
      size_t d = sample_skip_ws_(it.line, it.len, 2);
      if (d + 6 <= it.len && !memcmp(it.line + d, "module", 6)) {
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

static const SampleLanguageProfile sample_language_prolog_ =
    SAMPLE_LANG_PROFILE_("Prolog", "prolog", "swipl", "SWIPL", "swipl",
                         "SWIPLFLAGS", NULL, sample_prolog_extensions_,
                         sample_prolog_aliases_, sample_intel_is_ident_start_,
                         sample_intel_is_ident_char_, sample_syntax_prolog_,
                         sample_prolog_outline_parse_, sample_prolog_docs_,
                         sample_prolog_keywords_, "#prolog", NULL, NULL, NULL,
                         NULL, NULL, NULL, NULL);

/* =========================================================================
 * 5. CABOL-FAMILY PROFILES (CABOL, PasCard, AdaBasic, CardaLog, Karda)
 * Keywords/structure verified against the committed lexer sources in the
 * cabol repository at HEAD (src/parser/lexer.mll, src/pascard/pascard_lex.ml,
 * src/adabasic/basic_lex.ml + syntax.ml, src/cardalog/cardalog_lex.ml +
 * cardalog_vocab.ml, src/karda/karda_lex.ml).
 * ========================================================================= */

/* Token-scan engine for the family lexers: whitespace is skipped between
 * tokens while tracking "first non-blank on its line" and "preceded by
 * whitespace/start", which CABOL (`*`/`/` line comments) and Karda
 * (spaced `/` comment vs attached `/` adverb) both need. A step returns
 * the next offset (> off) with an optional role, or off to leave one
 * plain character. `state` is a caller word reset by the wrapper. */
typedef size_t (*SampleLexStepExFn)(const char *p, size_t len, size_t off,
                                    bool first_nonblank, bool preceded_by_ws,
                                    void *state, TimuiBorlandSyntaxRole *role);

static size_t sample_lex_engine_(const TimuiBorlandTextSnapshot *s,
                                 TimuiBorlandDecoration *spans,
                                 SampleLexStepExFn step, void *state) {
  const char *p = s->bytes.ptr;
  size_t len = s->length, off = 0, count = 0;
  bool first_nonblank = true, preceded_by_ws = true;
  while (off < len) {
    unsigned char c = (unsigned char)p[off];
    size_t begin, next;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    if (c == '\n') {
      ++off;
      first_nonblank = true;
      preceded_by_ws = true;
      continue;
    }
    if (c == ' ' || c == '\t' || c == '\r') {
      ++off;
      preceded_by_ws = true;
      continue;
    }
    begin = off;
    next = step(p, len, off, first_nonblank, preceded_by_ws, state, &role);
    off = next > off ? next : off + 1u;
    first_nonblank = false;
    preceded_by_ws = false;
    if (role != TIMUI_BORLAND_SYNTAX_PLAIN && begin < off) {
      if (spans) {
        spans[count] = (TimuiBorlandDecoration){s->document_id,
                                                s->generation,
                                                s->revision,
                                                begin,
                                                off,
                                                TIMUI_BORLAND_DECORATION_SYNTAX,
                                                role,
                                                0};
      }
      ++count;
    }
  }
  return count;
}

static TimuiBorlandResult
sample_syntax_engine_(const TimuiBorlandTextSnapshot *snap,
                      TimuiBorlandScratch *scratch,
                      const TimuiBorlandDecoration **out_spans,
                      size_t *out_count, SampleLexStepExFn step) {
  size_t count;
  int state = 0;
  TimuiBorlandDecoration *spans = NULL;
  if (!snap || !scratch || !out_spans || !out_count || !step)
    return TIMUI_BORLAND_INVALID_ARGUMENT;
  if (snap->length == 0 || !snap->bytes.ptr) {
    *out_spans = NULL;
    *out_count = 0;
    return TIMUI_BORLAND_OK;
  }
  count = sample_lex_engine_(snap, NULL, step, &state);
  if (count > 0) {
    spans = (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
        scratch, count * sizeof(*spans), sizeof(uint64_t));
    if (!spans)
      return TIMUI_BORLAND_LIMIT;
    state = 0;
    (void)sample_lex_engine_(snap, spans, step, &state);
  }
  *out_spans = spans;
  *out_count = count;
  return TIMUI_BORLAND_OK;
}

static inline size_t sample_scan_eol_(const char *p, size_t len, size_t off) {
  while (off < len && p[off] != '\n' && p[off] != '\r')
    ++off;
  return off;
}

static inline size_t sample_scan_block2_(const char *p, size_t len, size_t off,
                                         const char *close2) {
  off += 2u;
  while (off < len) {
    if (p[off] == close2[0] && off + 1u < len && p[off + 1u] == close2[1])
      return off + 2u;
    ++off;
  }
  return off;
}

/* Quoted scan with doubled-quote escapes (PasCard '', AdaBasic "",
 * CardaLog ''/"") plus backslash escapes. */
static inline size_t sample_scan_quoted2_(const char *p, size_t len, size_t off,
                                          char quote) {
  ++off;
  while (off < len) {
    if (p[off] == '\\' && off + 1u < len) {
      off += 2u;
      continue;
    }
    if (p[off] == quote) {
      if (off + 1u < len && p[off + 1u] == quote) {
        off += 2u;
        continue;
      }
      return off + 1u;
    }
    ++off;
  }
  return off;
}

/* Quoted scan without backslash escapes (PasCard '...'/"..." lex_string and
 * AdaBasic "..." treat backslashes literally, so a trailing '\' never
 * escapes the closing quote). `doubled` enables the doubled-quote escape
 * (PasCard '' inside '...', AdaBasic "" inside "..."). */
static inline size_t sample_scan_quoted_nobs_(const char *p, size_t len,
                                              size_t off, char quote,
                                              bool doubled) {
  ++off;
  while (off < len) {
    if (p[off] == quote) {
      if (doubled && off + 1u < len && p[off + 1u] == quote) {
        off += 2u;
        continue;
      }
      return off + 1u;
    }
    ++off;
  }
  return off;
}

/* 5a. CABOL ------------------------------------------------------------ */
static const char *const sample_cabol_extensions_[] = {".cabol", NULL};
static const char *const sample_cabol_aliases_[] = {
    BORLAND_SAMPLE_LANG_CABOL_ALIASES, NULL};

static bool sample_cabol_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static bool sample_cabol_is_ident_char_(char c) {
  return sample_cabol_is_ident_start_(c) || (c >= '0' && c <= '9') ||
         c == '_' || c == '-';
}

/* COBOL-85 keyword set from the committed CABOL lexer (uppercase tokens,
 * matched case-insensitively); hyphenated identifiers per lexer.mll. */
static const char *const sample_cabol_keywords_[] = {"IDENTIFICATION",
                                                     "DIVISION",
                                                     "CONTRACT-ID",
                                                     "AUTHOR",
                                                     "VERSION",
                                                     "DATE-WRITTEN",
                                                     "CONTRACT-HASH",
                                                     "MINTING-POLICY-OF",
                                                     "SCRIPT-PURPOSE",
                                                     "SPENDING",
                                                     "MINTING",
                                                     "CERTIFYING",
                                                     "REWARDING",
                                                     "VOTING",
                                                     "PROPOSING",
                                                     "ENVIRONMENT",
                                                     "CONFIGURATION",
                                                     "SECTION",
                                                     "COMPILER-TARGET",
                                                     "SPECIAL-NAMES",
                                                     "DECIMAL-POINT",
                                                     "IS",
                                                     "COMMA",
                                                     "ON-CHAIN-IO",
                                                     "REFERENCE-SCRIPT-CONTROL",
                                                     "REFERENCE-INPUT-CONTROL",
                                                     "SELECT",
                                                     "ASSIGN",
                                                     "TO",
                                                     "SCRIPT-HASH",
                                                     "KEY-HASH",
                                                     "UTXO-REFERENCE",
                                                     "REFERENCE-INPUT",
                                                     "TX-INPUT",
                                                     "DATA",
                                                     "DATA-FIELD",
                                                     "WORKING-STORAGE",
                                                     "LEDGER-STORAGE",
                                                     "WITNESS-STORAGE",
                                                     "LINKAGE",
                                                     "PICTURE",
                                                     "PIC",
                                                     "USAGE",
                                                     "DISPLAY",
                                                     "COMP-5",
                                                     "BINARY",
                                                     "OCTET-VECTOR",
                                                     "COMPUTATIONAL-X",
                                                     "ZK-FIELD-ELEMENT",
                                                     "STAKE-CREDENTIAL",
                                                     "REWARD-ADDRESS",
                                                     "OCCURS",
                                                     "TIMES",
                                                     "INDEXED",
                                                     "BY",
                                                     "VALUE",
                                                     "ZERO",
                                                     "ZEROS",
                                                     "ZEROES",
                                                     "SPACE",
                                                     "SPACES",
                                                     "LOW-VALUE",
                                                     "LOW-VALUES",
                                                     "REDEFINES",
                                                     "FIELD-INDEX",
                                                     "VERIFICATION",
                                                     "BLASTER",
                                                     "THEOREM",
                                                     "END-THEOREM",
                                                     "ASSUME",
                                                     "PARAMETER",
                                                     "SCRIPT",
                                                     "ACCEPTS",
                                                     "THEN",
                                                     "TRANSACTION",
                                                     "PROCEDURE",
                                                     "ENTRY-POINT",
                                                     "IF",
                                                     "ELSE",
                                                     "ELSIF",
                                                     "END-IF",
                                                     "EVALUATE",
                                                     "WHEN",
                                                     "OTHER",
                                                     "END-EVALUATE",
                                                     "PERFORM",
                                                     "VARYING",
                                                     "FROM",
                                                     "UNTIL",
                                                     "END-PERFORM",
                                                     "MAP-OF",
                                                     "BYTESTRING",
                                                     "INTEGER",
                                                     "MATCHING",
                                                     "CONSTR",
                                                     "CONSTR-TAG",
                                                     "EACH",
                                                     "END-FOR",
                                                     "EXIT",
                                                     "EXIT-CIRCUIT",
                                                     "CONTINUE",
                                                     "CYCLE",
                                                     "TEST",
                                                     "MOVE",
                                                     "CORRESPONDING",
                                                     "CORR",
                                                     "ADD",
                                                     "SUBTRACT",
                                                     "STRING",
                                                     "UNSTRING",
                                                     "DELIMITED",
                                                     "INTO",
                                                     "END-STRING",
                                                     "END-UNSTRING",
                                                     "SIZE",
                                                     "POINTER",
                                                     "SET",
                                                     "COMPUTE",
                                                     "INSPECT",
                                                     "TALLYING",
                                                     "LENGTH",
                                                     "LENGTH-OF",
                                                     "REPLACING",
                                                     "LEADING",
                                                     "FIRST",
                                                     "FOR",
                                                     "ANY",
                                                     "ASSET",
                                                     "OF",
                                                     "VALIDATE",
                                                     "SIGNATURE",
                                                     "SIGNATURES",
                                                     "TIME-RANGE",
                                                     "AFTER",
                                                     "BEFORE",
                                                     "ASSERT",
                                                     "CONTINUING",
                                                     "OUTPUT",
                                                     "COUNT",
                                                     "HAS-VALUE",
                                                     "HAS-DATUM",
                                                     "WITH",
                                                     "MATCHES",
                                                     "MINTED-VALUE",
                                                     "REJECT",
                                                     "REJECT-TRANSACTION",
                                                     "CODE",
                                                     "GOBACK",
                                                     "GO-BACK",
                                                     "ACCEPT",
                                                     "CALL",
                                                     "USING",
                                                     "RETURNING",
                                                     "BECAUSE",
                                                     "END",
                                                     "CONTRACT",
                                                     "NOT",
                                                     "CONTAINS",
                                                     "CONTAINING",
                                                     "EQUAL",
                                                     "LESS",
                                                     "GREATER",
                                                     "THAN",
                                                     "IN",
                                                     "AND",
                                                     "OR",
                                                     "TRUE",
                                                     "FALSE",
                                                     "FUNCTION",
                                                     "ALL",
                                                     "DISCLOSE",
                                                     "DISCLOSURE",
                                                     "THRU",
                                                     "THROUGH",
                                                     "WHERE",
                                                     "ON",
                                                     "ERROR",
                                                     "END-ADD",
                                                     "END-SUBTRACT",
                                                     "END-COMPUTE",
                                                     "MOD",
                                                     "SEARCH",
                                                     "END-SEARCH",
                                                     "AT",
                                                     "DATUM-FIELD",
                                                     "LEAST",
                                                     "TOTAL-QUANTITY",
                                                     "ASSET-COUNT",
                                                     "FILLER",
                                                     "STOP",
                                                     "RUN"};

static bool sample_cabol_is_pic_char_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '(' || c == ')' || c == '+' ||
         c == '-' || c == ',' || c == '$' || c == '*';
}

static size_t sample_cabol_lex_step_(const char *p, size_t len, size_t off,
                                     bool first_nonblank, bool preceded_by_ws,
                                     void *state,
                                     TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  int *pic_pending = (int *)state;
  (void)preceded_by_ws;
  if (pic_pending && *pic_pending) {
    *pic_pending = 0;
    if (sample_cabol_is_pic_char_((char)c)) {
      size_t end = off;
      while (end < len) {
        if (sample_cabol_is_pic_char_(p[end])) {
          ++end;
          continue;
        }
        if (p[end] == '.' && end + 1u < len &&
            sample_cabol_is_pic_char_(p[end + 1u])) {
          ++end;
          continue;
        }
        break;
      }
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
      return end;
    }
  }
  if (c == '*' && off + 1u < len && p[off + 1u] == '>') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  /* lexer.mll: '/' is always DIVIDE, never a comment; only '*>' (anywhere)
   * and '*' as first non-blank on a line start comments. */
  if (first_nonblank && c == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if ((c == 'x' || c == 'X') && off + 1u < len &&
      (p[off + 1u] == '"' || p[off + 1u] == '\'')) {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off + 1u, p[off + 1u]);
  }
  if (c == '"' || c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, (char)c);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off, "._");
  }
  if (sample_cabol_is_ident_start_((char)c)) {
    size_t end =
        sample_scan_ident_(p, len, off + 1u, sample_cabol_is_ident_char_);
    if (sample_kw_imatch_(p + off, end - off, sample_cabol_keywords_,
                          SAMPLE_ARRAY_LEN_(sample_cabol_keywords_))) {
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
      if (pic_pending && (sample_imatch_at_(p + off, end - off, 0, "PIC") ||
                          sample_imatch_at_(p + off, end - off, 0, "PICTURE")))
        *pic_pending = 1;
    }
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_cabol_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_cabol_lex_step_);
}

static size_t sample_cabol_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                          SampleSymbol *out, size_t cap) {
  size_t count = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent, end;
    if (p >= it.len)
      continue;
    if (it.line[p] == '*')
      continue;
    if (!sample_cabol_is_ident_start_(it.line[p]))
      continue;
    end = sample_scan_ident_(it.line, it.len, p + 1u,
                             sample_cabol_is_ident_char_);
    /* <NAME> DIVISION */
    {
      size_t q = sample_skip_ws_(it.line, it.len, end);
      if (sample_imatch_at_(it.line, it.len, q, "DIVISION") &&
          (q + 8u >= it.len || it.line[q + 8u] == ' ' ||
           it.line[q + 8u] == '\t' || it.line[q + 8u] == '.')) {
        sample_symbol_push_at_(out, &count, cap, &it, p, q + 8u - p, p,
                               SAMPLE_SYM_HEADER);
        continue;
      }
      /* <NAME> SECTION */
      if (sample_imatch_at_(it.line, it.len, q, "SECTION") &&
          (q + 7u >= it.len || it.line[q + 7u] == ' ' ||
           it.line[q + 7u] == '\t' || it.line[q + 7u] == '.')) {
        sample_symbol_push_at_(out, &count, cap, &it, p, end - p, p,
                               SAMPLE_SYM_STRUCT);
        continue;
      }
    }
    /* Paragraph: NAME. alone on its line (optionally *> comment). */
    if (end < it.len && it.line[end] == '.') {
      size_t q = sample_skip_ws_(it.line, it.len, end + 1u);
      if (q >= it.len ||
          (it.line[q] == '*' && q + 1u < it.len && it.line[q + 1u] == '>') ||
          it.line[q] == '*') {
        if (!sample_symbol_is_dup_(out, count, it.line + p, end - p))
          sample_symbol_push_at_(out, &count, cap, &it, p, end - p, p,
                                 SAMPLE_SYM_FUNCTION);
      }
    }
  }
  return count;
}

static const SampleStdDoc sample_cabol_docs_[] = {
    {"MOVE", "MOVE source TO target — Assign a value"},
    {"COMPUTE", "COMPUTE target = expression — Arithmetic assignment"},
    {"PERFORM", "PERFORM paragraph [THRU end-paragraph] — Invoke paragraphs"},
    {"IF", "IF condition THEN ... END-IF — Conditional statement"},
    {"EVALUATE", "EVALUATE subject WHEN ... END-EVALUATE — Case statement"},
    {"CALL", "CALL \"name\" USING ... RETURNING ... — Invoke a subroutine"},
    {"ACCEPT", "ACCEPT identifier — Read caller input"},
    {"CONTRACT-ID", "CONTRACT-ID name — Contract identity header"}};

/* Generic "<KEYWORD> <name>" outline for PasCard/AdaBasic headers. */
static size_t sample_kw_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                       SampleSymbol *out, size_t cap,
                                       const SampleKwKind *table,
                                       size_t table_len, bool (*is_start)(char),
                                       bool (*is_char)(char)) {
  size_t count = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent, k;
    if (p >= it.len)
      continue;
    for (k = 0; k < table_len; ++k) {
      size_t kl = strlen(table[k].kw), q;
      if (!sample_imatch_at_(it.line, it.len, p, table[k].kw))
        continue;
      q = p + kl;
      if (q < it.len && it.line[q] != ' ' && it.line[q] != '\t' &&
          it.line[q] != '(')
        continue;
      q = sample_skip_ws_(it.line, it.len, q);
      sample_symbol_push_ident_(out, &count, cap, &it, q, p, table[k].kind,
                                is_start, is_char);
      break;
    }
  }
  return count;
}

/* 5b. PasCard ---------------------------------------------------------- */
static const char *const sample_pascard_extensions_[] = {".pascard", NULL};
static const char *const sample_pascard_aliases_[] = {
    BORLAND_SAMPLE_LANG_PASCARD_ALIASES, NULL};

/* Wirthian Pascal keywords from the committed PasCard lexer. */
static const char *const sample_pascard_keywords_[] = {
    "program", "uses",      "plutus",
    "params",  "var",       "begin",
    "end",     "require",   "accept",
    "reject",  "as",        "type",
    "record",  "array",     "of",
    "const",   "if",        "then",
    "else",    "and",       "or",
    "not",     "function",  "procedure",
    "unit",    "interface", "implementation",
    "purpose", "with",      "do",
    "variant", "case",      "constr",
    "list",    "primitive"};

static size_t sample_pascard_lex_step_(const char *p, size_t len, size_t off,
                                       bool first_nonblank, bool preceded_by_ws,
                                       void *state,
                                       TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '/' && off + 1u < len && p[off + 1u] == '/') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '#') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '{' && off + 1u < len && p[off + 1u] == '$') {
    size_t end = off + 2u;
    while (end < len && p[end] != '}')
      ++end;
    if (end < len)
      ++end;
    *role = TIMUI_BORLAND_SYNTAX_PREPROC;
    return end;
  }
  if (c == '{') {
    size_t end = off + 1u;
    while (end < len && p[end] != '}')
      ++end;
    if (end < len)
      ++end;
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return end;
  }
  if (c == '(' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*)");
  }
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '\'', true);
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '"', false);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_imatch_(p + off, end - off, sample_pascard_keywords_,
                          SAMPLE_ARRAY_LEN_(sample_pascard_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_pascard_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_pascard_lex_step_);
}

/* PasCard comment state carried across outline lines: 0 = code,
 * 1 = inside {...}, 2 = inside (*...*). `//` and `#` end the line. */
static bool sample_pascard_comment_scan_(const SampleLineIter *it, int *state) {
  bool indent_commented = false;
  size_t i = 0;
  while (i < it->len) {
    char c = it->line[i];
    if (i == it->indent)
      indent_commented = *state != 0;
    if (*state == 1) {
      if (c == '}')
        *state = 0;
      ++i;
      continue;
    }
    if (*state == 2) {
      if (c == '*' && i + 1u < it->len && it->line[i + 1u] == ')') {
        *state = 0;
        i += 2u;
        continue;
      }
      ++i;
      continue;
    }
    if ((c == '/' && i + 1u < it->len && it->line[i + 1u] == '/') || c == '#')
      break;
    if (c == '{') {
      *state = 1;
      ++i;
      continue;
    }
    if (c == '(' && i + 1u < it->len && it->line[i + 1u] == '*') {
      *state = 2;
      i += 2u;
      continue;
    }
    if (c == '\'') {
      i = sample_scan_quoted_nobs_(it->line, it->len, i, '\'', true);
      continue;
    }
    if (c == '"') {
      i = sample_scan_quoted_nobs_(it->line, it->len, i, '"', false);
      continue;
    }
    ++i;
  }
  return indent_commented;
}

static size_t
sample_pascard_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                              SampleSymbol *out, size_t cap) {
  static const SampleKwKind kPasCardDefs[] = {
      {"program", SAMPLE_SYM_HEADER},
      {"unit", SAMPLE_SYM_HEADER},
      {"function", SAMPLE_SYM_FUNCTION},
      {"procedure", SAMPLE_SYM_FUNCTION}};
  size_t count = 0;
  int comment_state = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent, k;
    bool commented = sample_pascard_comment_scan_(&it, &comment_state);
    if (commented || p >= it.len)
      continue;
    for (k = 0; k < SAMPLE_ARRAY_LEN_(kPasCardDefs); ++k) {
      size_t kl = strlen(kPasCardDefs[k].kw), q;
      if (!sample_imatch_at_(it.line, it.len, p, kPasCardDefs[k].kw))
        continue;
      q = p + kl;
      if (q < it.len && it.line[q] != ' ' && it.line[q] != '\t' &&
          it.line[q] != '(')
        continue;
      q = sample_skip_ws_(it.line, it.len, q);
      sample_symbol_push_ident_(
          out, &count, cap, &it, q, p, kPasCardDefs[k].kind,
          sample_intel_is_ident_start_, sample_intel_is_ident_char_);
      break;
    }
  }
  return count;
}

static const SampleStdDoc sample_pascard_docs_[] = {
    {"require", "require condition — Assert a precondition"},
    {"accept", "accept — Accept the transaction"},
    {"reject", "reject — Reject the transaction"},
    {"plutus", "plutus — Plutus builtin namespace"},
    {"constr", "constr(tag, fields) — Construct Plutus data"}};

/* 5c. AdaBasic --------------------------------------------------------- */
static const char *const sample_adabasic_extensions_[] = {".abas", NULL};
static const char *const sample_adabasic_aliases_[] = {
    BORLAND_SAMPLE_LANG_ADABASIC_ALIASES, NULL};

/* Structured QuickBASIC/Classic VB reserved words from the committed
 * AdaBasic syntax tables. SQL/LINQ words (FROM/WHERE/JOIN/GROUP/ORDER/
 * HAVING) and GOTO/GOSUB are deliberately absent: the AdaBasic lexer
 * refuses them, and SELECT is present only as SELECT CASE. */
static const char *const sample_adabasic_keywords_[] = {
    "program",     "contract", "target", "validator", "parameter", "dim",
    "let",         "const",    "if",     "then",      "else",      "elseif",
    "end",         "select",   "case",   "for",       "each",      "in",
    "transaction", "outputs",  "up",     "sum",       "into",      "next",
    "function",    "sub",      "return", "require",   "accept",    "reject",
    "as",          "to",       "step",   "purpose",   "type",      "is",
    "enum",        "record",   "constr", "list",      "of",        "max",
    "context",     "with",     "match",  "when",      "true",      "false",
    "and",         "or",       "not",    "option",    "call",      "mod"};

static size_t sample_adabasic_lex_step_(const char *p, size_t len, size_t off,
                                        bool first_nonblank,
                                        bool preceded_by_ws, void *state,
                                        TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)preceded_by_ws;
  (void)state;
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (first_nonblank && sample_imatch_at_(p, len, off, "REM") &&
      (off + 3u >= len || p[off + 3u] == ' ' || p[off + 3u] == '\t' ||
       p[off + 3u] == '\n' || p[off + 3u] == '\r')) {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '"', true);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_imatch_(p + off, end - off, sample_adabasic_keywords_,
                          SAMPLE_ARRAY_LEN_(sample_adabasic_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_adabasic_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_adabasic_lex_step_);
}

static size_t
sample_adabasic_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                               SampleSymbol *out, size_t cap) {
  static const SampleKwKind kAdaBasicDefs[] = {
      {"contract", SAMPLE_SYM_HEADER},   {"validator", SAMPLE_SYM_HEADER},
      {"function", SAMPLE_SYM_FUNCTION}, {"sub", SAMPLE_SYM_FUNCTION},
      {"type", SAMPLE_SYM_STRUCT},       {"enum", SAMPLE_SYM_ENUM}};
  return sample_kw_outline_parse_(
      snap, out, cap, kAdaBasicDefs, SAMPLE_ARRAY_LEN_(kAdaBasicDefs),
      sample_intel_is_ident_start_, sample_intel_is_ident_char_);
}

static const SampleStdDoc sample_adabasic_docs_[] = {
    {"require", "REQUIRE condition — Reject when condition is false"},
    {"accept", "ACCEPT — Accept the transaction"},
    {"reject", "REJECT \"why\" — Reject with a reason"},
    {"dim", "DIM x AS T = value — Declare a typed local"},
    {"select", "SELECT CASE x ... END SELECT — Structured case"},
    {"contract", "CONTRACT Name TARGET plutus-v3 — Contract header"}};

/* 5d. CardaLog --------------------------------------------------------- */
static const char *const sample_cardalog_extensions_[] = {".clog", NULL};
static const char *const sample_cardalog_aliases_[] = {
    BORLAND_SAMPLE_LANG_CARDALOG_ALIASES, NULL};

/* Edinburgh/ISO Prolog atoms; CardaLog adds its ledger vocabulary as
 * builtin docs below (cardalog_vocab.ml), not as reserved words. */
static const char *const sample_cardalog_keywords_[] = {
    "module", "use_module", "dynamic", "discontiguous", "multifile", "is",
    "mod",    "div",        "rem",     "true",          "fail",      "false",
    "halt",   "repeat",     "findall", "bagof",         "setof",     "maplist",
    "member", "append",     "length",  "write",         "writeln",   "format",
    "nl",     "consult",    "trace",   "spy",           "nospy",     "just",
    "nothing"};

static size_t sample_cardalog_lex_step_(const char *p, size_t len, size_t off,
                                        bool first_nonblank,
                                        bool preceded_by_ws, void *state,
                                        TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '%') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '/' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*/");
  }
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted2_(p, len, off, '\'');
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted2_(p, len, off, '"');
  }
  if ((c == ':' || c == '?') && off + 1u < len && p[off + 1u] == '-') {
    *role = TIMUI_BORLAND_SYNTAX_PREPROC;
    return off + 2u;
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    if (c == '0' && off + 1u < len &&
        (p[off + 1u] == 'x' || p[off + 1u] == 'X'))
      return sample_lex_number_(p, len, off + 2u, "abcdefABCDEF");
    return sample_lex_number_(p, len, off + 1u, "_");
  }
  if ((c >= 'A' && c <= 'Z') || c == '_') {
    *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return sample_scan_ident_utf8_(p, len, off + 1u,
                                   sample_intel_is_ident_char_);
  }
  if (c >= 'a' && c <= 'z') {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off, end - off, sample_cardalog_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_cardalog_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_cardalog_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_cardalog_lex_step_);
}

/* Builtin signatures from cardalog_vocab.ml:- use_module(cardano_plutus_v3). */
static const SampleStdDoc sample_cardalog_docs_[] = {
    {"tx_signed_by", "tx_signed_by(+Tx, +Input) — Tx is signed by input pkh"},
    {"tx_validity", "tx_validity(+Tx, ?Range) — Raw validity interval"},
    {"tx_input", "tx_input(+Tx, ?Idx, ?TxId, ?Index) — Enumerate inputs"},
    {"tx_output", "tx_output(+Tx, ?Idx, ?Output) — Enumerate outputs"},
    {"tx_fee", "tx_fee(+Tx, ?Fee) — Transaction fee"},
    {"tx_mint", "tx_mint(+Tx, ?Idx, ?Policy, ?Name, ?Qty) — Mint entries"},
    {"out_lovelace", "out_lovelace(+Output, ?Lovelace) — Output lovelace"},
    {"out_asset", "out_asset(+Output, +Policy, +Name, ?Qty) — Asset quantity"},
    {"out_pkh", "out_pkh(+Output, ?Pkh) — Payment key hash of output"},
    {"out_script_hash", "out_script_hash(+Output, ?Hash) — Script hash"},
    {"own_script_hash", "own_script_hash(+Tx, +Ctx, ?Hash) — Own script hash"},
    {"decode_data", "decode_data(+Raw, ?Pattern) — Decode typed pattern"},
    {"sha2_256", "sha2_256(+Input, -Digest) — SHA-2-256 digest"},
    {"blake2b_256", "blake2b_256(+Input, -Digest) — BLAKE2b-256 digest"},
    {"verify_ed25519", "verify_ed25519(+Key, +Msg, +Sig) — Ed25519 check"},
    {"append_bytes", "append_bytes(+A, +B, -Out) — Concatenate bytes"},
    {"slice_bytes", "slice_bytes(+In, +Start, +Len, -Out) — Byte slice"},
    {"byte_length", "byte_length(+In, -Len) — Byte string length"},
    {"member", "member(?Elem, ?List) — True if Elem is a member of List"},
    {"append", "append(?L1, ?L2, ?L1AndL2) — Concatenate lists"}};

/* 5e. Karda ------------------------------------------------------------ */
static const char *const sample_karda_extensions_[] = {".karda", NULL};
static const char *const sample_karda_aliases_[] = {
    BORLAND_SAMPLE_LANG_KARDA_ALIASES, NULL};

/* Karda has NO keywords: verbs/adverbs highlight as KEYWORD, names stay
 * PLAIN. The hard-banned SQL/q words (select/from/where/by/group/order/
 * join/table/row/schema/in) are names here and must never highlight. */
static const char *const sample_karda_keywords_[1] = {NULL};

static bool sample_karda_is_verb_char_(char c) {
  return c != '\0' && strchr("+-*%&|<>=~!@.?#_,^$", c) != NULL;
}

static size_t sample_karda_lex_step_(const char *p, size_t len, size_t off,
                                     bool first_nonblank, bool preceded_by_ws,
                                     void *state,
                                     TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)first_nonblank;
  (void)state;
  if (c == '/' && preceded_by_ws) {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c == '`') {
    size_t end = off;
    while (end < len && p[end] == '`') {
      ++end;
      while (end < len && sample_intel_is_ident_char_(p[end]))
        ++end;
    }
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return end;
  }
  if (c == '-' && off + 1u < len && p[off + 1u] >= '0' && p[off + 1u] <= '9' &&
      (off == 0 ||
       strchr(" \t\r\n([{:;,+-*%&|<>=~!@.?#_,^$", p[off - 1u]) != NULL)) {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 2u, "");
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    if (c == '0' && off + 1u < len &&
        (p[off + 1u] == 'x' || p[off + 1u] == 'X'))
      return sample_lex_number_(p, len, off + 2u, "abcdefABCDEF");
    if ((c == '0' || c == '1') && off + 1u < len && p[off + 1u] == 'b' &&
        (off + 2u >= len || !sample_intel_is_ident_char_(p[off + 2u])))
      return off + 2u;
    return sample_lex_number_(p, len, off + 1u, "");
  }
  if (sample_intel_is_ident_start_((char)c) &&
      !(c == '_' &&
        (off + 1u >= len || !sample_intel_is_ident_char_(p[off + 1u])))) {
    size_t end = off;
    for (;;) {
      end = sample_scan_ident_(p, len, end, sample_intel_is_ident_char_);
      if (end + 1u < len && p[end] == '.' &&
          sample_intel_is_ident_start_(p[end + 1u])) {
        ++end;
        continue;
      }
      break;
    }
    return end; /* PLAIN: names, including banned SQL/q words. */
  }
  if (c == '/' || c == '\\' || c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return off + 1u;
  }
  if (off + 1u < len && ((p[off] == '<' && p[off + 1u] == '=') ||
                         (p[off] == '>' && p[off + 1u] == '=') ||
                         (p[off] == '<' && p[off + 1u] == '>'))) {
    *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return off + 2u;
  }
  if (sample_karda_is_verb_char_((char)c)) {
    *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return off + 1u;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_karda_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_karda_lex_step_);
}

static size_t sample_karda_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                          SampleSymbol *out, size_t cap) {
  size_t count = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t end, q;
    if (it.indent > 0 || it.len == 0 ||
        !sample_intel_is_ident_start_(it.line[0]))
      continue;
    end = sample_scan_ident_(it.line, it.len, 0, sample_intel_is_ident_char_);
    q = sample_skip_ws_(it.line, it.len, end);
    if (q < it.len && it.line[q] == ':' &&
        !(q + 1u < it.len && it.line[q + 1u] == '=')) {
      if (!sample_symbol_is_dup_(out, count, it.line, end))
        sample_symbol_push_at_(out, &count, cap, &it, 0, end, 0,
                               SAMPLE_SYM_FUNCTION);
    }
  }
  return count;
}

static const SampleStdDoc sample_karda_docs_[] = {
    {"+", "x+y / +xs — Add / sum-reduce"},
    {"#", "#xs — Count"},
    {"?", "xs ? x — Find index (membership via `#`)"},
    {"@", "xs @ i — At / index"},
    {"%", "%[n] — Take n (dyadic)"}};

/* 5e1. TurboUplC (.upc, uplcc) ----------------------------------------- */
/* ISO C99/C11 smart-contract dialect (spec v2.3 section 1): C keywords are
 * case-sensitive; Plutus types and plutus_* helpers are TYPE/docs. */
static const char *const sample_upc_extensions_[] = {".upc", NULL};
static const char *const sample_upc_aliases_[] = {
    BORLAND_SAMPLE_LANG_UPLC_ALIASES, NULL};
static const char *const sample_upc_keywords_[] = {
    "auto",     "break",    "case",     "char",    "const",   "continue",
    "default",  "do",       "double",   "else",    "enum",    "extern",
    "float",    "for",      "goto",     "if",      "inline",  "int",
    "long",     "register", "restrict", "return",  "short",   "signed",
    "sizeof",   "static",   "struct",   "switch",  "typedef", "union",
    "unsigned", "void",     "volatile", "while",   "_Bool",   "_Atomic",
    "bool",     "true",     "false",    "include", "define",  "ifdef",
    "ifndef",   "endif",    "pragma",   "elif",    "error",   "undef",
    "line"};
static const char *const sample_upc_types_[] = {
    "plutus_int_t",  "int64_t",   "int32_t",   "uint32_t",
    "uint64_t",      "uint8_t",   "int8_t",    "size_t",
    "bytes_t",       "bytes28_t", "bytes32_t", "pkh_t",
    "policy_id_t",   "tx_id_t",   "str_t",     "cstr_t",
    "data_t",        "list_t",    "map_t",     "datum_t",
    "redeemer_t",    "tx_info_t", "value_t",   "script_context_t",
    "ScriptContext", "TxInfo",    "bool"};
static const SampleStdDoc sample_upc_docs_[] = {
    {"plutus_starts_at_or_after",
     "plutus_starts_at_or_after(ctx, ts) — Safe validity lower fence"},
    {"plutus_ends_before",
     "plutus_ends_before(ctx, ts) — Safe validity upper fence"},
    {"plutus_signed_by", "plutus_signed_by(ctx, pkh) — Beneficiary signed"},
    {"plutus_pays_pkh", "plutus_pays_pkh(ctx, pkh, amt) — Output pays pkh"},
    {"plutus_pays_script",
     "plutus_pays_script(ctx, hash, amt) — Output pays script"},
    {"plutus_has_datum_hash",
     "plutus_has_datum_hash(ctx, hash) — Output datum hash"},
    {"plutus_mints", "plutus_mints(ctx, policy, name, qty) — Mint quantity"},
    {"blake2b_256", "blake2b_256(bytes) — BLAKE2b-256 digest"},
    {"sha2_256", "sha2_256(bytes) — SHA-2-256 digest"},
    {"ffiAlloc", "ffiAlloc(n) — uplcrane-v1 heap allocation"},
    {"ffiLoad32", "ffiLoad32(ptr, idx) — uplcrane-v1 inline i32 load"},
    {"ffiStore32", "ffiStore32(ptr, idx, v) — uplcrane-v1 inline i32 store"},
    {"ffiLoadI8", "ffiLoadI8(ptr, idx) — uplcrane-v1 inline i8 load"}};
static size_t sample_upc_lex_step_(const char *p, size_t len, size_t off,
                                   bool first_nonblank, bool preceded_by_ws,
                                   void *state, TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)preceded_by_ws;
  (void)state;
  if (c == '/' && off + 1u < len && p[off + 1u] == '/') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '/' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*/");
  }
  if (first_nonblank && c == '#') {
    *role = TIMUI_BORLAND_SYNTAX_PREPROC;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '[' && off + 1u < len && p[off + 1u] == '[') {
    size_t end = off + 2u;
    while (end + 1u < len && !(p[end] == ']' && p[end + 1u] == ']'))
      ++end;
    end = end + 1u < len ? end + 2u : len;
    *role = TIMUI_BORLAND_SYNTAX_PREPROC;
    return end;
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '\'');
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    if (c == '0' && off + 1u < len &&
        (p[off + 1u] == 'x' || p[off + 1u] == 'X'))
      return sample_lex_number_(p, len, off + 2u, "abcdefABCDEFuUlL");
    return sample_lex_number_(p, len, off + 1u, ".eEpPuUlL");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    size_t end =
        sample_scan_ident_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off, end - off, sample_upc_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_upc_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (sample_kw_match_(p + off, end - off, sample_upc_types_,
                              SAMPLE_ARRAY_LEN_(sample_upc_types_)))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_upc_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_upc_lex_step_);
}
/* C11 outline plus the `} Name;` typedef-close form used by .upc aggregates. */
static size_t sample_upc_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                        SampleSymbol *out, size_t cap) {
  size_t count = sample_outline_parse_(snap, out, cap), i;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent;
    if (p >= it.len || it.line[p] != '}')
      continue;
    p = sample_skip_ws_(it.line, it.len, p + 1u);
    if (p >= it.len || !sample_intel_is_ident_start_(it.line[p]))
      continue;
    {
      size_t end = sample_scan_ident_(it.line, it.len, p + 1u,
                                      sample_intel_is_ident_char_);
      bool dup = false;
      for (i = 0; i < count; ++i)
        if (strlen(out[i].name) == end - p &&
            !memcmp(out[i].name, it.line + p, end - p))
          dup = true;
      if (!dup)
        sample_symbol_push_at_(out, &count, cap, &it, p, end - p, p,
                               SAMPLE_SYM_TYPEDEF);
    }
  }
  return count;
}

/* 5e3. TurboCardaQL (.upql, cardaql) ----------------------------------- */
/* SQL-92 dialect (spec v2.3 section 2), case-insensitive keywords.
 * Strings use '' escapes (no backslash escape). */
static const char *const sample_upql_extensions_[] = {".upql", NULL};
static const char *const sample_upql_aliases_[] = {
    BORLAND_SAMPLE_LANG_CARDAQL_ALIASES, NULL};
static const char *const sample_upql_keywords_[] = {
    "SELECT",    "FROM",     "WHERE",     "CREATE",   "VALIDATOR", "TYPE",
    "VARIANT",   "FUNCTION", "VIEW",      "AS",       "AND",       "OR",
    "NOT",       "EXISTS",   "CASE",      "WHEN",     "THEN",      "ELSE",
    "END",       "IN",       "BETWEEN",   "JOIN",     "INNER",     "LEFT",
    "RIGHT",     "OUTER",    "ON",        "GROUP",    "BY",        "HAVING",
    "UNION",     "ALL",      "DISTINCT",  "SUM",      "COUNT",     "MIN",
    "MAX",       "AVG",      "COALESCE",  "NULL",     "TRUE",      "FALSE",
    "IS",        "LIKE",     "PRIMARY",   "KEY",      "TARGET",    "ASSERT",
    "WITH",      "DATUM",    "REDEEMER",  "SPENDING", "MINTING",   "CERTIFYING",
    "REWARDING", "VOTING",   "PROPOSING", "BLASTER",  "INVARIANT", "INT",
    "BYTES",     "TEXT",     "BOOL",      "LIMIT"};
static const SampleStdDoc sample_upql_docs_[] = {
    {"PAYS_PKH", "PAYS_PKH(output, pkh) — Total output-pays-pkh predicate"},
    {"PAYS_SCRIPT",
     "PAYS_SCRIPT(output, hash) — Total output-pays-script predicate"},
    {"HAS_DATUM_HASH",
     "HAS_DATUM_HASH(output, hash) — Total datum-hash predicate"},
    {"VALIDITY_STARTS_AT_OR_AFTER",
     "VALIDITY_STARTS_AT_OR_AFTER(ts) — Safe lower validity fence"},
    {"VALIDITY_ENDS_BEFORE",
     "VALIDITY_ENDS_BEFORE(ts) — Safe upper validity fence"},
    {"COALESCE", "COALESCE(a, b) — First non-NULL value"},
    {"TX_SIGNATORIES", "tx_signatories — Virtual relation (idx, pkh)"},
    {"TX_OUTPUTS", "tx_outputs — Virtual relation of transaction outputs"},
    {"TX_INPUTS", "tx_inputs — Virtual relation of transaction inputs"},
    {"TX_MINT", "tx_mint — Virtual relation (policy_id, asset_name, qty)"},
    {"SERIALISE_DATA", "serialise_data(data) — Canonical Data serialisation"},
    {"BLAKE2B_256", "blake2b_256(bytes) — BLAKE2b-256 digest"}};
static size_t sample_upql_lex_step_(const char *p, size_t len, size_t off,
                                    bool first_nonblank, bool preceded_by_ws,
                                    void *state, TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '-' && off + 1u < len && p[off + 1u] == '-') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '/' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*/");
  }
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '\'', true);
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '"', true);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "._");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_imatch_(p + off, end - off, sample_upql_keywords_,
                          SAMPLE_ARRAY_LEN_(sample_upql_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_upql_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_upql_lex_step_);
}
static size_t sample_upql_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                         SampleSymbol *out, size_t cap) {
  static const SampleKwKind kUpqlDefs[] = {
      {"CREATE VALIDATOR", SAMPLE_SYM_HEADER},
      {"CREATE FUNCTION", SAMPLE_SYM_FUNCTION},
      {"CREATE VIEW", SAMPLE_SYM_STRUCT},
      {"CREATE TYPE", SAMPLE_SYM_STRUCT},
      {"CREATE VARIANT", SAMPLE_SYM_ENUM}};
  return sample_kw_outline_parse_(
      snap, out, cap, kUpqlDefs, SAMPLE_ARRAY_LEN_(kUpqlDefs),
      sample_intel_is_ident_start_, sample_intel_is_ident_char_);
}

/* 5e4. TurboSPADA (.ada, spada) ---------------------------------------- */
/* SPARK/Ada 2012+ dialect for Cardano validators (cabol/examples/spada):
 * case-insensitive keywords; `--` line comments; "" escapes in strings. */
static const char *const sample_spada_extensions_[] = {".ada", NULL};
static const char *const sample_spada_aliases_[] = {
    BORLAND_SAMPLE_LANG_SPADA_ALIASES, NULL};
static const char *const sample_spada_keywords_[] = {"abort",
                                                     "abs",
                                                     "abstract",
                                                     "aliased",
                                                     "all",
                                                     "and",
                                                     "array",
                                                     "at",
                                                     "begin",
                                                     "body",
                                                     "case",
                                                     "constant",
                                                     "declare",
                                                     "delay",
                                                     "delta",
                                                     "digits",
                                                     "do",
                                                     "else",
                                                     "elsif",
                                                     "end",
                                                     "entry",
                                                     "exception",
                                                     "exit",
                                                     "for",
                                                     "function",
                                                     "generic",
                                                     "goto",
                                                     "if",
                                                     "in",
                                                     "is",
                                                     "limited",
                                                     "loop",
                                                     "mod",
                                                     "new",
                                                     "not",
                                                     "null",
                                                     "of",
                                                     "or",
                                                     "others",
                                                     "out",
                                                     "package",
                                                     "pragma",
                                                     "private",
                                                     "procedure",
                                                     "raise",
                                                     "range",
                                                     "record",
                                                     "rem",
                                                     "renames",
                                                     "requeue",
                                                     "return",
                                                     "reverse",
                                                     "select",
                                                     "separate",
                                                     "subtype",
                                                     "tagged",
                                                     "task",
                                                     "terminate",
                                                     "then",
                                                     "type",
                                                     "until",
                                                     "use",
                                                     "when",
                                                     "while",
                                                     "with",
                                                     "xor",
                                                     "pre",
                                                     "post",
                                                     "global",
                                                     "depends",
                                                     "contract_cases",
                                                     "assert",
                                                     "ghost",
                                                     "spark_mode",
                                                     "true",
                                                     "false",
                                                     "valid",
                                                     "vesting",
                                                     "lovelace",
                                                     "pkh"};
static const char *const sample_spada_types_[] = {
    "Boolean", "Pub_Key_Hash", "Posix_Time", "Opaque_Data",
    "Integer", "Positive",     "Natural",    "String"};
static const SampleStdDoc sample_spada_docs_[] = {
    {"Signed_By", "Signed_By (Pkh) — Tx is signed by the payment key hash"},
    {"Starts_After",
     "Starts_After (Deadline) — Validity strictly starts after deadline"},
    {"Pre", "Pre => (condition) — SPARK precondition"},
    {"Post", "Post => (condition) — SPARK postcondition"},
    {"Global", "Global => (Input => (...)) — SPARK global contract"},
    {"Depends", "Depends => (...) — SPARK dependency contract"},
    {"Contract_Cases", "Contract_Cases => (...) — SPARK contract cases"},
    {"Assert", "Assert (condition) — SPARK assertion"},
    {"Ghost", "Ghost — SPARK ghost declaration"},
    {"Spark_Mode", "Spark_Mode => On — SPARK mode pragma"},
    {"Valid", "Valid (X) — SPARK validity attribute"},
    {"True", "True — Boolean literal"},
    {"False", "False — Boolean literal"},
    {"Lovelace", "Lovelace — ADA amount in lovelace"},
    {"Pkh", "Pkh — Payment key hash"}};
static size_t sample_spada_lex_step_(const char *p, size_t len, size_t off,
                                     bool first_nonblank, bool preceded_by_ws,
                                     void *state,
                                     TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '-' && off + 1u < len && p[off + 1u] == '-') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '"', true);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "._#");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_imatch_(p + off, end - off, sample_spada_keywords_,
                          SAMPLE_ARRAY_LEN_(sample_spada_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (sample_kw_imatch_(p + off, end - off, sample_spada_types_,
                               SAMPLE_ARRAY_LEN_(sample_spada_types_)))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_spada_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_spada_lex_step_);
}
static size_t sample_spada_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                          SampleSymbol *out, size_t cap) {
  static const SampleKwKind kSpadaDefs[] = {
      {"package body", SAMPLE_SYM_HEADER}, {"package", SAMPLE_SYM_HEADER},
      {"function", SAMPLE_SYM_FUNCTION},   {"procedure", SAMPLE_SYM_FUNCTION},
      {"type", SAMPLE_SYM_STRUCT},         {"subtype", SAMPLE_SYM_STRUCT}};
  return sample_kw_outline_parse_(
      snap, out, cap, kSpadaDefs, SAMPLE_ARRAY_LEN_(kSpadaDefs),
      sample_intel_is_ident_start_, sample_intel_is_ident_char_);
}

/* 5e5. TurboForthano (.4th, forthano) ---------------------------------- */
/* Concatenative stack-effect Forth dialect for Cardano validators
 * (cabol/examples/forthano): `\` line comments and `( ... )` stack-effect
 * comments; words are whitespace-delimited tokens, case-insensitive. */
static const char *const sample_forthano_extensions_[] = {".4th", NULL};
static const char *const sample_forthano_aliases_[] = {
    BORLAND_SAMPLE_LANG_FORTHANO_ALIASES, NULL};

static bool sample_forthano_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '>';
}
static bool sample_forthano_is_ident_char_(char c) {
  return sample_forthano_is_ident_start_(c) || (c >= '0' && c <= '9') ||
         c == '-' || c == '_' || c == '?';
}
static const char *const sample_forthano_keywords_[] = {
    "record", "end", "enum",  "variant", "param", "entry", "invariant",
    "case",   "of",  "endof", "endcase", "if",    "then",  "else",
    ":",      ";",   "dup",   "swap",    "drop",  "over",  "rot",
    "tuck",   "nip", ">r",    "r@",      "r>",    "2dup",  "2drop",
    "?dup",   "and", "or",    "not",     "xor",   "=",     "<",
    ">",      "<=",  ">=",    "<>",      "0=",    "0<",    "0>",
    "+",      "-",   "*",     "/",       "mod",   "*/",    "negate",
    "abs",    "min", "max",   "1+",      "1-",    "pick",  "roll",
    "depth"};
static const char *const sample_forthano_types_[] = {"PKH", "LOV", "POSIX",
                                                     "BPS"};
static const SampleStdDoc sample_forthano_docs_[] = {
    {"SIGNED-BY?", "SIGNED-BY? ( pkh -- bool ) — Tx is signed by the pkh"},
    {"STARTS-AFTER?",
     "STARTS-AFTER? ( deadline -- bool ) — Validity starts strictly after"},
    {"PAID-TO", "( pkh -- lovelace ) — Total paid to the pkh on outputs"},
    {"FOLD-TX-MINT", "( ... -- acc ) — Fold over flattened mint entries"},
    {"OWN-POLICY", "( -- policy ) — The own minting policy id"},
    {"RECORD", "RECORD Name Tag Field:Type ... END — Datum record"},
    {"ENTRY", "ENTRY <Purpose> <Word> — Validator entry point"},
    {"CASE", "CASE ... OF ... ENDOF ... ENDCASE — Redeemer dispatch"}};
static size_t sample_forthano_lex_step_(const char *p, size_t len, size_t off,
                                        bool first_nonblank,
                                        bool preceded_by_ws, void *state,
                                        TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '\\') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '(') {
    end = off + 1u;
    while (end < len && p[end] != ')' && p[end] != '\n')
      ++end;
    if (end < len && p[end] == ')')
      ++end;
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return end;
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ')')
    return off;
  end = off;
  while (end < len && p[end] != ' ' && p[end] != '\t' && p[end] != '\n' &&
         p[end] != '\r' && p[end] != '"' && p[end] != '(' && p[end] != ')')
    ++end;
  if (end == off)
    return off;
  if (sample_kw_imatch_(p + off, end - off, sample_forthano_keywords_,
                        SAMPLE_ARRAY_LEN_(sample_forthano_keywords_)))
    *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
  else if ((p[off] >= '0' && p[off] <= '9') ||
           (p[off] == '-' && off + 1u < end && p[off + 1u] >= '0' &&
            p[off + 1u] <= '9'))
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
  else if (sample_kw_imatch_(p + off, end - off, sample_forthano_types_,
                             SAMPLE_ARRAY_LEN_(sample_forthano_types_)))
    *role = TIMUI_BORLAND_SYNTAX_TYPE;
  return end;
}
static TimuiBorlandResult sample_syntax_forthano_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_forthano_lex_step_);
}
static size_t
sample_forthano_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                               SampleSymbol *out, size_t cap) {
  static const SampleKwKind kForthanoDefs[] = {
      {"RECORD", SAMPLE_SYM_STRUCT}, {"ENUM", SAMPLE_SYM_ENUM},
      {"VARIANT", SAMPLE_SYM_ENUM},  {"PARAM", SAMPLE_SYM_TYPEDEF},
      {"ENTRY", SAMPLE_SYM_HEADER},  {"INVARIANT", SAMPLE_SYM_FUNCTION},
      {":", SAMPLE_SYM_FUNCTION}};
  return sample_kw_outline_parse_(
      snap, out, cap, kForthanoDefs, SAMPLE_ARRAY_LEN_(kForthanoDefs),
      sample_forthano_is_ident_start_, sample_forthano_is_ident_char_);
}

/* 5e6. TurboLamAda (.lama, lamada) ------------------------------------- */
/* Pure Scheme dialect with hygienic macros for Cardano validators
 * (cabol/examples/lamada): `;` line comments, `#| |#` block comments,
 * case-sensitive identifiers. */
static const char *const sample_lamada_extensions_[] = {".lama", NULL};
static const char *const sample_lamada_aliases_[] = {
    BORLAND_SAMPLE_LANG_LAMADA_ALIASES, NULL};
static const char *const sample_lamada_keywords_[] = {"module",
                                                      "define",
                                                      "define-record",
                                                      "define-variant",
                                                      "define-validator",
                                                      "define-syntax",
                                                      "define-syntax-rule",
                                                      "define-param",
                                                      "lambda",
                                                      "let",
                                                      "let*",
                                                      "letrec",
                                                      "if",
                                                      "match",
                                                      "and",
                                                      "or",
                                                      "not",
                                                      "begin",
                                                      "quote",
                                                      "quasiquote",
                                                      "unquote",
                                                      "unquote-splicing",
                                                      "set!",
                                                      "require!",
                                                      "else",
                                                      "=>",
                                                      "syntax-rules",
                                                      "signed-by?",
                                                      "starts-after?",
                                                      "paid-to",
                                                      "fold-mint",
                                                      "own-policy"};
static const char *const sample_lamada_types_[] = {
    "pkh", "posix-time", "lovelace", "basis-points", "int", "data", "bool"};
static const SampleStdDoc sample_lamada_docs_[] = {
    {"signed-by?", "(signed-by? pkh) — Tx is signed by the pkh"},
    {"starts-after?",
     "(starts-after? deadline) — Validity starts strictly after deadline"},
    {"paid-to", "(paid-to pkh) — Total lovelace paid to the pkh"},
    {"fold-mint", "(fold-mint proc init) — Fold over flattened mint entries"},
    {"own-policy", "(own-policy) — The own minting policy id"},
    {"require!", "(require! ok \"msg\") — Abort unless ok holds"},
    {"define-validator",
     "(define-validator name purpose (binders) body) — Validator entry"},
    {"define-record",
     "(define-record name tag (field type) ...) — Datum record"},
    {"define-syntax-rule",
     "(define-syntax-rule (name arg ...) template) — Hygienic macro"}};
static size_t sample_lamada_lex_step_(const char *p, size_t len, size_t off,
                                      TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  if ((c >= '0' && c <= '9') || ((c == '+' || c == '-') && off + 1u < len &&
                                 p[off + 1u] >= '0' && p[off + 1u] <= '9')) {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, ".+-/xXabcdefABCDEF");
  }
  if (c == '+' || c == '-' || sample_scheme_is_ident_start_((char)c) ||
      c >= 128) {
    size_t end =
        sample_scan_ident_utf8_(p, len, off + 1, sample_scheme_is_ident_char_);
    if (SAMPLE_KW_MATCH_(p + off, end - off, sample_lamada_keywords_))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (SAMPLE_KW_MATCH_(p + off, end - off, sample_lamada_types_))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_lamada_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_two_pass_(snap, scratch, out_spans, out_count, ';', "#|",
                                 "|#", true, sample_lamada_lex_step_);
}
static size_t sample_lamada_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    size_t p = it.indent;
    if (sample_scan_block_comment_(&it, &comment_depth, "#|", "|#", ";") ||
        p >= it.len || it.line[p] != '(')
      continue;
    {
      size_t d = sample_skip_ws_(it.line, it.len, p + 1);
      static const SampleKwKind kLamadaDefs[] = {
          {"define-record", SAMPLE_SYM_STRUCT},
          {"define-variant", SAMPLE_SYM_ENUM},
          {"define-validator", SAMPLE_SYM_FUNCTION},
          {"define-syntax-rule", SAMPLE_SYM_MACRO},
          {"define-syntax", SAMPLE_SYM_MACRO},
          {"define-param", SAMPLE_SYM_TYPEDEF},
          {"define", SAMPLE_SYM_FUNCTION},
          {"module", SAMPLE_SYM_HEADER}};
      SampleSymbolKind skind = SAMPLE_SYM_FUNCTION;
      size_t pos =
          sample_match_kw_kind_(it.line, it.len, d, kLamadaDefs,
                                SAMPLE_ARRAY_LEN_(kLamadaDefs), &skind);
      if (pos) {
        if (pos < it.len && it.line[pos] == '(' && skind != SAMPLE_SYM_HEADER)
          pos = sample_skip_ws_(it.line, it.len, pos + 1);
        (void)sample_symbol_push_ident_(out, &count, cap, &it, pos, p, skind,
                                        sample_scheme_is_ident_start_,
                                        sample_scheme_is_ident_char_);
      }
    }
  }
  return count;
}

/* 5e7. TurboLinAda (.lina, linada) ------------------------------------- */
/* Linear resource-ownership dialect for Cardano validators
 * (cabol/examples/linada): `//` line comments, case-sensitive keywords;
 * the OwnInput handle must be discharged on every path. */
static const char *const sample_linada_extensions_[] = {".lina", NULL};
static const char *const sample_linada_aliases_[] = {
    BORLAND_SAMPLE_LANG_LINADA_ALIASES, NULL};
static const char *const sample_linada_keywords_[] = {"validator",
                                                      "datum",
                                                      "record",
                                                      "redeemer",
                                                      "opaque",
                                                      "variant",
                                                      "invariant",
                                                      "spending",
                                                      "minting",
                                                      "params",
                                                      "match",
                                                      "if",
                                                      "else",
                                                      "return",
                                                      "let",
                                                      "true",
                                                      "false",
                                                      "require",
                                                      "reject",
                                                      "authorize_spend",
                                                      "settle_lovelace",
                                                      "mint_single_token",
                                                      "burn_only"};
static const char *const sample_linada_types_[] = {
    "Pkh",      "PosixTime", "Lovelace",       "Int",       "Bool", "Bps",
    "OwnInput", "MintAuth",  "OpaqueRedeemer", "OpaqueData"};
static const SampleStdDoc sample_linada_docs_[] = {
    {"signed_by", "tx.signed_by(pkh) — Tx is signed by the pkh"},
    {"starts_strictly_after",
     "tx.starts_strictly_after(ts) — Validity strictly after ts"},
    {"own_policy", "tx.own_policy() — The own minting policy id"},
    {"authorize_spend",
     "authorize_spend(own, pkh) — Discharge OwnInput by signature"},
    {"settle_lovelace",
     "settle_lovelace(own, pkh, amt) — Discharge OwnInput by payment"},
    {"reject", "reject(own, \"msg\") — Discharge OwnInput and fail"},
    {"require", "require(cond) — Abort unless cond holds"},
    {"validator", "validator Name { ... } — Validator declaration"},
    {"invariant", "invariant name(...) -> Bool { ... } — Named invariant"}};
static size_t sample_linada_lex_step_(const char *p, size_t len, size_t off,
                                      bool first_nonblank, bool preceded_by_ws,
                                      void *state,
                                      TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '/' && off + 1u < len && p[off + 1u] == '/') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '/' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*/");
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "._");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off, end - off, sample_linada_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_linada_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (sample_kw_match_(p + off, end - off, sample_linada_types_,
                              SAMPLE_ARRAY_LEN_(sample_linada_types_)))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_linada_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_linada_lex_step_);
}
static size_t sample_linada_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  static const SampleKwKind kLinadaDefs[] = {
      {"datum record", SAMPLE_SYM_STRUCT},
      {"redeemer variant", SAMPLE_SYM_ENUM},
      {"redeemer opaque", SAMPLE_SYM_STRUCT},
      {"validator", SAMPLE_SYM_HEADER},
      {"invariant", SAMPLE_SYM_FUNCTION},
      {"spending", SAMPLE_SYM_FUNCTION},
      {"minting", SAMPLE_SYM_FUNCTION}};
  return sample_kw_outline_parse_(
      snap, out, cap, kLinadaDefs, SAMPLE_ARRAY_LEN_(kLinadaDefs),
      sample_intel_is_ident_start_, sample_intel_is_ident_char_);
}

/* 5e8. TurboAdaTalk (.atalk, adatalk) ---------------------------------- */
/* Pure Smalltalk-80 OOP dialect for Cardano validators
 * (cabol/examples/adatalk): `"..."` comments, `'...'` symbols/strings,
 * keyword selectors (`validate:redeeming:`) and `^` returns. */
static const char *const sample_adatalk_extensions_[] = {".atalk", NULL};
static const char *const sample_adatalk_aliases_[] = {
    BORLAND_SAMPLE_LANG_ADATALK_ALIASES, NULL};
static const char *const sample_adatalk_keywords_[] = {"self",
                                                       "super",
                                                       "true",
                                                       "false",
                                                       "nil",
                                                       "subclass",
                                                       "methodsFor",
                                                       "instanceVariableNames",
                                                       "classVariableNames",
                                                       "poolDictionaries",
                                                       "category",
                                                       "datum",
                                                       "redeemer",
                                                       "params",
                                                       "opaque",
                                                       "tag",
                                                       "field",
                                                       "fields"};
static const SampleStdDoc sample_adatalk_docs_[] = {
    {"subclass:",
     "Validator subclass: Name [ ... ] — Validator class definition"},
    {"datum", "datum Name tag: N [ field : Type. ] — Datum declaration"},
    {"redeemer", "redeemer Name [ Arm tag: N. ] — Redeemer declaration"},
    {"params", "params [ field : Type. ] — Script parameters"},
    {"opaque", "opaque — Opaque (uninterpreted) datum/redeemer"},
    {"methodsFor:", "!Class methodsFor: 'protocol'! — Method protocol"},
    {"txInfo", "self txInfo — The transaction info object"},
    {"startsStrictlyAfter:",
     "startsStrictlyAfter: ts — Validity strictly after ts"},
    {"datumSpec", "datumSpec — Datum record specification"},
    {"redeemerSpec", "redeemerSpec — Redeemer specification"},
    {"validate:redeeming:",
     "validate: datum redeeming: redeemer — Spending validation"}};
static size_t sample_adatalk_lex_step_(const char *p, size_t len, size_t off,
                                       bool first_nonblank, bool preceded_by_ws,
                                       void *state,
                                       TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '"') {
    end = off + 1u;
    while (end < len && p[end] != '"')
      ++end;
    if (end < len)
      ++end;
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return end;
  }
  if (c == '\'') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_scan_quoted_nobs_(p, len, off, '\'', true);
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "._");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (end < len && p[end] == ':' && !(end + 1u < len && p[end + 1u] == '=')) {
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
      return end + 1u;
    }
    if (sample_kw_match_(p + off, end - off, sample_adatalk_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_adatalk_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (c >= 'A' && c <= 'Z')
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_adatalk_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_adatalk_lex_step_);
}
static size_t
sample_adatalk_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                              SampleSymbol *out, size_t cap) {
  size_t count = 0;
  bool in_comment = false;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  while (sample_line_next_(&it, out, count, cap)) {
    bool starts_in_comment = in_comment;
    size_t i;
    for (i = 0; i < it.len; ++i)
      if (it.line[i] == '"')
        in_comment = !in_comment;
    if (starts_in_comment || it.len == 0)
      continue;
    {
      size_t p = it.indent;
      if (p >= it.len)
        continue;
      if (it.line[p] == '"')
        continue;
      if (sample_imatch_at_(it.line, it.len, p, "Validator subclass:")) {
        size_t pos = p + strlen("Validator subclass:");
        while (pos < it.len && (it.line[pos] == ' ' || it.line[pos] == '\t' ||
                                it.line[pos] == '#'))
          ++pos;
        if (pos < it.len && sample_intel_is_ident_start_(it.line[pos]))
          (void)sample_symbol_push_ident_(
              out, &count, cap, &it, pos, p, SAMPLE_SYM_STRUCT,
              sample_intel_is_ident_start_, sample_intel_is_ident_char_);
      } else if (sample_imatch_at_(it.line, it.len, p, "datum ") ||
                 sample_imatch_at_(it.line, it.len, p, "redeemer ")) {
        /* Modern Option A declaration: push the declared type name. */
        size_t pos = p;
        while (pos < it.len && sample_intel_is_ident_char_(it.line[pos]))
          ++pos;
        while (pos < it.len && (it.line[pos] == ' ' || it.line[pos] == '\t' ||
                                it.line[pos] == '#'))
          ++pos;
        if (pos < it.len && sample_intel_is_ident_start_(it.line[pos]))
          (void)sample_symbol_push_ident_(
              out, &count, cap, &it, pos, p, SAMPLE_SYM_STRUCT,
              sample_intel_is_ident_start_, sample_intel_is_ident_char_);
      } else if (sample_intel_is_ident_start_(it.line[p])) {
        /* Modern block method header (indented): keyword or unary. */
        size_t mend =
            sample_scan_ident_(it.line, it.len, p, sample_intel_is_ident_char_);
        size_t q = mend;
        bool is_method = false;
        if (q < it.len && it.line[q] == ':')
          is_method = true;
        else {
          while (q < it.len && (it.line[q] == ' ' || it.line[q] == '\t'))
            ++q;
          if (q < it.len && it.line[q] == '[')
            is_method = true;
        }
        if (is_method)
          (void)sample_symbol_push_at_(out, &count, cap, &it, p, mend - p, 0,
                                       SAMPLE_SYM_FUNCTION);
      } else if (it.line[0] == '!' && it.len > 1u &&
                 sample_intel_is_ident_start_(it.line[1])) {
        size_t end = sample_scan_ident_(it.line, it.len, 1u,
                                        sample_intel_is_ident_char_);
        bool dup = false;
        for (i = 0; i < count; ++i)
          if (strlen(out[i].name) == end - 1u &&
              !memcmp(out[i].name, it.line + 1, end - 1u))
            dup = true;
        if (!dup)
          sample_symbol_push_at_(out, &count, cap, &it, 1u, end - 1u, 0,
                                 SAMPLE_SYM_STRUCT);
      } else if (it.indent == 0 && sample_intel_is_ident_start_(it.line[0])) {
        size_t end =
            sample_scan_ident_(it.line, it.len, 0, sample_intel_is_ident_char_);
        sample_symbol_push_at_(out, &count, cap, &it, 0, end, 0,
                               SAMPLE_SYM_FUNCTION);
      }
    }
  }
  return count;
}
/* 5e9. TurboObjUplC (.m, objuplc) --------------------------------------- */
/* Objective-C-flavored dialect for Cardano validators
 * (cabol/examples/obj_uplc): `//` comments, `@record`/`@variant`/
 * `@validator` directives, `[...]` message sends and `require(...)`. */
static const char *const sample_objuplc_extensions_[] = {".m", NULL};
static const char *const sample_objuplc_aliases_[] = {
    BORLAND_SAMPLE_LANG_OBJUPLC_ALIASES, NULL};
static const char *const sample_objuplc_keywords_[] = {
    "validator", "implementation", "end",    "record", "variant",
    "opaque",    "params",         "encode", "decode", "require",
    "switch",    "case",           "for",    "in",     "return",
    "if",        "else",           "true",   "false",  "void"};
static const char *const sample_objuplc_types_[] = {
    "Bool", "Int",  "Pkh",    "Lovelace", "PosixTime", "PolicyId",  "AssetName",
    "Bps",  "Data", "TxInfo", "TxOut",    "MintEntry", "ScriptHash"};
static const SampleStdDoc sample_objuplc_docs_[] = {
    {"@validator", "@validator(spending) Name — Validator declaration"},
    {"@implementation", "@implementation Name — Implementation block"},
    {"@record", "@record Name { ... } — Datum/record declaration"},
    {"@variant", "@variant Name { ... } — Redeemer/variant declaration"},
    {"@opaque", "@opaque Name — Opaque (uninterpreted) datum/redeemer"},
    {"@params", "@params { ... } — Script parameters"},
    {"@encode", "@encode(value) — Encode a value to Plutus Data"},
    {"@decode", "@decode(data) — Decode Plutus Data"},
    {"@end", "@end — End of the implementation block"},
    {"require", "require(cond) — Abort unless cond holds"}};
static size_t sample_objuplc_lex_step_(const char *p, size_t len, size_t off,
                                       bool first_nonblank, bool preceded_by_ws,
                                       void *state,
                                       TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  size_t end;
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '/' && off + 1u < len && p[off + 1u] == '/') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_eol_(p, len, off);
  }
  if (c == '/' && off + 1u < len && p[off + 1u] == '*') {
    *role = TIMUI_BORLAND_SYNTAX_COMMENT;
    return sample_scan_block2_(p, len, off, "*/");
  }
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c == '@' && off + 1u < len && sample_intel_is_ident_start_(p[off + 1u])) {
    end =
        sample_scan_ident_utf8_(p, len, off + 2u, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off + 1u, end - off - 1u, sample_objuplc_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_objuplc_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 1u, "._");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    end =
        sample_scan_ident_utf8_(p, len, off + 1u, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off, end - off, sample_objuplc_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_objuplc_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (sample_kw_match_(p + off, end - off, sample_objuplc_types_,
                              SAMPLE_ARRAY_LEN_(sample_objuplc_types_)) ||
             (c >= 'A' && c <= 'Z'))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}
static TimuiBorlandResult sample_syntax_objuplc_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_objuplc_lex_step_);
}
static size_t
sample_objuplc_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                              SampleSymbol *out, size_t cap) {
  static const SampleKwKind kObjUplcDefs[] = {
      {"@record", SAMPLE_SYM_STRUCT},
      {"@variant", SAMPLE_SYM_ENUM},
      {"@opaque", SAMPLE_SYM_STRUCT},
      {"@implementation", SAMPLE_SYM_HEADER},
      {"@validator(spending)", SAMPLE_SYM_HEADER},
      {"@validator(minting)", SAMPLE_SYM_HEADER},
      {"@validator(certifying)", SAMPLE_SYM_HEADER},
      {"@validator(rewarding)", SAMPLE_SYM_HEADER},
      {"@validator(voting)", SAMPLE_SYM_HEADER},
      {"@validator(proposing)", SAMPLE_SYM_HEADER}};
  return sample_kw_outline_parse_(
      snap, out, cap, kObjUplcDefs, SAMPLE_ARRAY_LEN_(kObjUplcDefs),
      sample_intel_is_ident_start_, sample_intel_is_ident_char_);
}

/* =========================================================================
 * 5e2. UPLC PROFILE (compiled term text; Inspector highlighting, §10)
 * ========================================================================= */

static const char *const sample_uplc_extensions_[] = {".uplc", NULL};
static const char *const sample_uplc_aliases_[] = {"uplc", "UPLC", NULL};
static const char *const sample_uplc_keywords_[] = {
    "program", "lam",   "delay", "force", "builtin",
    "con",     "error", "case",  "constr"};
static const char *const sample_uplc_types_[] = {
    "integer", "bytestring", "string", "unit",  "bool",
    "data",    "list",       "pair",   "array", "value"};

static size_t sample_uplc_lex_step_(const char *p, size_t len, size_t off,
                                    bool first_nonblank, bool preceded_by_ws,
                                    void *state, TimuiBorlandSyntaxRole *role) {
  unsigned char c = (unsigned char)p[off];
  (void)first_nonblank;
  (void)preceded_by_ws;
  (void)state;
  if (c == '"') {
    *role = TIMUI_BORLAND_SYNTAX_STRING;
    return sample_lex_quoted_(p, len, off, '"');
  }
  if (c == '#' && off + 1u < len &&
      ((p[off + 1u] >= '0' && p[off + 1u] <= '9') ||
       (p[off + 1u] >= 'a' && p[off + 1u] <= 'f') ||
       (p[off + 1u] >= 'A' && p[off + 1u] <= 'F'))) {
    size_t end = off + 1u;
    while (end < len && ((p[end] >= '0' && p[end] <= '9') ||
                         (p[end] >= 'a' && p[end] <= 'f') ||
                         (p[end] >= 'A' && p[end] <= 'F')))
      ++end;
    *role = TIMUI_BORLAND_SYNTAX_STRING; /* bytestring hex literal */
    return end;
  }
  if (c == '-' && off + 1u < len && p[off + 1u] >= '0' && p[off + 1u] <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    return sample_lex_number_(p, len, off + 2u, "");
  }
  if (c >= '0' && c <= '9') {
    *role = TIMUI_BORLAND_SYNTAX_NUMBER;
    if (c == '0' && off + 1u < len &&
        (p[off + 1u] == 'x' || p[off + 1u] == 'X'))
      return sample_lex_number_(p, len, off + 2u, "abcdefABCDEF");
    return sample_lex_number_(p, len, off + 1u, "");
  }
  if (sample_intel_is_ident_start_((char)c)) {
    size_t end = sample_scan_ident_(p, len, off, sample_intel_is_ident_char_);
    if (sample_kw_match_(p + off, end - off, sample_uplc_keywords_,
                         SAMPLE_ARRAY_LEN_(sample_uplc_keywords_)))
      *role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    else if (sample_kw_match_(p + off, end - off, sample_uplc_types_,
                              SAMPLE_ARRAY_LEN_(sample_uplc_types_)))
      *role = TIMUI_BORLAND_SYNTAX_TYPE;
    return end;
  }
  return off;
}

static TimuiBorlandResult sample_syntax_uplc_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_engine_(snap, scratch, out_spans, out_count,
                               sample_uplc_lex_step_);
}

static size_t sample_uplc_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                         SampleSymbol *out, size_t cap) {
  (void)snap;
  (void)out;
  (void)cap;
  return 0; /* compiled terms carry no outline symbols */
}

static const SampleStdDoc sample_uplc_docs_[] = {
    {"program", "(program <version> <term>) — UPLC program"},
    {"lam", "(lam <name> <body>) — abstraction"},
    {"builtin", "(builtin <name>) — builtin function"},
    {"con", "(con <type> <value>) — constant"},
    {"force", "(force <term>) — force delayed builtin"},
    {"delay", "(delay <term>) — delayed term"},
    {"error", "(error) — runtime error"},
    {"case", "(case <term> <alt>...) — data case"},
    {"constr", "(constr <tag> <fields>) — construct data"}};

/* 5f. Family profiles -------------------------------------------------- */
static const SampleLanguageProfile sample_language_cabol_ =
    SAMPLE_LANG_PROFILE_("CABOL", "cabol", "cabol-lsp", "CABOL", "cabol",
                         "CABOLFLAGS", NULL, sample_cabol_extensions_,
                         sample_cabol_aliases_, sample_cabol_is_ident_start_,
                         sample_cabol_is_ident_char_, sample_syntax_cabol_,
                         sample_cabol_outline_parse_, sample_cabol_docs_,
                         sample_cabol_keywords_, "#cabol", "compile", ".uplc",
                         "run", "check", "CABOL_LSP", "CABOL_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_pascard_ =
    SAMPLE_LANG_PROFILE_(
        "PasCard", "pascard", "cabol-lsp", "PASCARD", "pascard", "PASCARDFLAGS",
        NULL, sample_pascard_extensions_, sample_pascard_aliases_,
        sample_intel_is_ident_start_, sample_intel_is_ident_char_,
        sample_syntax_pascard_, sample_pascard_outline_parse_,
        sample_pascard_docs_, sample_pascard_keywords_, "#pascard", "compile",
        ".uplc", "run", "check", "PASCARD_LSP", "PASCARD_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_adabasic_ =
    SAMPLE_LANG_PROFILE_(
        "AdaBasic", "adabasic", "cabol-lsp", "ADABASIC", "adabasic",
        "ADABASICFLAGS", NULL, sample_adabasic_extensions_,
        sample_adabasic_aliases_, sample_intel_is_ident_start_,
        sample_intel_is_ident_char_, sample_syntax_adabasic_,
        sample_adabasic_outline_parse_, sample_adabasic_docs_,
        sample_adabasic_keywords_, "#adabasic", "compile", ".uplc", "run",
        "check", "ADABASIC_LSP", "ADABASIC_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_cardalog_ =
    SAMPLE_LANG_PROFILE_(
        "CardaLog", "cardalog", "cabol-lsp", "CARDALOG", "cardalog",
        "CARDALOGFLAGS", NULL, sample_cardalog_extensions_,
        sample_cardalog_aliases_, sample_intel_is_ident_start_,
        sample_intel_is_ident_char_, sample_syntax_cardalog_,
        sample_prolog_outline_parse_, sample_cardalog_docs_,
        sample_cardalog_keywords_, "#cardalog", "compile", ".uplc", "run",
        "check", "CARDALOG_LSP", "CARDALOG_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_karda_ =
    SAMPLE_LANG_PROFILE_("Karda", "karda", "cabol-lsp", "KARDA", "karda",
                         "KARDAFLAGS", NULL, sample_karda_extensions_,
                         sample_karda_aliases_, sample_intel_is_ident_start_,
                         sample_intel_is_ident_char_, sample_syntax_karda_,
                         sample_karda_outline_parse_, sample_karda_docs_,
                         sample_karda_keywords_, "#karda", "compile", ".uplc",
                         "run", "check", "KARDA_LSP", "KARDA_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_uplcc_ =
    SAMPLE_LANG_PROFILE_("uplC", "uplc", "cabol-lsp", "UPLCC", "uplcc",
                         "UPLCCFLAGS", NULL, sample_upc_extensions_,
                         sample_upc_aliases_, sample_intel_is_ident_start_,
                         sample_intel_is_ident_char_, sample_syntax_upc_,
                         sample_upc_outline_parse_, sample_upc_docs_,
                         sample_upc_keywords_, "#uplc", "compile", ".uplc",
                         "run", "check", "UPLC_LSP", "UPLC_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_cardaql_ =
    SAMPLE_LANG_PROFILE_(
        "CardaQL", "cardaql", "cabol-lsp", "CARDAQL", "cardaql", "CARDAQLFLAGS",
        NULL, sample_upql_extensions_, sample_upql_aliases_,
        sample_intel_is_ident_start_, sample_intel_is_ident_char_,
        sample_syntax_upql_, sample_upql_outline_parse_, sample_upql_docs_,
        sample_upql_keywords_, "#cardaql", "compile", ".uplc", "run", "check",
        "CARDAQL_LSP", "CARDAQL_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_spada_ =
    SAMPLE_LANG_PROFILE_("SPADA", "spada", "cabol-lsp", "SPADA", "spada",
                         "SPADAFLAGS", NULL, sample_spada_extensions_,
                         sample_spada_aliases_, sample_intel_is_ident_start_,
                         sample_intel_is_ident_char_, sample_syntax_spada_,
                         sample_spada_outline_parse_, sample_spada_docs_,
                         sample_spada_keywords_, "#spada", "compile", ".uplc",
                         "run", "check", "SPADA_LSP", "SPADA_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_forthano_ =
    SAMPLE_LANG_PROFILE_(
        "Forthano", "forthano", "cabol-lsp", "FORTHANO", "forthano",
        "FORTHANOFLAGS", NULL, sample_forthano_extensions_,
        sample_forthano_aliases_, sample_forthano_is_ident_start_,
        sample_forthano_is_ident_char_, sample_syntax_forthano_,
        sample_forthano_outline_parse_, sample_forthano_docs_,
        sample_forthano_keywords_, "#forthano", "compile", ".uplc", "run",
        "check", "FORTHANO_LSP", "FORTHANO_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_lamada_ =
    SAMPLE_LANG_PROFILE_(
        "LamAda", "lamada", "cabol-lsp", "LAMADA", "lamada", "LAMADAFLAGS",
        NULL, sample_lamada_extensions_, sample_lamada_aliases_,
        sample_scheme_is_ident_start_, sample_scheme_is_ident_char_,
        sample_syntax_lamada_, sample_lamada_outline_parse_,
        sample_lamada_docs_, sample_lamada_keywords_, "#lamada", "compile",
        ".uplc", "run", "check", "LAMADA_LSP", "LAMADA_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_linada_ =
    SAMPLE_LANG_PROFILE_(
        "LinAda", "linada", "cabol-lsp", "LINADA", "linada", "LINADAFLAGS",
        NULL, sample_linada_extensions_, sample_linada_aliases_,
        sample_intel_is_ident_start_, sample_intel_is_ident_char_,
        sample_syntax_linada_, sample_linada_outline_parse_,
        sample_linada_docs_, sample_linada_keywords_, "#linada", "compile",
        ".uplc", "run", "check", "LINADA_LSP", "LINADA_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_adatalk_ =
    SAMPLE_LANG_PROFILE_(
        "AdaTalk", "adatalk", "cabol-lsp", "ADATALK", "adatalk", "ADATALKFLAGS",
        NULL, sample_adatalk_extensions_, sample_adatalk_aliases_,
        sample_intel_is_ident_start_, sample_intel_is_ident_char_,
        sample_syntax_adatalk_, sample_adatalk_outline_parse_,
        sample_adatalk_docs_, sample_adatalk_keywords_, "#adatalk", "compile",
        ".uplc", "run", "check", "ADATALK_LSP", "ADATALK_DAP", "cabol-dap");

static const SampleLanguageProfile sample_language_objuplc_ =
    SAMPLE_LANG_PROFILE_(
        "Obj-uplC", "obj-uplc", "cabol-lsp", "OBJUPLC", "objuplc",
        "OBJUPLCFLAGS", NULL, sample_objuplc_extensions_,
        sample_objuplc_aliases_, sample_intel_is_ident_start_,
        sample_intel_is_ident_char_, sample_syntax_objuplc_,
        sample_objuplc_outline_parse_, sample_objuplc_docs_,
        sample_objuplc_keywords_, "#objuplc", "compile", ".uplc", "run",
        "check", "OBJUPLC_LSP", "OBJUPLC_DAP", "cabol-dap");

/* `.uplc` is display-only: compile_verb NULL keeps the legacy path, so the
 * no-overwrite guard in sample_compile_output_path_ never maps a `.uplc`
 * source onto itself through this profile. */
static const SampleLanguageProfile sample_language_uplc_ = SAMPLE_LANG_PROFILE_(
    "UPLC", "uplc", NULL, NULL, NULL, NULL, NULL, sample_uplc_extensions_,
    sample_uplc_aliases_, sample_intel_is_ident_start_,
    sample_intel_is_ident_char_, sample_syntax_uplc_,
    sample_uplc_outline_parse_, sample_uplc_docs_, sample_uplc_keywords_,
    "#uplc", NULL, NULL, NULL, NULL, NULL, NULL, NULL);

/* =========================================================================
 * 6. WORKBENCH PROFILES & LANGUAGE RESOLVER
 * ========================================================================= */

/* Default turbo_c language set; Haskell requires explicit --lang haskell. */
static const SampleLanguageProfile *const sample_turbo_c_languages_[] = {
    &sample_language_c11_, &sample_language_scheme_, &sample_language_prolog_};

static const SampleLanguageProfile *const sample_all_languages_[] = {
    &sample_language_c11_,      &sample_language_haskell_,
    &sample_language_scheme_,   &sample_language_prolog_,
    &sample_language_cabol_,    &sample_language_pascard_,
    &sample_language_adabasic_, &sample_language_cardalog_,
    &sample_language_karda_,    &sample_language_uplcc_,
    &sample_language_uplc_,     &sample_language_cardaql_,
    &sample_language_spada_,    &sample_language_forthano_,
    &sample_language_lamada_,   &sample_language_linada_,
    &sample_language_adatalk_,  &sample_language_objuplc_};

#define SAMPLE_TURBO_PROFILE_(prog, name, file, langs, nlangs, def_lang)       \
  {(prog),                                                                     \
   "Turbo " name,                                                              \
   "About Turbo " name,                                                        \
   "Turbo " name " IDE",                                                       \
   (file),                                                                     \
   (langs),                                                                    \
   (nlangs),                                                                   \
   (def_lang),                                                                 \
   true}

static const SampleWorkbenchProfile sample_profile_turbo_c_ =
    SAMPLE_TURBO_PROFILE_("turbo_c", "C", "new.c", sample_turbo_c_languages_,
                          SAMPLE_ARRAY_LEN_(sample_turbo_c_languages_),
                          &sample_language_c11_);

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

static const SampleWorkbenchProfile sample_profile_haskell_ =
    SAMPLE_TURBO_PROFILE_("turbo_haskell", "Haskell", "Main.hs",
                          &sample_all_languages_[1], 1u,
                          &sample_language_haskell_);

static const SampleWorkbenchProfile sample_profile_scheme_ =
    SAMPLE_TURBO_PROFILE_("turbo_scheme", "Scheme", "new.ss",
                          &sample_all_languages_[2], 1u,
                          &sample_language_scheme_);

static const SampleWorkbenchProfile sample_profile_prolog_ =
    SAMPLE_TURBO_PROFILE_("turbo_prolog", "Prolog", "new.pl",
                          &sample_all_languages_[3], 1u,
                          &sample_language_prolog_);

/* Branded CABOL-family editions. Explicit literals (not the spaced
 * SAMPLE_TURBO_PROFILE_ format) so the exact names TurboCABOL /
 * TurboPasCard / TurboAdaBasic / TurboCardaLog / TurboKarda appear in
 * the title bar, About dialog, and Help. */
#define SAMPLE_BRANDED_PROFILE_(prog, brand, file, idx, lang)                  \
  {(prog),       (brand), "About " brand,                                      \
   brand " IDE", (file),  &sample_all_languages_[idx],                         \
   1u,           (lang),  true}

static const SampleWorkbenchProfile sample_profile_cabol_ =
    SAMPLE_BRANDED_PROFILE_("turbo_cabol", "TurboCABOL", "new.cabol", 4u,
                            &sample_language_cabol_);

static const SampleWorkbenchProfile sample_profile_pascard_ =
    SAMPLE_BRANDED_PROFILE_("turbo_pascard", "TurboPasCard", "new.pascard", 5u,
                            &sample_language_pascard_);

static const SampleWorkbenchProfile sample_profile_adabasic_ =
    SAMPLE_BRANDED_PROFILE_("turbo_adabasic", "TurboAdaBasic", "new.abas", 6u,
                            &sample_language_adabasic_);

static const SampleWorkbenchProfile sample_profile_cardalog_ =
    SAMPLE_BRANDED_PROFILE_("turbo_cardalog", "TurboCardaLog", "new.clog", 7u,
                            &sample_language_cardalog_);

static const SampleWorkbenchProfile sample_profile_karda_ =
    SAMPLE_BRANDED_PROFILE_("turbo_karda", "TurboKarda", "new.karda", 8u,
                            &sample_language_karda_);

static const SampleWorkbenchProfile sample_profile_uplcc_ =
    SAMPLE_BRANDED_PROFILE_("turbo_uplc", "TurboUplC", "new.upc", 10u,
                            &sample_language_uplcc_);

static const SampleWorkbenchProfile sample_profile_cardaql_ =
    SAMPLE_BRANDED_PROFILE_("turbo_cardaql", "TurboCardaQL", "new.upql", 11u,
                            &sample_language_cardaql_);

static const SampleWorkbenchProfile sample_profile_spada_ =
    SAMPLE_BRANDED_PROFILE_("turbo_spada", "TurboSPADA", "new.ada", 12u,
                            &sample_language_spada_);

static const SampleWorkbenchProfile sample_profile_forthano_ =
    SAMPLE_BRANDED_PROFILE_("turbo_forthano", "TurboForthano", "new.4th", 13u,
                            &sample_language_forthano_);

static const SampleWorkbenchProfile sample_profile_lamada_ =
    SAMPLE_BRANDED_PROFILE_("turbo_lamada", "TurboLamAda", "new.lama", 14u,
                            &sample_language_lamada_);

static const SampleWorkbenchProfile sample_profile_linada_ =
    SAMPLE_BRANDED_PROFILE_("turbo_linada", "TurboLinAda", "new.lina", 15u,
                            &sample_language_linada_);

static const SampleWorkbenchProfile sample_profile_adatalk_ =
    SAMPLE_BRANDED_PROFILE_("turbo_adatalk", "TurboAdaTalk", "new.atalk", 16u,
                            &sample_language_adatalk_);

static const SampleWorkbenchProfile sample_profile_objuplc_ =
    SAMPLE_BRANDED_PROFILE_("turbo_objuplc", "TurboObjUplC", "new.m", 17u,
                            &sample_language_objuplc_);

#undef SAMPLE_BRANDED_PROFILE_

#undef SAMPLE_TURBO_PROFILE_
#undef SAMPLE_LANG_PROFILE_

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
    &sample_profile_turbo_c_,  &sample_profile_haskell_,
    &sample_profile_scheme_,   &sample_profile_prolog_,
    &sample_profile_cabol_,    &sample_profile_pascard_,
    &sample_profile_adabasic_, &sample_profile_cardalog_,
    &sample_profile_karda_,    &sample_profile_uplcc_,
    &sample_profile_cardaql_,  &sample_profile_spada_,
    &sample_profile_forthano_, &sample_profile_lamada_,
    &sample_profile_linada_,   &sample_profile_adatalk_,
    &sample_profile_objuplc_};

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

/* Branded-edition dispatch on basename(argv[0]) (case-insensitive, optional
 * `.exe` suffix): turbo_cabol/turbocabol, turbo_pascard/turbopascard,
 * turbo_adabasic/turboadabasic, turbo_cardalog/turbocardalog,
 * turbo_karda/turbokarda, turbo_uplc/turbouplc, turbo_cardaql/turbocardaql,
 * turbo_spada/turbospada, turbo_forthano/turboforthano,
 * turbo_lamada/turbolamada, turbo_linada/turbolinada,
 * turbo_adatalk/turboadatalk, turbo_objuplc/turboobjuplc launch their
 * branded profile; anything else
 * (including NULL/empty) falls back to Turbo C. */
static inline bool sample_argv0_name_eq_(const char *base, size_t base_len,
                                         const char *name) {
  size_t j;
  if (strlen(name) != base_len)
    return false;
  for (j = 0; j < base_len; ++j) {
    char ca = base[j], cb = name[j];
    if (ca >= 'A' && ca <= 'Z')
      ca = (char)(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z')
      cb = (char)(cb - 'A' + 'a');
    if (ca != cb)
      return false;
  }
  return true;
}

static inline const SampleWorkbenchProfile *
sample_workbench_profile_for_argv0_(const char *a0) {
  static const struct {
    const char *name;
    const SampleWorkbenchProfile *profile;
  } kEditions[] = {{"turbo_cabol", &sample_profile_cabol_},
                   {"turbocabol", &sample_profile_cabol_},
                   {"turbo_pascard", &sample_profile_pascard_},
                   {"turbopascard", &sample_profile_pascard_},
                   {"turbo_adabasic", &sample_profile_adabasic_},
                   {"turboadabasic", &sample_profile_adabasic_},
                   {"turbo_cardalog", &sample_profile_cardalog_},
                   {"turbocardalog", &sample_profile_cardalog_},
                   {"turbo_karda", &sample_profile_karda_},
                   {"turbokarda", &sample_profile_karda_},
                   {"turbo_uplc", &sample_profile_uplcc_},
                   {"turbouplc", &sample_profile_uplcc_},
                   {"turbo_cardaql", &sample_profile_cardaql_},
                   {"turbocardaql", &sample_profile_cardaql_},
                   {"turbo_spada", &sample_profile_spada_},
                   {"turbospada", &sample_profile_spada_},
                   {"turbo_forthano", &sample_profile_forthano_},
                   {"turboforthano", &sample_profile_forthano_},
                   {"turbo_lamada", &sample_profile_lamada_},
                   {"turbolamada", &sample_profile_lamada_},
                   {"turbo_linada", &sample_profile_linada_},
                   {"turbolinada", &sample_profile_linada_},
                   {"turbo_adatalk", &sample_profile_adatalk_},
                   {"turboadatalk", &sample_profile_adatalk_},
                   {"turbo_objuplc", &sample_profile_objuplc_},
                   {"turboobjuplc", &sample_profile_objuplc_}};
  const char *base = a0 ? strrchr(a0, '/') : NULL;
  size_t i, base_len;
  base = base ? base + 1 : a0;
  if (!base || !base[0])
    return &sample_profile_turbo_c_;
  base_len = strlen(base);
  if (base_len > 4u && sample_argv0_name_eq_(base + base_len - 4u, 4u, ".exe"))
    base_len -= 4u;
  for (i = 0; i < sizeof kEditions / sizeof kEditions[0]; ++i)
    if (sample_argv0_name_eq_(base, base_len, kEditions[i].name))
      return kEditions[i].profile;
  return &sample_profile_turbo_c_;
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
  const char *env =
      (lang && lang->cflags_env) ? getenv(lang->cflags_env) : NULL;
  return env ? env : "";
}

/* Resolved LSP server binary: the profile's env override (e.g. CABOL_LSP,
 * PASCARD_LSP, ADABASIC_LSP, CARDALOG_LSP, KARDA_LSP) wins when set and
 * non-empty, then the shared CABOL_LSP fallback for the unified
 * cabol-lsp family profiles, otherwise the static bin. NULL means LSP is
 * cleanly disabled and intelligence degrades to local
 * outline/keyword/doc completion. */
static inline const char *
sample_lang_lsp_bin_(const SampleLanguageProfile *lang) {
  const char *env_bin;
  if (!lang)
    return NULL;
  if (lang->lsp_server_env) {
    env_bin = getenv(lang->lsp_server_env);
    if (env_bin && env_bin[0])
      return env_bin;
    if (strcmp(lang->lsp_server_env, "CABOL_LSP")) {
      env_bin = getenv("CABOL_LSP");
      if (env_bin && env_bin[0])
        return env_bin;
    }
  }
  return lang->lsp_server_bin;
}

/* Resolved DAP adapter binary: the profile's env override (e.g.
 * CABOL_DAP, PASCARD_DAP, ADABASIC_DAP, CARDALOG_DAP, KARDA_DAP) wins
 * when set and non-empty, then the shared CABOL_DAP fallback, otherwise
 * the static bin (cabol-dap for the whole CABOL family). This is
 * separate from the legacy debugger_bin (lldb, C only): family profiles
 * keep debugger_bin NULL so C debug behavior is unchanged. */
static inline const char *
sample_lang_dap_adapter_(const SampleLanguageProfile *lang) {
  const char *env_bin;
  if (!lang)
    return NULL;
  if (lang->dap_adapter_env) {
    env_bin = getenv(lang->dap_adapter_env);
    if (env_bin && env_bin[0])
      return env_bin;
    if (strcmp(lang->dap_adapter_env, "CABOL_DAP")) {
      env_bin = getenv("CABOL_DAP");
      if (env_bin && env_bin[0])
        return env_bin;
    }
  }
  return lang->dap_adapter_bin;
}

/* Compile output path: verb languages write `<stem><compile_out_ext>`
 * (e.g. foo.cabol -> foo.uplc); legacy languages keep `<path>.out`. */
static inline bool
sample_compile_output_path_(const SampleLanguageProfile *lang, const char *path,
                            char *out, size_t cap) {
  int n;
  if (!path || !out || !cap)
    return false;
  if (lang && lang->compile_verb && lang->compile_out_ext) {
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');
    size_t stem_len = (dot && dot != path && (!slash || dot > slash))
                          ? (size_t)(dot - path)
                          : strlen(path);
    n = snprintf(out, cap, "%.*s%s", (int)stem_len, path,
                 lang->compile_out_ext);
    /* Never overwrite the source: `contract.uplc` opened with `--lang
     * cabol` stems to `contract` + `.uplc` == the source path itself, so
     * fall back to appending the extension to the full path. */
    if (n >= 0 && (size_t)n < cap && !strcmp(out, path))
      n = snprintf(out, cap, "%s%s", path, lang->compile_out_ext);
  } else {
    n = snprintf(out, cap, "%s.out", path);
  }
  return n >= 0 && (size_t)n < cap;
}

/* Ctrl-F9 refusal for verb languages without a run/eval route. */
static inline void
sample_run_unavailable_message_(const SampleLanguageProfile *lang, char *out,
                                size_t cap) {
  if (!out || !cap)
    return;
  (void)snprintf(out, cap, "Run: no eval route for %s; use Make (F9)",
                 lang && lang->name ? lang->name : "language");
}

#undef SAMPLE_KW_MATCH_
#undef SAMPLE_ARRAY_LEN_

#endif /* TIMUI_BORLAND_SAMPLE_LANGUAGES_H */
