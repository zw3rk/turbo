/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Modern IDE extensions: Structural AST/Outline, LSP (clangd/completions/hover/
 * definitions), and Debugger/DAP (lldb breakpoints, stepping, locals). */
#ifndef TIMUI_BORLAND_SAMPLE_INTELLIGENCE_H
#define TIMUI_BORLAND_SAMPLE_INTELLIGENCE_H

typedef enum {
  SAMPLE_SYM_FUNCTION = 0,
  SAMPLE_SYM_STRUCT,
  SAMPLE_SYM_ENUM,
  SAMPLE_SYM_TYPEDEF,
  SAMPLE_SYM_MACRO,
  SAMPLE_SYM_HEADER
} SampleSymbolKind;

typedef struct {
  char name[64];
  char signature[128];
  size_t line;
  size_t byte_offset;
  SampleSymbolKind kind;
} SampleSymbol;

typedef struct {
  const char *name;
  const char *signature;
} SampleStdDoc;

typedef struct SampleLanguageProfile {
  const char *name;
  const char *lsp_language_id;
  const char *lsp_server_bin;
  const char *const *extensions;
  bool (*is_ident_start)(char c);
  bool (*is_ident_char)(char c);
  TimuiBorlandResult (*tokenize)(const TimuiBorlandContext *ctx,
                                 const TimuiBorlandTextSnapshot *snap,
                                 TimuiBorlandScratch *scratch,
                                 const TimuiBorlandDecoration **out_spans,
                                 size_t *out_count);
  size_t (*parse_outline)(const TimuiBorlandTextSnapshot *snap,
                          SampleSymbol *out, size_t cap);
  const SampleStdDoc *builtin_docs;
  size_t builtin_doc_count;
  const char *const *keywords;
  size_t keyword_count;
} SampleLanguageProfile;

static bool sample_intel_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_intel_is_ident_char_(char c) {
  return sample_intel_is_ident_start_(c) || (c >= '0' && c <= '9');
}

static bool sample_intel_is_c_keyword_(const char *s, size_t len) {
  static const char *const kw[] = {"if",       "else",     "for",
                                   "while",    "do",       "switch",
                                   "case",     "default",  "break",
                                   "continue", "return",   "goto",
                                   "sizeof",   "typeof",   "alignof",
                                   "_Alignof", "_Generic", "_Static_assert",
                                   "typedef",  "struct",   "union",
                                   "enum",     "static",   "extern",
                                   "inline",   "const",    "volatile",
                                   "restrict", "register", "auto"};
  size_t i;
  for (i = 0; i < sizeof(kw) / sizeof(kw[0]); ++i) {
    if (strlen(kw[i]) == len && !memcmp(s, kw[i], len))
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

/* Fast structural AST / symbol outline parser for C11 source buffers.
 * Populates up to `cap` symbols in `out` and returns the count. */
static size_t sample_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                    SampleSymbol *out, size_t cap) {
  size_t count = 0, line_idx;
  int brace_depth = 0;
  bool in_block_comment = false;
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  for (line_idx = 0; line_idx < snap->line_count && count < cap; ++line_idx) {
    size_t lstart = 0, lend = 0, ldend = 0;
    const char *line;
    size_t len, p = 0;
    if (timui_borland_text_line(snap, line_idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    line = snap->bytes.ptr + lstart;
    len = lend - lstart;
    while (p < len && (line[p] == ' ' || line[p] == '\t'))
      ++p;
    /* Preprocessor directives at top level or indented */
    if (!in_block_comment && p < len && line[p] == '#') {
      size_t d = p + 1;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d + 6 <= len && !memcmp(line + d, "define", 6) &&
          (d + 6 == len || line[d + 6] == ' ' || line[d + 6] == '\t')) {
        d += 6;
        while (d < len && (line[d] == ' ' || line[d] == '\t'))
          ++d;
        if (d < len && sample_intel_is_ident_start_(line[d])) {
          size_t id_start = d;
          while (d < len && sample_intel_is_ident_char_(line[d]))
            ++d;
          SampleSymbol *sym = &out[count++];
          size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                            ? (d - id_start)
                            : sizeof(sym->name) - 1;
          memcpy(sym->name, line + id_start, nlen);
          sym->name[nlen] = '\0';
          sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature),
                                     line + p, len - p);
          sym->line = line_idx;
          sym->byte_offset = lstart + id_start;
          sym->kind = SAMPLE_SYM_MACRO;
        }
      }
    }
    /* Top-level C declarations & function definitions (when brace_depth == 0)
     */
    if (!in_block_comment && brace_depth == 0 && p == 0 && len > 0 &&
        line[0] != '#' && !(len >= 2 && line[0] == '/' && line[1] == '/') &&
        !(len >= 2 && line[0] == '/' && line[1] == '*')) {
      /* Check struct / enum / typedef */
      size_t tok = 0;
      if (len >= 7 && !memcmp(line, "typedef", 7) &&
          (line[7] == ' ' || line[7] == '\t')) {
        tok = 7;
        while (tok < len && (line[tok] == ' ' || line[tok] == '\t'))
          ++tok;
      }
      if ((tok + 6 < len && !memcmp(line + tok, "struct", 6) &&
           (line[tok + 6] == ' ' || line[tok + 6] == '\t')) ||
          (tok + 4 < len && !memcmp(line + tok, "enum", 4) &&
           (line[tok + 4] == ' ' || line[tok + 4] == '\t'))) {
        bool is_enum = (line[tok] == 'e');
        tok += is_enum ? 4 : 6;
        while (tok < len && (line[tok] == ' ' || line[tok] == '\t'))
          ++tok;
        if (tok < len && sample_intel_is_ident_start_(line[tok])) {
          size_t id_start = tok;
          while (tok < len && sample_intel_is_ident_char_(line[tok]))
            ++tok;
          SampleSymbol *sym = &out[count++];
          size_t nlen = (tok - id_start) < sizeof(sym->name) - 1
                            ? (tok - id_start)
                            : sizeof(sym->name) - 1;
          memcpy(sym->name, line + id_start, nlen);
          sym->name[nlen] = '\0';
          sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature),
                                     line, len);
          sym->line = line_idx;
          sym->byte_offset = lstart + id_start;
          sym->kind = is_enum ? SAMPLE_SYM_ENUM : SAMPLE_SYM_STRUCT;
        }
      } else {
        /* Check for top-level function definition: identifier followed by '('
         */
        const char *paren = (const char *)memchr(line, '(', len);
        const char *semi = (const char *)memchr(line, ';', len);
        const char *eq = (const char *)memchr(line, '=', len);
        if (paren && (!semi || semi > paren) && (!eq || eq > paren)) {
          size_t name_end = (size_t)(paren - line);
          while (name_end > 0 &&
                 (line[name_end - 1] == ' ' || line[name_end - 1] == '\t'))
            --name_end;
          size_t name_start = name_end;
          while (name_start > 0 &&
                 sample_intel_is_ident_char_(line[name_start - 1]))
            --name_start;
          if (name_end > name_start &&
              sample_intel_is_ident_start_(line[name_start]) &&
              !sample_intel_is_c_keyword_(line + name_start,
                                          name_end - name_start)) {
            SampleSymbol *sym = &out[count++];
            size_t nlen = (name_end - name_start) < sizeof(sym->name) - 1
                              ? (name_end - name_start)
                              : sizeof(sym->name) - 1;
            memcpy(sym->name, line + name_start, nlen);
            sym->name[nlen] = '\0';
            sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature),
                                       line, len);
            sym->line = line_idx;
            sym->byte_offset = lstart + name_start;
            sym->kind = SAMPLE_SYM_FUNCTION;
          }
        }
      }
    }
    /* Update brace depth & comment state across the line */
    {
      size_t i;
      bool in_str = false, in_chr = false;
      for (i = 0; i < len; ++i) {
        char c = line[i];
        char next = (i + 1 < len) ? line[i + 1] : '\0';
        if (in_block_comment) {
          if (c == '*' && next == '/') {
            in_block_comment = false;
            ++i;
          }
          continue;
        }
        if (in_str) {
          if (c == '\\' && i + 1 < len)
            ++i;
          else if (c == '"')
            in_str = false;
          continue;
        }
        if (in_chr) {
          if (c == '\\' && i + 1 < len)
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

static const char *sample_symbol_kind_tag_(SampleSymbolKind kind) {
  switch (kind) {
  case SAMPLE_SYM_FUNCTION:
    return "fn";
  case SAMPLE_SYM_STRUCT:
    return "struct";
  case SAMPLE_SYM_ENUM:
    return "enum";
  case SAMPLE_SYM_TYPEDEF:
    return "type";
  case SAMPLE_SYM_MACRO:
    return "macro";
  case SAMPLE_SYM_HEADER:
    return "hdr";
  default:
    return "sym";
  }
}

static size_t sample_intel_word_at_lang_(const SampleLanguageProfile *lang,
                                         const TimuiBorlandTextSnapshot *snap,
                                         size_t cursor, bool prefix_only,
                                         char *out_word, size_t cap,
                                         size_t *out_start, size_t *out_end) {
  size_t s, e;
  bool (*is_id_char)(char) = (lang && lang->is_ident_char)
                                 ? lang->is_ident_char
                                 : sample_intel_is_ident_char_;
  if (!snap || !snap->bytes.ptr || !cap) {
    if (out_word && cap)
      out_word[0] = '\0';
    return 0;
  }
  if (cursor > snap->length)
    cursor = snap->length;
  s = cursor;
  while (s > 0 && is_id_char(snap->bytes.ptr[s - 1]))
    --s;
  e = cursor;
  if (!prefix_only) {
    while (e < snap->length && is_id_char(snap->bytes.ptr[e]))
      ++e;
  }
  if (out_start)
    *out_start = s;
  if (out_end)
    *out_end = e;
  size_t len = e > s ? e - s : 0;
  if (len >= cap)
    len = cap - 1;
  if (out_word) {
    if (len > 0)
      memcpy(out_word, snap->bytes.ptr + s, len);
    out_word[len] = '\0';
  }
  return len;
}

static inline size_t sample_intel_word_at_(const TimuiBorlandTextSnapshot *snap,
                                           size_t cursor, bool prefix_only,
                                           char *out_word, size_t cap,
                                           size_t *out_start, size_t *out_end) {
  return sample_intel_word_at_lang_(NULL, snap, cursor, prefix_only, out_word,
                                    cap, out_start, out_end);
}

/* Standard C11 & POSIX library quick-reference for instant Hover & Completion
 */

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

static const char *const sample_c11_keywords_[] = {
    "include",  "define",   "ifdef",   "ifndef", "endif",  "pragma", "struct",
    "typedef",  "enum",     "union",   "static", "inline", "const",  "unsigned",
    "uint64_t", "uint32_t", "size_t",  "int",    "char",   "void",   "bool",
    "true",     "false",    "NULL",    "return", "sizeof", "switch", "case",
    "break",    "continue", "default", "while",  "for",    "if",     "else"};

static const SampleLanguageProfile sample_language_c11_ = {
    "C11",
    "c",
    "clangd",
    sample_c11_extensions_,
    sample_intel_is_ident_start_,
    sample_intel_is_ident_char_,
    timui_borland_syntax_c,
    sample_outline_parse_,
    sample_std_docs_,
    sizeof(sample_std_docs_) / sizeof(sample_std_docs_[0]),
    sample_c11_keywords_,
    sizeof(sample_c11_keywords_) / sizeof(sample_c11_keywords_[0])};

/* Build completion candidates matching `prefix` from:
 * 1. Symbols in the active document (`lang->parse_outline`)
 * 2. Identifiers across all open workspace documents
 * 3. Standard library functions and language keywords */
static size_t sample_complete_collect_lang_(
    const SampleApp *app, const SampleLanguageProfile *lang,
    const TimuiBorlandTextSnapshot *snap, const char *prefix, size_t prefix_len,
    char items[][64], char details[][64], size_t max_items) {
  size_t count = 0, i, j;
  SampleSymbol syms[64];
  size_t sym_count;
  size_t (*parse_outline)(const TimuiBorlandTextSnapshot *, SampleSymbol *,
                          size_t) = (lang && lang->parse_outline)
                                        ? lang->parse_outline
                                        : sample_outline_parse_;
  bool (*is_id_start)(char) = (lang && lang->is_ident_start)
                                  ? lang->is_ident_start
                                  : sample_intel_is_ident_start_;
  bool (*is_id_char)(char) = (lang && lang->is_ident_char)
                                 ? lang->is_ident_char
                                 : sample_intel_is_ident_char_;
  const SampleStdDoc *builtin_docs =
      lang ? lang->builtin_docs : sample_std_docs_;
  size_t builtin_doc_count =
      lang ? lang->builtin_doc_count
           : (sizeof(sample_std_docs_) / sizeof(sample_std_docs_[0]));
  const char *const *keywords = lang ? lang->keywords : sample_c11_keywords_;
  size_t keyword_count =
      lang ? lang->keyword_count
           : (sizeof(sample_c11_keywords_) / sizeof(sample_c11_keywords_[0]));

  if (!items || !max_items)
    return 0;

  /* 1. Document symbols */
  if (parse_outline && snap) {
    sym_count = parse_outline(snap, syms, 64);
    for (i = 0; i < sym_count && count < max_items; ++i) {
      if (prefix_len == 0 || (strlen(syms[i].name) >= prefix_len &&
                              !strncmp(syms[i].name, prefix, prefix_len) &&
                              strlen(syms[i].name) != prefix_len)) {
        bool dup = false;
        for (j = 0; j < count; ++j)
          if (!strcmp(items[j], syms[i].name)) {
            dup = true;
            break;
          }
        if (!dup) {
          (void)snprintf(items[count], 64, "%s", syms[i].name);
          if (details)
            (void)snprintf(details[count], 64, "[%s] L%zu",
                           sample_symbol_kind_tag_(syms[i].kind),
                           syms[i].line + 1u);
          ++count;
        }
      }
    }
  }

  /* 2. Buffer identifiers */
  if (snap && snap->bytes.ptr && is_id_start && is_id_char) {
    size_t pos = 0;
    while (pos < snap->length && count < max_items) {
      if (is_id_start(snap->bytes.ptr[pos])) {
        size_t start = pos++;
        while (pos < snap->length && is_id_char(snap->bytes.ptr[pos]))
          ++pos;
        size_t len = pos - start;
        if (len > prefix_len && len < 60 &&
            (prefix_len == 0 ||
             !strncmp(snap->bytes.ptr + start, prefix, prefix_len))) {
          bool dup = false;
          for (j = 0; j < count; ++j)
            if (strlen(items[j]) == len &&
                !memcmp(items[j], snap->bytes.ptr + start, len)) {
              dup = true;
              break;
            }
          if (!dup) {
            memcpy(items[count], snap->bytes.ptr + start, len);
            items[count][len] = '\0';
            if (details)
              (void)snprintf(details[count], 64, "[ident]");
            ++count;
          }
        }
      } else {
        ++pos;
      }
    }
  }

  /* 3. Builtin docs */
  if (builtin_docs) {
    for (i = 0; i < builtin_doc_count && count < max_items; ++i) {
      const char *name = builtin_docs[i].name;
      if (!name)
        continue;
      if (prefix_len == 0 ||
          (strlen(name) > prefix_len && !strncmp(name, prefix, prefix_len))) {
        bool dup = false;
        for (j = 0; j < count; ++j)
          if (!strcmp(items[j], name)) {
            dup = true;
            break;
          }
        if (!dup) {
          (void)snprintf(items[count], 64, "%s", name);
          if (details)
            (void)snprintf(details[count], 64, "[stdlib]");
          ++count;
        }
      }
    }
  }

  /* 4. Keywords */
  if (keywords) {
    for (i = 0; i < keyword_count && count < max_items; ++i) {
      const char *kw = keywords[i];
      if (!kw)
        continue;
      if (prefix_len == 0 ||
          (strlen(kw) > prefix_len && !strncmp(kw, prefix, prefix_len))) {
        bool dup = false;
        for (j = 0; j < count; ++j)
          if (!strcmp(items[j], kw)) {
            dup = true;
            break;
          }
        if (!dup) {
          (void)snprintf(items[count], 64, "%s", kw);
          if (details)
            (void)snprintf(details[count], 64, "[kw]");
          ++count;
        }
      }
    }
  }
  (void)app;
  return count;
}

static inline size_t sample_complete_collect_(
    const SampleApp *app, const TimuiBorlandTextSnapshot *snap,
    const char *prefix, size_t prefix_len, char items[][64], char details[][64],
    size_t max_items) {
  return sample_complete_collect_lang_(app, &sample_language_c11_, snap, prefix,
                                       prefix_len, items, details, max_items);
}

/* Compute exact 0-based line and 0-based UTF-16 code-unit offset for LSP 3.17
 * Position requests from a byte offset in `snap`. */
static bool sample_lsp_utf16_pos_(const TimuiBorlandTextSnapshot *snap,
                                  size_t cursor, size_t *out_line0,
                                  size_t *out_utf16_col0) {
  size_t line_idx;
  if (!snap || !snap->bytes.ptr || !out_line0 || !out_utf16_col0)
    return false;
  if (cursor > snap->length)
    cursor = snap->length;
  *out_line0 = 0;
  *out_utf16_col0 = 0;
  for (line_idx = 0; line_idx < snap->line_count; ++line_idx) {
    size_t lstart = 0, lend = 0, ldend = 0;
    if (timui_borland_text_line(snap, line_idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    if (cursor <= lend || line_idx + 1u == snap->line_count) {
      size_t end = cursor < lend ? cursor : lend;
      size_t p = lstart, utf16_units = 0;
      while (p < end) {
        uint32_t cp = 0;
        int n = timui_utf8_decode(snap->bytes.ptr + p, end - p, &cp);
        if (n <= 0) {
          ++p;
          ++utf16_units;
        } else {
          p += (size_t)n;
          utf16_units += cp > 0xFFFFu ? 2u : 1u;
        }
      }
      *out_line0 = line_idx;
      *out_utf16_col0 = utf16_units;
      return true;
    }
  }
  return true;
}

/* Parse compiler/clangd diagnostic lines (`file:line:col: error|warning: ...`)
 * from `tool_text` and append `TIMUI_BORLAND_DECORATION_DIAGNOSTIC` spans for
 * matching lines in `snap`. */
static size_t
sample_diagnostics_decorations_(const SampleApp *app, const SampleFile *file,
                                const TimuiBorlandTextSnapshot *snap,
                                TimuiBorlandScratch *scratch,
                                const TimuiBorlandDecoration **out_spans) {
  TimuiBorlandDecoration temp[32];
  size_t count = 0, pos = 0;
  if (out_spans)
    *out_spans = NULL;
  if (!app || !file || !snap || !scratch || !app->tool_len)
    return 0;
  while (pos < app->tool_len && count < 32) {
    size_t lend = pos;
    while (lend < app->tool_len && app->tool_text[lend] != '\n')
      ++lend;
    const char *line = app->tool_text + pos;
    size_t len = lend - pos;
    /* Look for :<line>:<col>: error: or warning: */
    const char *err_tag = NULL;
    size_t i;
    for (i = 0; i + 8 < len; ++i) {
      if (!memcmp(line + i, ": error:", 8) ||
          !memcmp(line + i, ": fatal error:", 14) ||
          !memcmp(line + i, ": warning:", 10)) {
        err_tag = line + i;
        break;
      }
    }
    if (err_tag) {
      /* Walk backwards from err_tag to parse :line:col */
      const char *p = err_tag;
      while (p > line && p[-1] >= '0' && p[-1] <= '9')
        --p;
      if (p > line && p[-1] == ':') {
        const char *col_colon = p - 1;
        const char *lp = col_colon;
        while (lp > line && lp[-1] >= '0' && lp[-1] <= '9')
          --lp;
        if (lp < col_colon && lp > line && lp[-1] == ':') {
          size_t diag_line = 0;
          const char *d;
          for (d = lp; d < col_colon; ++d)
            diag_line = diag_line * 10u + (size_t)(*d - '0');
          if (diag_line >= 1 && diag_line <= snap->line_count) {
            size_t ls = 0, le = 0, lde = 0;
            if (timui_borland_text_line(snap, diag_line - 1u, &ls, &le, &lde) ==
                    TIMUI_BORLAND_OK &&
                le > ls) {
              temp[count++] = (TimuiBorlandDecoration){
                  snap->document_id,
                  snap->generation,
                  snap->revision,
                  ls,
                  le,
                  TIMUI_BORLAND_DECORATION_DIAGNOSTIC,
                  TIMUI_BORLAND_SYNTAX_PLAIN,
                  TIMUI_ATTR_UNDERLINE | TIMUI_ATTR_BOLD};
            }
          }
        }
      }
    }
    pos = lend + 1u;
  }
  if (!count)
    return 0;
  TimuiBorlandDecoration *alloc =
      (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
          scratch, count * sizeof(*alloc), sizeof(uint64_t));
  if (!alloc)
    return 0;
  memcpy(alloc, temp, count * sizeof(*alloc));
  if (out_spans)
    *out_spans = alloc;
  return count;
}

#include "borland_sample_languages.h"

#endif
