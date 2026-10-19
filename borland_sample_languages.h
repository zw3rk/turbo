/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Pluggable Language Profiles (C11, Haskell, Chez Scheme, Prolog), Workbench
 * Profiles, and Language Resolver. */
#ifndef TIMUI_BORLAND_SAMPLE_LANGUAGES_H
#define TIMUI_BORLAND_SAMPLE_LANGUAGES_H

#ifndef TIMUI_BORLAND_SYNTAX_DIRECTIVE
#define TIMUI_BORLAND_SYNTAX_DIRECTIVE TIMUI_BORLAND_SYNTAX_PREPROC
#endif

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

static inline void sample_symbol_push_(SampleSymbol *out, size_t *count,
                                       size_t cap, const char *name,
                                       size_t name_len, const char *sig,
                                       size_t sig_len, size_t line,
                                       size_t byte_offset,
                                       SampleSymbolKind kind) {
  SampleSymbol *sym;
  size_t nlen;
  if (!out || !count || *count >= cap || !name || !name_len)
    return;
  sym = &out[(*count)++];
  nlen = name_len < sizeof(sym->name) - 1u ? name_len : sizeof(sym->name) - 1u;
  memcpy(sym->name, name, nlen);
  sym->name[nlen] = '\0';
  sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), sig,
                             sig_len);
  sym->line = line;
  sym->byte_offset = byte_offset;
  sym->kind = kind;
}

static inline bool sample_symbol_is_dup_(const SampleSymbol *out, size_t count,
                                         const char *name, size_t len) {
  return count > 0 && strlen(out[count - 1].name) == len &&
         !memcmp(out[count - 1].name, name, len);
}

static const char *sample_symbol_kind_tag_(SampleSymbolKind kind) {
  static const char *const tags[] = {"fn",   "struct", "enum",
                                     "type", "macro",  "hdr"};
  return (size_t)kind < sizeof(tags) / sizeof(tags[0]) ? tags[kind] : "sym";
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
  return sample_kw_match_(s, len, sample_c11_keywords_,
                          sizeof(sample_c11_keywords_) /
                              sizeof(sample_c11_keywords_[0]));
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
      if (d + 6 <= it.len && !memcmp(it.line + d, "define", 6) &&
          (d + 6 == it.len || it.line[d + 6] == ' ' ||
           it.line[d + 6] == '\t')) {
        d = sample_skip_ws_(it.line, it.len, d + 6);
        if (d < it.len && sample_intel_is_ident_start_(it.line[d])) {
          size_t id_start = d;
          d = sample_scan_ident_(it.line, it.len, d,
                                 sample_intel_is_ident_char_);
          sample_symbol_push_(out, &count, cap, it.line + id_start,
                              d - id_start, it.line + it.indent,
                              it.len - it.indent, it.line_idx,
                              it.lstart + id_start, SAMPLE_SYM_MACRO);
        }
      }
    }
    /* Top-level C declarations and function definitions (brace_depth == 0). */
    if (!in_block_comment && brace_depth == 0 && it.indent == 0 && it.len > 0 &&
        it.line[0] != '#' &&
        !(it.len >= 2 && it.line[0] == '/' && it.line[1] == '/') &&
        !(it.len >= 2 && it.line[0] == '/' && it.line[1] == '*')) {
      static const struct {
        const char *kw;
        size_t len;
        SampleSymbolKind kind;
      } kC11Types[] = {{"typedef", 7, SAMPLE_SYM_TYPEDEF},
                       {"struct", 6, SAMPLE_SYM_STRUCT},
                       {"enum", 4, SAMPLE_SYM_ENUM}};
      size_t ti;
      bool matched_type = false;
      for (ti = 0; ti < sizeof(kC11Types) / sizeof(kC11Types[0]); ++ti) {
        size_t id_end =
            sample_scan_ident_(it.line, it.len, 0, sample_intel_is_ident_char_);
        if (id_end != kC11Types[ti].len ||
            memcmp(it.line, kC11Types[ti].kw, id_end) != 0)
          continue;
        matched_type = true;
        size_t p = sample_skip_ws_(it.line, it.len, id_end);
        if (kC11Types[ti].kind == SAMPLE_SYM_TYPEDEF) {
          id_end = sample_scan_ident_(it.line, it.len, p,
                                      sample_intel_is_ident_char_);
          if ((id_end - p == 6 && !memcmp(it.line + p, "struct", 6)) ||
              (id_end - p == 4 && !memcmp(it.line + p, "enum", 4)) ||
              (id_end - p == 5 && !memcmp(it.line + p, "union", 5)))
            p = sample_skip_ws_(it.line, it.len, id_end);
        }
        id_end =
            sample_scan_ident_(it.line, it.len, p, sample_intel_is_ident_char_);
        if (id_end > p && sample_intel_is_ident_start_(it.line[p]))
          sample_symbol_push_(out, &count, cap, it.line + p, id_end - p,
                              it.line, it.len, it.line_idx, it.lstart + p,
                              kC11Types[ti].kind);
        break;
      }
      if (!matched_type) {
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
            sample_symbol_push_(out, &count, cap, it.line + name_start,
                                name_end - name_start, it.line, it.len,
                                it.line_idx, it.lstart + name_start,
                                SAMPLE_SYM_FUNCTION);
          }
        }
      }
    }
    /* Update brace depth & comment state across the line */
    {
      size_t i;
      bool in_str = false, in_chr = false;
      for (i = 0; i < it.len; ++i) {
        char c = it.line[i];
        char next = (i + 1 < it.len) ? it.line[i + 1] : '\0';
        if (in_block_comment) {
          if (c == '*' && next == '/') {
            in_block_comment = false;
            ++i;
          }
          continue;
        }
        if (in_str) {
          if (c == '\\' && i + 1 < it.len)
            ++i;
          else if (c == '"')
            in_str = false;
          continue;
        }
        if (in_chr) {
          if (c == '\\' && i + 1 < it.len)
            ++i;
          else if (c == '\'')
            in_chr = false;
          continue;
        }
        if (c == '/' && next == '/')
          break;
        if (c == '/' && next == '*') {
          in_block_comment = true;
          ++i;
          continue;
        }
        if (c == '"')
          in_str = true;
        else if (c == '\'')
          in_chr = true;
        else if (c == '{')
          ++brace_depth;
        else if (c == '}' && brace_depth > 0)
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
    sample_c11_extensions_,
    sample_c11_aliases_,
    sample_intel_is_ident_start_,
    sample_intel_is_ident_char_,
    timui_borland_syntax_c,
    sample_outline_parse_,
    sample_std_docs_,
    sizeof(sample_std_docs_) / sizeof(sample_std_docs_[0]),
    sample_c11_keywords_,
    sizeof(sample_c11_keywords_) / sizeof(sample_c11_keywords_[0])};

/* =========================================================================
 * 2. HASKELL PROFILE
 * ========================================================================= */

static const char *const sample_haskell_extensions_[] = {".hs", ".lhs", NULL};
static const char *const sample_haskell_aliases_[] = {
    BORLAND_SAMPLE_LANG_HASKELL_ALIASES, NULL};

static bool sample_haskell_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_haskell_is_ident_char_(char c) {
  return sample_haskell_is_ident_start_(c) || (c >= '0' && c <= '9') ||
         c == '\'';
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
    const char *line = it.line;
    size_t len = it.len;
    size_t line_idx = it.line_idx;
    size_t lstart = it.lstart;

    /* Track nested {- ... -} across line */
    sample_scan_block_comment_(line, len, &comment_depth, "{-", "-}", "--");

    if (comment_depth > 0 || len == 0 || line[0] == ' ' || line[0] == '\t' ||
        (len >= 2 && line[0] == '-' && line[1] == '-'))
      continue;

    /* Check data, newtype, type */
    static const struct {
      const char *kw;
      size_t len;
      SampleSymbolKind kind;
    } kHaskellTypes[] = {
        {"data", 4, SAMPLE_SYM_STRUCT},
        {"newtype", 7, SAMPLE_SYM_STRUCT},
        {"type", 4, SAMPLE_SYM_TYPEDEF},
    };
    bool matched_type = false;
    size_t ti;
    for (ti = 0; ti < sizeof(kHaskellTypes) / sizeof(kHaskellTypes[0]); ++ti) {
      size_t kl = kHaskellTypes[ti].len;
      if (len > kl && !memcmp(line, kHaskellTypes[ti].kw, kl) &&
          (line[kl] == ' ' || line[kl] == '\t')) {
        size_t d = sample_skip_ws_(line, len, kl);
        if (d < len && sample_haskell_is_ident_start_(line[d])) {
          size_t id_start = d;
          d = sample_scan_ident_(line, len, d, sample_haskell_is_ident_char_);
          sample_symbol_push_(out, &count, cap, line + id_start, d - id_start,
                              line, len, line_idx, lstart + id_start,
                              kHaskellTypes[ti].kind);
          matched_type = true;
          break;
        }
      }
    }
    if (matched_type)
      continue;

    /* Check class */
    if (len >= 6 && !memcmp(line, "class", 5) &&
        (line[5] == ' ' || line[5] == '\t')) {
      size_t d = 5;
      const char *arrow = NULL;
      size_t k;
      for (k = 5; k + 2 <= len; ++k) {
        if (line[k] == '=' && line[k + 1] == '>') {
          arrow = line + k + 2;
          break;
        }
      }
      if (arrow)
        d = (size_t)(arrow - line);
      d = sample_skip_ws_(line, len, d);
      if (d < len && sample_haskell_is_ident_start_(line[d])) {
        size_t id_start = d;
        d = sample_scan_ident_(line, len, d, sample_haskell_is_ident_char_);
        sample_symbol_push_(out, &count, cap, line + id_start, d - id_start,
                            line, len, line_idx, lstart + id_start,
                            SAMPLE_SYM_STRUCT);
        continue;
      }
    }

    /* Function or value binding at column 0 */
    if (sample_haskell_is_ident_start_(line[0])) {
      size_t d =
          sample_scan_ident_(line, len, 0, sample_haskell_is_ident_char_);
      static const char *const ignored[] = {"module", "import", "instance",
                                            "default", "foreign"};
      if (sample_kw_match_(line, d, ignored,
                           sizeof(ignored) / sizeof(ignored[0])))
        continue;
      bool is_binding = false;
      size_t k;
      for (k = d; k < len; ++k) {
        if (k + 1 < len && line[k] == ':' && line[k + 1] == ':') {
          is_binding = true;
          break;
        }
        if (line[k] == '=') {
          is_binding = true;
          break;
        }
        if (line[k] == '-' && k + 1 < len && line[k + 1] == '-')
          break;
      }
      if (is_binding) {
        if (sample_symbol_is_dup_(out, count, line, d))
          continue;
        sample_symbol_push_(out, &count, cap, line, d, line, len, line_idx,
                            lstart, SAMPLE_SYM_FUNCTION);
      }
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
    sample_haskell_extensions_,
    sample_haskell_aliases_,
    sample_haskell_is_ident_start_,
    sample_haskell_is_ident_char_,
    timui_borland_syntax_haskell,
    sample_haskell_outline_parse_,
    sample_haskell_docs_,
    sizeof(sample_haskell_docs_) / sizeof(sample_haskell_docs_[0]),
    sample_haskell_keywords_,
    sizeof(sample_haskell_keywords_) / sizeof(sample_haskell_keywords_[0])};

/* =========================================================================
 * 3. CHEZ SCHEME PROFILE
 * ========================================================================= */

static const char *const sample_scheme_extensions_[] = {".ss", ".scm", ".sls",
                                                        NULL};
static const char *const sample_scheme_aliases_[] = {
    BORLAND_SAMPLE_LANG_SCHEME_ALIASES, NULL};

static bool sample_scheme_is_ident_start_(char c) {
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
    return true;
  switch (c) {
  case '!':
  case '$':
  case '%':
  case '&':
  case '*':
  case '/':
  case ':':
  case '<':
  case '=':
  case '>':
  case '?':
  case '^':
  case '_':
  case '~':
    return true;
  default:
    return false;
  }
}

static bool sample_scheme_is_ident_char_(char c) {
  if (sample_scheme_is_ident_start_(c) || (c >= '0' && c <= '9'))
    return true;
  switch (c) {
  case '+':
  case '-':
  case '.':
  case '@':
    return true;
  default:
    return false;
  }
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

static bool sample_scheme_is_keyword_(const char *s, size_t len) {
  return sample_kw_match_(s, len, sample_scheme_keywords_,
                          sizeof(sample_scheme_keywords_) /
                              sizeof(sample_scheme_keywords_[0]));
}

static size_t sample_syntax_scheme_lex_(const TimuiBorlandTextSnapshot *s,
                                        TimuiBorlandDecoration *spans) {
  size_t off = 0, count = 0;
  while (off < s->length) {
    size_t begin = off;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    unsigned char c = (unsigned char)s->bytes.ptr[off];

    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      off = sample_lex_skip_ws_(s->bytes.ptr, s->length, off + 1);
      continue;
    }

    if (c == ';') {
      off = sample_lex_line_comment_(s->bytes.ptr, s->length, off + 1);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '#' && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '|') {
      off = sample_lex_block_comment_(s->bytes.ptr, s->length, off, "#|", "|#",
                                      true);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"') {
      off = sample_lex_quoted_(s->bytes.ptr, s->length, off, '"');
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else if (c == '#' && off + 1 < s->length &&
               strchr("tfTFbodxBODX", s->bytes.ptr[off + 1]) != NULL) {
      off += 2;
      while (off < s->length && sample_scheme_is_ident_char_(s->bytes.ptr[off]))
        off++;
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if ((c >= '0' && c <= '9') ||
               ((c == '+' || c == '-') && off + 1 < s->length &&
                s->bytes.ptr[off + 1] >= '0' && s->bytes.ptr[off + 1] <= '9')) {
      off = sample_lex_number_(s->bytes.ptr, s->length, off + 1, ".+-/iI");
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if (c == '+' || c == '-' || sample_scheme_is_ident_start_((char)c) ||
               c >= 128) {
      off++;
      while (off < s->length &&
             (sample_scheme_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      if (sample_scheme_is_keyword_(s->bytes.ptr + begin, off - begin))
        role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    } else {
      off = sample_lex_utf8_step_(s->bytes.ptr, s->length, off);
    }

    sample_lex_emit_(s, spans, &count, begin, off, role);
  }
  return count;
}

static inline TimuiBorlandResult sample_syntax_two_pass_(
    const TimuiBorlandTextSnapshot *snap, TimuiBorlandScratch *scratch,
    const TimuiBorlandDecoration **out_spans, size_t *out_count,
    size_t (*lex_fn)(const TimuiBorlandTextSnapshot *,
                     TimuiBorlandDecoration *)) {
  size_t count;
  TimuiBorlandDecoration *spans = NULL;
  if (!snap || !scratch || !out_spans || !out_count || !lex_fn)
    return TIMUI_BORLAND_INVALID_ARGUMENT;
  if (snap->length == 0 || !snap->bytes.ptr) {
    *out_spans = NULL;
    *out_count = 0;
    return TIMUI_BORLAND_OK;
  }
  count = lex_fn(snap, NULL);
  if (count > 0) {
    spans = (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
        scratch, count * sizeof(*spans), sizeof(uint64_t));
    if (!spans)
      return TIMUI_BORLAND_LIMIT;
    (void)lex_fn(snap, spans);
  }
  *out_spans = spans;
  *out_count = count;
  return TIMUI_BORLAND_OK;
}

static TimuiBorlandResult sample_syntax_scheme_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_two_pass_(snap, scratch, out_spans, out_count,
                                 sample_syntax_scheme_lex_);
}

static size_t sample_scheme_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    const char *line = it.line;
    size_t len = it.len;
    size_t line_idx = it.line_idx;
    size_t lstart = it.lstart;
    size_t p;

    /* Update #| ... |# comment depth */
    sample_scan_block_comment_(line, len, &comment_depth, "#|", "|#", ";");

    if (comment_depth > 0)
      continue;

    p = sample_skip_ws_(line, len, 0);
    if (p >= len || line[p] != '(')
      continue;

    size_t d = sample_skip_ws_(line, len, p + 1);

    /* (define-syntax name ...), (define-record-type name ...), (define name
     * ...) */
    static const struct {
      const char *kw;
      size_t len;
      SampleSymbolKind kind;
    } kSchemeDefs[] = {
        {"define-syntax", 13, SAMPLE_SYM_MACRO},
        {"define-record-type", 18, SAMPLE_SYM_STRUCT},
        {"define", 6, SAMPLE_SYM_FUNCTION},
    };
    bool matched_def = false;
    size_t si;
    for (si = 0; si < sizeof(kSchemeDefs) / sizeof(kSchemeDefs[0]); ++si) {
      size_t kl = kSchemeDefs[si].len;
      if (d + kl <= len && !memcmp(line + d, kSchemeDefs[si].kw, kl) &&
          (d + kl == len || line[d + kl] == ' ' || line[d + kl] == '\t')) {
        size_t pos = sample_skip_ws_(line, len, d + kl);
        if (pos < len && line[pos] == '(' &&
            kSchemeDefs[si].kind != SAMPLE_SYM_MACRO) {
          pos = sample_skip_ws_(line, len, pos + 1);
        }
        if (pos < len && (sample_scheme_is_ident_start_(line[pos]) ||
                          (unsigned char)line[pos] >= 128)) {
          size_t id_start = pos;
          while (pos < len && (sample_scheme_is_ident_char_(line[pos]) ||
                               (unsigned char)line[pos] >= 128))
            ++pos;
          sample_symbol_push_(out, &count, cap, line + id_start, pos - id_start,
                              line + p, len - p, line_idx, lstart + id_start,
                              kSchemeDefs[si].kind);
          matched_def = true;
          break;
        }
      }
    }
    if (matched_def)
      continue;

    /* (library (name ...) ...) */
    if (d + 7 <= len && !memcmp(line + d, "library", 7) &&
        (d + 7 == len || line[d + 7] == ' ' || line[d + 7] == '\t')) {
      d = sample_skip_ws_(line, len, d + 7);
      if (d < len && line[d] == '(') {
        size_t id_start = d;
        size_t paren_depth = 1;
        ++d;
        while (d < len && paren_depth > 0) {
          if (line[d] == '(')
            paren_depth++;
          else if (line[d] == ')')
            paren_depth--;
          ++d;
        }
        sample_symbol_push_(out, &count, cap, line + id_start, d - id_start,
                            line + p, len - p, line_idx, lstart + id_start,
                            SAMPLE_SYM_HEADER);
        continue;
      }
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
    sample_scheme_extensions_,
    sample_scheme_aliases_,
    sample_scheme_is_ident_start_,
    sample_scheme_is_ident_char_,
    sample_syntax_scheme_,
    sample_scheme_outline_parse_,
    sample_scheme_docs_,
    sizeof(sample_scheme_docs_) / sizeof(sample_scheme_docs_[0]),
    sample_scheme_keywords_,
    sizeof(sample_scheme_keywords_) / sizeof(sample_scheme_keywords_[0])};

/* =========================================================================
 * 4. PROLOG PROFILE
 * ========================================================================= */

static const char *const sample_prolog_extensions_[] = {".pl", ".pro", NULL};
static const char *const sample_prolog_aliases_[] = {
    BORLAND_SAMPLE_LANG_PROLOG_ALIASES, NULL};

static bool sample_prolog_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_prolog_is_ident_char_(char c) {
  return sample_prolog_is_ident_start_(c) || (c >= '0' && c <= '9');
}

static const char *const sample_prolog_keywords_[] = {
    "module", "use_module", "dynamic", "discontiguous", "multifile", "is",
    "mod",    "div",        "rem",     "true",          "fail",      "false",
    "halt",   "repeat",     "findall", "bagof",         "setof",     "maplist",
    "member", "append",     "length",  "write",         "writeln",   "format",
    "nl",     "consult",    "trace",   "spy",           "nospy"};

static bool sample_prolog_is_keyword_(const char *s, size_t len) {
  return sample_kw_match_(s, len, sample_prolog_keywords_,
                          sizeof(sample_prolog_keywords_) /
                              sizeof(sample_prolog_keywords_[0]));
}

static size_t sample_syntax_prolog_lex_(const TimuiBorlandTextSnapshot *s,
                                        TimuiBorlandDecoration *spans) {
  size_t off = 0, count = 0;
  while (off < s->length) {
    size_t begin = off;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    unsigned char c = (unsigned char)s->bytes.ptr[off];

    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      off = sample_lex_skip_ws_(s->bytes.ptr, s->length, off + 1);
      continue;
    }

    if (c == '%') {
      off = sample_lex_line_comment_(s->bytes.ptr, s->length, off + 1);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '/' && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '*') {
      off = sample_lex_block_comment_(s->bytes.ptr, s->length, off, "/*", "*/",
                                      false);
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"' || c == '\'') {
      off = sample_lex_quoted_(s->bytes.ptr, s->length, off, (char)c);
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else if ((c == ':' || c == '?') && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '-') {
      off += 2;
      role = TIMUI_BORLAND_SYNTAX_DIRECTIVE;
    } else if (c >= '0' && c <= '9') {
      off = sample_lex_number_(s->bytes.ptr, s->length, off + 1, ".xXoObB_");
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if (sample_prolog_is_ident_start_((char)c) || c >= 128) {
      off++;
      while (off < s->length &&
             (sample_prolog_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      if ((c >= 'A' && c <= 'Z') || c == '_')
        role = TIMUI_BORLAND_SYNTAX_TYPE;
      else if (sample_prolog_is_keyword_(s->bytes.ptr + begin, off - begin))
        role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    } else {
      off = sample_lex_utf8_step_(s->bytes.ptr, s->length, off);
    }

    sample_lex_emit_(s, spans, &count, begin, off, role);
  }
  return count;
}

static TimuiBorlandResult sample_syntax_prolog_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  return sample_syntax_two_pass_(snap, scratch, out_spans, out_count,
                                 sample_syntax_prolog_lex_);
}

static size_t sample_prolog_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0;
  int comment_depth = 0;
  SampleLineIter it = {snap, 0, 0, 0, 0, 0, NULL};
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  while (count < cap && sample_line_next_(&it)) {
    const char *line = it.line;
    size_t len = it.len;
    size_t line_idx = it.line_idx;
    size_t lstart = it.lstart;

    /* Update block comment state */
    sample_scan_block_comment_(line, len, &comment_depth, "/*", "*/", "%");

    if (comment_depth > 0 || len == 0 || line[0] == ' ' || line[0] == '\t' ||
        line[0] == '%')
      continue;

    /* Check :- module(name, ...) */
    if (len >= 2 && line[0] == ':' && line[1] == '-') {
      size_t d = sample_skip_ws_(line, len, 2);
      if (d + 6 <= len && !memcmp(line + d, "module", 6) &&
          (d + 6 == len || line[d + 6] == ' ' || line[d + 6] == '\t' ||
           line[d + 6] == '(')) {
        d = sample_skip_ws_(line, len, d + 6);
        if (d < len && line[d] == '(') {
          d = sample_skip_ws_(line, len, d + 1);
          size_t id_start = d;
          if (d < len && line[d] == '\'') {
            ++d;
            id_start = d;
            while (d < len && line[d] != '\'')
              ++d;
          } else {
            d = sample_scan_ident_(line, len, d, sample_prolog_is_ident_char_);
          }
          if (d > id_start) {
            sample_symbol_push_(out, &count, cap, line + id_start, d - id_start,
                                line, len, line_idx, lstart + id_start,
                                SAMPLE_SYM_HEADER);
            continue;
          }
        }
      }
      continue;
    }

    /* Top-level predicate clause at column 0 */
    if (line[0] >= 'a' && line[0] <= 'z') {
      size_t d = sample_scan_ident_(line, len, 0, sample_prolog_is_ident_char_);
      size_t k = sample_skip_ws_(line, len, d);
      if (k < len && (line[k] == '(' || line[k] == '.' ||
                      (k + 1 < len && line[k] == ':' && line[k + 1] == '-'))) {
        static const char *const ignored[] = {"use_module", "dynamic", "module",
                                              "initialization"};
        if (!sample_kw_match_(line, d, ignored, 4) &&
            !sample_symbol_is_dup_(out, count, line, d)) {
          sample_symbol_push_(out, &count, cap, line, d, line, len, line_idx,
                              lstart, SAMPLE_SYM_FUNCTION);
        }
        continue;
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
    sample_prolog_extensions_,
    sample_prolog_aliases_,
    sample_prolog_is_ident_start_,
    sample_prolog_is_ident_char_,
    sample_syntax_prolog_,
    sample_prolog_outline_parse_,
    sample_prolog_docs_,
    sizeof(sample_prolog_docs_) / sizeof(sample_prolog_docs_[0]),
    sample_prolog_keywords_,
    sizeof(sample_prolog_keywords_) / sizeof(sample_prolog_keywords_[0])};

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
    sizeof(sample_turbo_c_languages_) / sizeof(sample_turbo_c_languages_[0]),
    &sample_language_c11_,
    true};

static const SampleWorkbenchProfile sample_profile_editor_ = {
    "borland_editor",
    "Borland Editor",
    "About Text Editor",
    "Text Editor",
    "untitled.txt",
    sample_all_languages_,
    sizeof(sample_all_languages_) / sizeof(sample_all_languages_[0]),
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

static inline bool sample_lang_has_suffix_(const char *path,
                                           const char *suffix) {
  if (!path || !suffix)
    return false;
  size_t plen = strlen(path), slen = strlen(suffix);
  return plen >= slen && !memcmp(path + plen - slen, suffix, slen);
}

static inline bool
sample_language_matches_path_(const SampleLanguageProfile *lang,
                              const char *path) {
  if (!lang || !lang->extensions || !path)
    return false;
  for (size_t i = 0; lang->extensions[i] != NULL; ++i) {
    if (sample_lang_has_suffix_(path, lang->extensions[i]))
      return true;
  }
  return false;
}

static inline const SampleLanguageProfile *
sample_language_by_name_(const char *name) {
  size_t i, a;
  if (!name || !name[0])
    return NULL;
  for (i = 0;
       i < sizeof(sample_all_languages_) / sizeof(sample_all_languages_[0]);
       ++i) {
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
  for (i = 0;
       i < sizeof(sample_tool_profiles_) / sizeof(sample_tool_profiles_[0]);
       ++i) {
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

static inline const SampleLanguageProfile *
sample_language_for_path_(const char *path, bool turbo) {
  return sample_workbench_language_for_path_(
      turbo ? &sample_profile_turbo_c_ : &sample_profile_editor_, NULL, path);
}

/* Resolves compiler binary and flags for the language profile, or NULL. */
static inline const char *
sample_lang_compiler_(const SampleLanguageProfile *lang) {
  if (lang && lang->compiler_env) {
    const char *env_cc = getenv(lang->compiler_env);
    return (env_cc && env_cc[0]) ? env_cc : lang->compiler_bin;
  }
  return NULL;
}

static inline const char *
sample_lang_cflags_(const SampleLanguageProfile *lang) {
  return (lang && lang->cflags_env) ? getenv(lang->cflags_env) : NULL;
}

#endif /* TIMUI_BORLAND_SAMPLE_LANGUAGES_H */
