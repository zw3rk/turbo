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
  const char *compiler_env;
  const char *compiler_bin;
  const char *cflags_env;
  const char *debugger_bin;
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

typedef struct SampleWorkbenchProfile {
  const char *prog_name;
  const char *title;
  const char *about_title;
  const char *about_headline;
  const char *default_filename;
  const SampleLanguageProfile *const *languages;
  size_t language_count;
  const SampleLanguageProfile *default_language;
  bool has_toolchain;
} SampleWorkbenchProfile;

static bool sample_intel_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_intel_is_ident_char_(char c) {
  return sample_intel_is_ident_start_(c) || (c >= '0' && c <= '9');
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
  return sample_kw_match_(s, len, kw, sizeof(kw) / sizeof(kw[0]));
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

typedef struct {
  const TimuiBorlandTextSnapshot *snap;
  size_t next_idx, line_idx, lstart, len, indent;
  const char *line;
} SampleLineIter;

static inline bool sample_line_next_(SampleLineIter *it) {
  if (!it || !it->snap || !it->snap->bytes.ptr)
    return false;
  while (it->next_idx < it->snap->line_count) {
    size_t idx = it->next_idx++, lstart = 0, lend = 0, ldend = 0, p = 0;
    if (timui_borland_text_line(it->snap, idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    it->line_idx = idx;
    it->lstart = lstart;
    it->line = it->snap->bytes.ptr + lstart;
    it->len = lend - lstart;
    while (p < it->len && (it->line[p] == ' ' || it->line[p] == '\t'))
      ++p;
    it->indent = p;
    return true;
  }
  return false;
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
      size_t d = it.indent + 1;
      while (d < it.len && (it.line[d] == ' ' || it.line[d] == '\t'))
        ++d;
      if (d + 6 <= it.len && !memcmp(it.line + d, "define", 6) &&
          (d + 6 == it.len || it.line[d + 6] == ' ' ||
           it.line[d + 6] == '\t')) {
        d += 6;
        while (d < it.len && (it.line[d] == ' ' || it.line[d] == '\t'))
          ++d;
        if (d < it.len && sample_intel_is_ident_start_(it.line[d])) {
          size_t id_start = d;
          while (d < it.len && sample_intel_is_ident_char_(it.line[d]))
            ++d;
          sample_symbol_push_(out, &count, cap, it.line + id_start,
                              d - id_start, it.line + it.indent,
                              it.len - it.indent, it.line_idx,
                              it.lstart + id_start, SAMPLE_SYM_MACRO);
        }
      }
    }
    /* Top-level C declarations & function definitions (when brace_depth == 0)
     */
    if (!in_block_comment && brace_depth == 0 && it.indent == 0 && it.len > 0 &&
        it.line[0] != '#' &&
        !(it.len >= 2 && it.line[0] == '/' && it.line[1] == '/') &&
        !(it.len >= 2 && it.line[0] == '/' && it.line[1] == '*')) {
      /* Check struct / enum / typedef */
      size_t tok = 0;
      if (it.len >= 7 && !memcmp(it.line, "typedef", 7) &&
          (it.line[7] == ' ' || it.line[7] == '\t')) {
        tok = 7;
        while (tok < it.len && (it.line[tok] == ' ' || it.line[tok] == '\t'))
          ++tok;
      }
      if ((tok + 6 < it.len && !memcmp(it.line + tok, "struct", 6) &&
           (it.line[tok + 6] == ' ' || it.line[tok + 6] == '\t')) ||
          (tok + 4 < it.len && !memcmp(it.line + tok, "enum", 4) &&
           (it.line[tok + 4] == ' ' || it.line[tok + 4] == '\t'))) {
        bool is_enum = (it.line[tok] == 'e');
        tok += is_enum ? 4 : 6;
        while (tok < it.len && (it.line[tok] == ' ' || it.line[tok] == '\t'))
          ++tok;
        if (tok < it.len && sample_intel_is_ident_start_(it.line[tok])) {
          size_t id_start = tok;
          while (tok < it.len && sample_intel_is_ident_char_(it.line[tok]))
            ++tok;
          sample_symbol_push_(out, &count, cap, it.line + id_start,
                              tok - id_start, it.line, it.len, it.line_idx,
                              it.lstart + id_start,
                              is_enum ? SAMPLE_SYM_ENUM : SAMPLE_SYM_STRUCT);
        }
      } else {
        /* Check for top-level function definition: identifier followed by '('
         */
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
    "CC",
    "cc",
    "CFLAGS",
    "lldb",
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

static inline const SampleWorkbenchProfile *
sample_app_profile_(const SampleApp *app) {
  if (app && app->profile)
    return app->profile;
  return (app && app->turbo) ? &sample_profile_turbo_c_
                             : &sample_profile_editor_;
}
static inline const SampleLanguageProfile *
sample_app_language_(const SampleApp *app, const char *path) {
  return sample_workbench_language_for_path_(
      sample_app_profile_(app), app ? app->lang_override : NULL, path);
}

static int sample_lsp_poll_(SampleApp *app) {
  if (app->lsp_job.state == TURBO_C_JOB_IDLE)
    return 1;
  TurboCResult poll_res = turbo_c_job_poll(&app->lsp_job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR) {
    sample_message_(app, "LSP poll: I/O failure", true);
    sample_log_message_(app, "LSP poll: I/O failure");
  }
  if (app->lsp_job.state == TURBO_C_JOB_DONE) {
    if (app->lsp_job.output_len > 0) {
      char clean[512];
      size_t clen = borland_sample_printable(
          app->lsp_job.output, app->lsp_job.output_len, clean, sizeof clean);
      while (clen > 0 && (clean[clen - 1] == '\n' || clean[clen - 1] == '\r' ||
                          clean[clen - 1] == ' '))
        clean[--clen] = '\0';
      if (clen > 0) {
        if (!strncmp(clean, "DEF:", 4)) {
          char msg[256];
          (void)snprintf(msg, sizeof msg, "clangd definition: %s", clean + 4);
          sample_message_(app, msg, false);
          sample_log_message_(app, msg);
        } else {
          char first_line[160];
          size_t fl = 0;
          while (fl < clen && fl + 1 < sizeof(first_line) && clean[fl] != '\n')
            ++fl;
          memcpy(first_line, clean, fl);
          first_line[fl] = '\0';
          if (first_line[0])
            sample_message_(app, first_line, false);
          sample_log_message_(app, clean);
        }
      }
    }
    if (turbo_c_job_release(&app->lsp_job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return 1;
}

static int sample_dbg_poll_(SampleApp *app) {
  if (app->dbg.job.state == TURBO_C_JOB_IDLE)
    return 1;
  TurboCResult poll_res = turbo_c_job_poll(&app->dbg.job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR) {
    sample_message_(app, "Debugger poll: I/O failure", true);
    sample_log_message_(app, "Debugger poll: I/O failure");
  }
  if (app->dbg.job.state == TURBO_C_JOB_DONE) {
    if (app->dbg.job.output_len > 0) {
      char clean[2048];
      size_t clen = borland_sample_printable(
          app->dbg.job.output, app->dbg.job.output_len, clean, sizeof clean);
      if (clen > 0) {
        sample_log_message_(app, clean);
        if (app->run_supported || app->tty_session)
          app->dock_bottom = true;
        sample_message_(app, "Debugger: step complete (see Messages)", false);
      }
    }
    if (turbo_c_job_release(&app->dbg.job) != TURBO_C_OK)
      return 0;
    timui_request_redraw(app->ui);
  }
  return 1;
}

static void sample_syntax_(SampleApp *app,
                           TimuiBorlandWorkbenchEditorInput *input) {
  const TimuiBorlandDecoration *spans[SAMPLE_FILES];
  const TimuiBorlandDecoration *diags[SAMPLE_FILES];
  size_t counts[SAMPLE_FILES], diag_counts[SAMPLE_FILES];
  size_t total = 0, files_with_spans = 0, total_diags = 0, i;
  input->decorations = NULL;
  input->decoration_count = 0;
  if (!app->scratch.data || !app->scratch.capacity)
    return;
  timui_borland_scratch_reset(&app->scratch);
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot snap;
    const char *path = app->files[i].path;
    TimuiBorlandResult r = TIMUI_BORLAND_OK;
    spans[i] = NULL;
    counts[i] = 0;
    diags[i] = NULL;
    diag_counts[i] = 0;
    if (!app->files[i].text ||
        timui_borland_text_snapshot(app->files[i].text, &snap) !=
            TIMUI_BORLAND_OK)
      continue;
    const SampleLanguageProfile *lang = sample_app_language_(app, path);
    if (lang && lang->tokenize)
      r = lang->tokenize(&app->context, &snap, &app->scratch, &spans[i],
                         &counts[i]);
    if (r != TIMUI_BORLAND_OK) {
      spans[i] = NULL;
      counts[i] = 0;
    }
    if ((app->run_supported || app->tty_session) && app->tool_len > 0) {
      diag_counts[i] = sample_diagnostics_decorations_(
          app, &app->files[i], &snap, &app->scratch, &diags[i]);
      total_diags += diag_counts[i];
    }
    if (counts[i] > 0 && spans[i]) {
      if (total > SIZE_MAX - counts[i])
        return;
      total += counts[i];
      ++files_with_spans;
    }
  }
  total += total_diags;
  if (!total)
    return;
  if (files_with_spans == 1u && total_diags == 0u) {
    for (i = 0; i < app->file_count; ++i)
      if (counts[i] > 0 && spans[i]) {
        input->decorations = spans[i];
        input->decoration_count = counts[i];
        return;
      }
  }
  if (total <= SIZE_MAX / sizeof(TimuiBorlandDecoration)) {
    TimuiBorlandDecoration *combined =
        (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
            &app->scratch, total * sizeof *combined, sizeof(uint64_t));
    if (combined) {
      size_t offset = 0;
      for (i = 0; i < app->file_count; ++i) {
        if (counts[i] > 0 && spans[i]) {
          memcpy(combined + offset, spans[i], counts[i] * sizeof *combined);
          offset += counts[i];
        }
        if (diag_counts[i] > 0 && diags[i]) {
          memcpy(combined + offset, diags[i],
                 diag_counts[i] * sizeof *combined);
          offset += diag_counts[i];
        }
      }
      input->decorations = combined;
      input->decoration_count = total;
    }
  }
}

static void sample_card_modal_handle_(SampleApp *app, TimuiFrame *frame,
                                      size_t item_count, size_t *selected) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_MOUSE) {
      if (ev.as.mouse.wheel_y != 0) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (item_count > 0 && selected) {
          if (ev.as.mouse.wheel_y < 0)
            *selected = (*selected + 1u) % item_count;
          else if (ev.as.mouse.wheel_y > 0)
            *selected = *selected > 0 ? *selected - 1u : item_count - 1u;
          timui_request_redraw(app->ui);
        }
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_ENTER ||
          ev.as.key.key == TIMUI_KEY_ESCAPE || ev.as.key.codepoint == '\r' ||
          ev.as.key.codepoint == '\n' ||
          (ev.as.key.key == TIMUI_KEY_F3 && (ev.as.key.mods & TIMUI_MOD_ALT)))
        continue;
      (void)timui_frame_event_claim(frame, events[i].token);
      if (item_count > 0 && selected) {
        if (ev.as.key.key == TIMUI_KEY_DOWN) {
          if (*selected + 1u < item_count)
            ++*selected;
          else
            *selected = 0;
          timui_request_redraw(app->ui);
        } else if (ev.as.key.key == TIMUI_KEY_UP) {
          if (*selected > 0)
            --*selected;
          else
            *selected = item_count - 1u;
          timui_request_redraw(app->ui);
        }
      }
    }
  }
}

static void sample_complete_handle_(SampleApp *app, TimuiFrame *frame) {
  const TimuiRoutedEvent *events = NULL;
  size_t count = 0, i;
  if (app->modal || app->ed.input_focused ||
      timui_frame_events(frame, &events, &count) != TIMUI_OK || !events ||
      !count)
    return;
  for (i = 0; i < count; ++i) {
    TimuiEvent ev;
    if (events[i].claimed)
      continue;
    ev = events[i].event;
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE &&
        ev.as.key.key == TIMUI_KEY_UNKNOWN &&
        (ev.as.key.mods & TIMUI_MOD_CTRL) &&
        (ev.as.key.codepoint == ' ' || ev.as.key.codepoint == '@')) {
      SampleModel model;
      SampleFile *file = NULL;
      TimuiBorlandWorkbenchEditorView *view = NULL;
      TimuiBorlandTextSnapshot snap;
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_model_(app, &model))
        view = sample_active_editor_view_(app, &model, &file, NULL);
      if (view && file && file->text &&
          timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
        char prefix[64];
        size_t wstart = 0, wend = 0;
        const SampleLanguageProfile *lang =
            sample_app_language_(app, file->path);
        size_t plen =
            sample_intel_word_at_lang_(lang, &snap, view->state.cursor, true,
                                       prefix, sizeof prefix, &wstart, &wend);
        app->complete.count = sample_complete_collect_lang_(
            app, lang, &snap, prefix, plen, app->complete.items,
            app->complete.details, 16);
        app->complete.prefix_len = plen;
        app->complete.word_start = wstart;
        app->complete.selected = 0;
        app->complete.visible = app->complete.count > 0;
        timui_request_redraw(app->ui);
      }
      continue;
    }
    if (!app->complete.visible)
      continue;
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_DOWN) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete.selected + 1u < app->complete.count)
          ++app->complete.selected;
        else
          app->complete.selected = 0;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete.selected > 0)
          --app->complete.selected;
        else
          app->complete.selected = app->complete.count - 1u;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
        (void)timui_frame_event_claim(frame, events[i].token);
        app->complete.visible = false;
        timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                 ev.as.key.key == TIMUI_KEY_TAB ||
                 ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n' ||
                 ev.as.key.codepoint == '\t') {
        SampleModel model;
        SampleFile *file = NULL;
        TimuiBorlandWorkbenchEditorView *view = NULL;
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete.selected < app->complete.count &&
            sample_model_(app, &model)) {
          view = sample_active_editor_view_(app, &model, &file, NULL);
          if (view && file && file->text && !view->options.read_only) {
            TimuiBorlandTextSnapshot snap, after;
            const char *chosen = app->complete.items[app->complete.selected];
            size_t clen = strlen(chosen);
            if (timui_borland_text_snapshot(file->text, &snap) ==
                    TIMUI_BORLAND_OK &&
                app->complete.word_start <= view->state.cursor &&
                view->state.cursor <= snap.length &&
                borland_sample_text_replace_span(
                    file->text, snap.revision, app->complete.word_start,
                    view->state.cursor, chosen, clen) == TIMUI_BORLAND_OK &&
                timui_borland_text_snapshot(file->text, &after) ==
                    TIMUI_BORLAND_OK) {
              TimuiBorlandEditorState cand = view->state;
              cand.cursor = cand.anchor = app->complete.word_start + clen;
              if (timui_borland_editor_reveal(&app->context, &after, &cand,
                                              &view->options, &view->state) ==
                      TIMUI_BORLAND_OK &&
                  view->epoch < UINT64_MAX &&
                  model.value.workspace.epoch < UINT64_MAX) {
                ++view->epoch;
                ++model.value.workspace.epoch;
                (void)timui_borland_workbench_editor_replace(app->workbench,
                                                             &model.value);
              }
            }
          }
        }
        app->complete.visible = false;
        timui_request_redraw(app->ui);
      } else {
        app->complete.visible = false;
        timui_request_redraw(app->ui);
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT ||
               (ev.kind == TIMUI_EVENT_MOUSE && ev.as.mouse.pressed)) {
      app->complete.visible = false;
      timui_request_redraw(app->ui);
    }
  }
}

static void sample_paint_outline_modal_(const SampleApp *app,
                                        TimuiCellBuffer *buffer,
                                        const TimuiBorlandWindowState *mw) {
  /* 6. Symbol Outline (AST) modal card selection highlight & signature info.
   */
  if (app->outline.visible && app->outline.count > 0 && mw->rect.h >= 10 &&
      mw->rect.w >= 36) {
    int sel_row = (int)app->outline.selected;
    int max_vis = mw->rect.h - 6;
    int scroll = 0;
    if (max_vis < 1)
      max_vis = 1;
    if (sel_row >= max_vis)
      scroll = sel_row - max_vis + 1;
    {
      int r;
      TimuiStyle row_st = {0x000000u, 0xaaaaaau, 0};
      TimuiStyle sel_st = {0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD};
      timui_draw_fill(buffer,
                      (TimuiRect){mw->rect.x + 2, mw->rect.y + 2,
                                  mw->rect.w - 4, mw->rect.h - 6},
                      row_st);
      for (r = 0; r < max_vis && (size_t)(scroll + r) < app->outline.count;
           ++r) {
        size_t idx = (size_t)(scroll + r);
        bool is_sel = (idx == app->outline.selected);
        TimuiStyle st = is_sel ? sel_st : row_st;
        char line_buf[128];
        int ry = mw->rect.y + 2 + r;
        int rx = mw->rect.x + 3;
        int rw = mw->rect.w - 6;
        int ln = snprintf(line_buf, sizeof line_buf, "%s L%-4zu %s",
                          is_sel ? ">" : " ", app->outline.lines[idx] + 1u,
                          app->outline.sigs[idx]);
        timui_draw_fill(buffer, (TimuiRect){rx, ry, rw, 1}, st);
        if (ln > 0) {
          size_t llen = (size_t)ln;
          if ((int)llen > rw)
            llen = (size_t)rw;
          timui_draw_text(buffer, rx, ry, (TimuiStr){line_buf, llen}, st);
        }
      }
    }
  }
}

static void sample_paint_intelligence_overlay_(SampleApp *app,
                                               SampleModel *model,
                                               TimuiCellBuffer *buffer) {
  /* 7. Debugger Breakpoint (●) & Active Execution Line (▶) in Editor Gutter,
   *    plus Floating Auto-Complete Popup (Ctrl-Space). */
  if ((app->run_supported || app->tty_session) && !app->modal &&
      model->value.workspace.window_count > 0) {
    SampleFile *file = NULL;
    TimuiBorlandWindowState *win = NULL;
    TimuiBorlandWorkbenchEditorView *view =
        sample_active_editor_view_(app, model, &file, &win);
    TimuiBorlandTextSnapshot snap;
    if (view && win && file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      if (app->dbg.breakpoint_count > 0 || app->dbg.active_line > 0) {
        int r, content_h = win->rect.h - 2;
        for (r = 0; r < content_h; ++r) {
          size_t phys_line = view->state.scroll_y + (size_t)r + 1u;
          int gy = win->rect.y + 1 + r;
          int gx = win->rect.x + 1;
          size_t b;
          if (gy <= win->rect.y || gy >= win->rect.y + win->rect.h - 1 ||
              gy >= buffer->h || gx + 2 >= buffer->w)
            continue;
          for (b = 0; b < app->dbg.breakpoint_count; ++b) {
            if (app->dbg.breakpoints[b] == phys_line) {
              TimuiCell *gc = timui_cells_get(buffer, gx, gy);
              TimuiStyle bp_st = {0xff5555u, gc ? gc->bg : 0x0000aau,
                                  TIMUI_ATTR_BOLD};
              timui_draw_text(buffer, gx, gy,
                              (TimuiStr){app->args.ascii ? "B" : "\342\227\217",
                                         app->args.ascii ? 1u : 3u},
                              bp_st);
              break;
            }
          }
          if (app->dbg.active_line == phys_line) {
            TimuiCell *gc = timui_cells_get(buffer, gx + 1, gy);
            TimuiStyle pc_st = {0xffff55u, gc ? gc->bg : 0x0000aau,
                                TIMUI_ATTR_BOLD};
            timui_draw_text(buffer, gx + 1, gy,
                            (TimuiStr){app->args.ascii ? ">" : "\342\226\266",
                                       app->args.ascii ? 1u : 3u},
                            pc_st);
          }
        }
      }
      if (app->complete.visible && app->complete.count > 0) {
        TimuiBorlandEditorPosition pos;
        if (timui_borland_editor_position(&app->context, &snap, &view->state,
                                          &view->options,
                                          &pos) == TIMUI_BORLAND_OK) {
          int cur_x = win->rect.x + 1 + 6 +
                      (int)(pos.cell_column > view->state.scroll_x
                                ? pos.cell_column - view->state.scroll_x
                                : 0);
          int cur_y = win->rect.y + 1 +
                      (int)(pos.physical_row > view->state.scroll_y
                                ? pos.physical_row - view->state.scroll_y
                                : 0);
          int vis_items =
              app->complete.count > 7u ? 7 : (int)app->complete.count;
          int pw = 34, ph = vis_items + 2;
          int px = cur_x;
          int py = cur_y + 1;
          int idx_scroll = 0;
          int r;
          TimuiStyle bdr_st = {0x000000u, 0xaaaaaau, 0};
          TimuiStyle row_st = {0x000000u, 0xaaaaaau, 0};
          TimuiStyle sel_st = {0x000000u, 0x00aaaau, TIMUI_ATTR_BOLD};
          TimuiStyle tag_st = {0x0000aau, 0xaaaaaau, 0};
          if (px + pw >= buffer->w - 1)
            px = buffer->w - pw - 2;
          if (px < 1)
            px = 1;
          if (py + ph >= buffer->h - 1)
            py = cur_y - ph;
          if (py < 1)
            py = 1;
          if ((int)app->complete.selected >= vis_items)
            idx_scroll = (int)app->complete.selected - vis_items + 1;
          sample_draw_box_(buffer, (TimuiRect){px, py, pw, ph},
                           &app->style.appearance.border_inactive, bdr_st,
                           &row_st, (TimuiStr){" Complete ", 10});
          for (r = 0;
               r < vis_items && (size_t)(idx_scroll + r) < app->complete.count;
               ++r) {
            size_t cidx = (size_t)(idx_scroll + r);
            bool is_sel = (cidx == app->complete.selected);
            TimuiStyle st = is_sel ? sel_st : row_st;
            int ry = py + 1 + r;
            size_t ilen = strlen(app->complete.items[cidx]);
            size_t dlen = strlen(app->complete.details[cidx]);
            if (is_sel)
              timui_draw_fill(buffer, (TimuiRect){px + 1, ry, pw - 2, 1}, st);
            if ((int)ilen > pw - 12)
              ilen = (size_t)(pw - 12);
            timui_draw_text(buffer, px + 2, ry,
                            (TimuiStr){app->complete.items[cidx], ilen}, st);
            if (dlen > 0 && (int)dlen < pw - 4)
              timui_draw_text(buffer, px + pw - 2 - (int)dlen, ry,
                              (TimuiStr){app->complete.details[cidx], dlen},
                              is_sel ? sel_st : tag_st);
          }
        }
      }
    }
  }
}
#endif
