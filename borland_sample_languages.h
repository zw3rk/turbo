/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Pluggable Language Profiles: Haskell, Chez Scheme, Prolog */
#ifndef TIMUI_BORLAND_SAMPLE_LANGUAGES_H
#define TIMUI_BORLAND_SAMPLE_LANGUAGES_H

#ifndef TIMUI_BORLAND_SYNTAX_DIRECTIVE
#define TIMUI_BORLAND_SYNTAX_DIRECTIVE TIMUI_BORLAND_SYNTAX_PREPROC
#endif

/* =========================================================================
 * 1. HASKELL PROFILE
 * ========================================================================= */

static const char *const sample_haskell_extensions_[] = {".hs", ".lhs", NULL};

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
  size_t count = 0, line_idx;
  int comment_depth = 0;
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  for (line_idx = 0; line_idx < snap->line_count && count < cap; ++line_idx) {
    size_t lstart = 0, lend = 0, ldend = 0;
    const char *line;
    size_t len;
    if (timui_borland_text_line(snap, line_idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    line = snap->bytes.ptr + lstart;
    len = lend - lstart;

    /* Track nested {- ... -} across line */
    size_t p = 0;
    while (p < len) {
      if (comment_depth == 0) {
        if (p + 1 < len && line[p] == '-' && line[p + 1] == '-')
          break;
        if (p + 1 < len && line[p] == '{' && line[p + 1] == '-') {
          comment_depth++;
          p += 2;
          continue;
        }
      } else {
        if (p + 1 < len && line[p] == '{' && line[p + 1] == '-') {
          comment_depth++;
          p += 2;
          continue;
        }
        if (p + 1 < len && line[p] == '-' && line[p + 1] == '}') {
          comment_depth--;
          p += 2;
          continue;
        }
      }
      p++;
    }

    if (comment_depth > 0 || len == 0 || line[0] == ' ' || line[0] == '\t' ||
        (len >= 2 && line[0] == '-' && line[1] == '-'))
      continue;

    /* Check data */
    if (len >= 5 && !memcmp(line, "data", 4) &&
        (line[4] == ' ' || line[4] == '\t')) {
      size_t d = 4;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && sample_haskell_is_ident_start_(line[d])) {
        size_t id_start = d;
        while (d < len && sample_haskell_is_ident_char_(line[d]))
          ++d;
        SampleSymbol *sym = &out[count++];
        size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                          ? (d - id_start)
                          : sizeof(sym->name) - 1;
        memcpy(sym->name, line + id_start, nlen);
        sym->name[nlen] = '\0';
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart + id_start;
        sym->kind = SAMPLE_SYM_STRUCT;
        continue;
      }
    }

    /* Check newtype */
    if (len >= 8 && !memcmp(line, "newtype", 7) &&
        (line[7] == ' ' || line[7] == '\t')) {
      size_t d = 7;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && sample_haskell_is_ident_start_(line[d])) {
        size_t id_start = d;
        while (d < len && sample_haskell_is_ident_char_(line[d]))
          ++d;
        SampleSymbol *sym = &out[count++];
        size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                          ? (d - id_start)
                          : sizeof(sym->name) - 1;
        memcpy(sym->name, line + id_start, nlen);
        sym->name[nlen] = '\0';
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart + id_start;
        sym->kind = SAMPLE_SYM_STRUCT;
        continue;
      }
    }

    /* Check type */
    if (len >= 5 && !memcmp(line, "type", 4) &&
        (line[4] == ' ' || line[4] == '\t')) {
      size_t d = 4;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && sample_haskell_is_ident_start_(line[d])) {
        size_t id_start = d;
        while (d < len && sample_haskell_is_ident_char_(line[d]))
          ++d;
        SampleSymbol *sym = &out[count++];
        size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                          ? (d - id_start)
                          : sizeof(sym->name) - 1;
        memcpy(sym->name, line + id_start, nlen);
        sym->name[nlen] = '\0';
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart + id_start;
        sym->kind = SAMPLE_SYM_TYPEDEF;
        continue;
      }
    }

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
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && sample_haskell_is_ident_start_(line[d])) {
        size_t id_start = d;
        while (d < len && sample_haskell_is_ident_char_(line[d]))
          ++d;
        SampleSymbol *sym = &out[count++];
        size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                          ? (d - id_start)
                          : sizeof(sym->name) - 1;
        memcpy(sym->name, line + id_start, nlen);
        sym->name[nlen] = '\0';
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart + id_start;
        sym->kind = SAMPLE_SYM_STRUCT;
        continue;
      }
    }

    /* Function or value binding at column 0 */
    if (sample_haskell_is_ident_start_(line[0])) {
      size_t id_end = 0;
      while (id_end < len && sample_haskell_is_ident_char_(line[id_end]))
        ++id_end;
      char name[64];
      size_t nlen = id_end < sizeof(name) - 1 ? id_end : sizeof(name) - 1;
      memcpy(name, line, nlen);
      name[nlen] = '\0';
      if (!strcmp(name, "module") || !strcmp(name, "import") ||
          !strcmp(name, "instance") || !strcmp(name, "default") ||
          !strcmp(name, "foreign"))
        continue;
      bool is_binding = false;
      size_t k;
      for (k = id_end; k < len; ++k) {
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
        if (count > 0 && !strcmp(out[count - 1].name, name))
          continue;
        SampleSymbol *sym = &out[count++];
        memcpy(sym->name, name, nlen + 1);
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart;
        sym->kind = SAMPLE_SYM_FUNCTION;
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
    sample_haskell_extensions_,
    sample_haskell_is_ident_start_,
    sample_haskell_is_ident_char_,
    timui_borland_syntax_haskell,
    sample_haskell_outline_parse_,
    sample_haskell_docs_,
    sizeof(sample_haskell_docs_) / sizeof(sample_haskell_docs_[0]),
    sample_haskell_keywords_,
    sizeof(sample_haskell_keywords_) / sizeof(sample_haskell_keywords_[0])};

/* =========================================================================
 * 2. CHEZ SCHEME PROFILE
 * ========================================================================= */

static const char *const sample_scheme_extensions_[] = {".ss", ".scm", ".sls",
                                                        NULL};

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

static bool sample_scheme_is_keyword_(const char *s, size_t len) {
  static const char *const kw[] = {"define",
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
  for (size_t i = 0; i < sizeof(kw) / sizeof(kw[0]); ++i) {
    if (strlen(kw[i]) == len && !memcmp(s, kw[i], len))
      return true;
  }
  return false;
}

static size_t sample_syntax_scheme_lex_(const TimuiBorlandTextSnapshot *s,
                                        TimuiBorlandDecoration *spans) {
  size_t off = 0, count = 0;
  while (off < s->length) {
    size_t begin = off;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    unsigned char c = (unsigned char)s->bytes.ptr[off];

    if (c == ';') {
      off++;
      while (off < s->length && s->bytes.ptr[off] != '\r' &&
             s->bytes.ptr[off] != '\n')
        off++;
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '#' && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '|') {
      size_t depth = 1;
      off += 2;
      while (off < s->length && depth > 0) {
        if (off + 1 < s->length && s->bytes.ptr[off] == '#' &&
            s->bytes.ptr[off + 1] == '|') {
          depth++;
          off += 2;
        } else if (off + 1 < s->length && s->bytes.ptr[off] == '|' &&
                   s->bytes.ptr[off + 1] == '#') {
          depth--;
          off += 2;
        } else {
          off++;
        }
      }
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"') {
      off++;
      while (off < s->length) {
        if (s->bytes.ptr[off] == '\\' && off + 1 < s->length) {
          off += 2;
        } else if (s->bytes.ptr[off] == '"') {
          off++;
          break;
        } else if (s->bytes.ptr[off] == '\n' || s->bytes.ptr[off] == '\r') {
          break;
        } else {
          off++;
        }
      }
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else if (c == '#' && off + 1 < s->length &&
               (s->bytes.ptr[off + 1] == 't' || s->bytes.ptr[off + 1] == 'f' ||
                s->bytes.ptr[off + 1] == 'T' || s->bytes.ptr[off + 1] == 'F')) {
      off += 2;
      while (off < s->length && sample_scheme_is_ident_char_(s->bytes.ptr[off]))
        off++;
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if (c == '#' && off + 1 < s->length &&
               (s->bytes.ptr[off + 1] == 'b' || s->bytes.ptr[off + 1] == 'o' ||
                s->bytes.ptr[off + 1] == 'd' || s->bytes.ptr[off + 1] == 'x' ||
                s->bytes.ptr[off + 1] == 'B' || s->bytes.ptr[off + 1] == 'O' ||
                s->bytes.ptr[off + 1] == 'D' || s->bytes.ptr[off + 1] == 'X')) {
      off += 2;
      while (off < s->length && sample_scheme_is_ident_char_(s->bytes.ptr[off]))
        off++;
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if ((c >= '0' && c <= '9') ||
               ((c == '+' || c == '-') && off + 1 < s->length &&
                s->bytes.ptr[off + 1] >= '0' && s->bytes.ptr[off + 1] <= '9')) {
      off++;
      while (off < s->length &&
             ((s->bytes.ptr[off] >= '0' && s->bytes.ptr[off] <= '9') ||
              s->bytes.ptr[off] == '.' || s->bytes.ptr[off] == '/' ||
              s->bytes.ptr[off] == 'e' || s->bytes.ptr[off] == 'E' ||
              s->bytes.ptr[off] == '+' || s->bytes.ptr[off] == '-' ||
              s->bytes.ptr[off] == 'x' || s->bytes.ptr[off] == 'X' ||
              (s->bytes.ptr[off] >= 'a' && s->bytes.ptr[off] <= 'f') ||
              (s->bytes.ptr[off] >= 'A' && s->bytes.ptr[off] <= 'F')))
        off++;
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if (c == '+' || c == '-') {
      off++;
      while (off < s->length &&
             (sample_scheme_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      if (sample_scheme_is_keyword_(s->bytes.ptr + begin, off - begin))
        role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    } else if (sample_scheme_is_ident_start_((char)c) || c >= 128) {
      off++;
      while (off < s->length &&
             (sample_scheme_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      if (sample_scheme_is_keyword_(s->bytes.ptr + begin, off - begin))
        role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    } else {
      if (c >= 128) {
        uint32_t cp = 0;
        int n = timui_utf8_decode(s->bytes.ptr + off, s->length - off, &cp);
        off += (n > 0 ? (size_t)n : 1);
      } else {
        off++;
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
      count++;
    }
  }
  return count;
}

static TimuiBorlandResult sample_syntax_scheme_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  if (!snap || !scratch || !out_spans || !out_count)
    return TIMUI_BORLAND_INVALID_ARGUMENT;
  if (snap->length == 0 || !snap->bytes.ptr) {
    *out_spans = NULL;
    *out_count = 0;
    return TIMUI_BORLAND_OK;
  }
  size_t count = sample_syntax_scheme_lex_(snap, NULL);
  TimuiBorlandDecoration *spans = NULL;
  if (count > 0) {
    spans = (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
        scratch, count * sizeof(*spans), sizeof(uint64_t));
    if (!spans)
      return TIMUI_BORLAND_LIMIT;
    sample_syntax_scheme_lex_(snap, spans);
  }
  *out_spans = spans;
  *out_count = count;
  return TIMUI_BORLAND_OK;
}

static size_t sample_scheme_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0, line_idx;
  int comment_depth = 0;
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

    /* Update #| ... |# comment depth */
    while (p < len) {
      if (comment_depth == 0) {
        if (line[p] == ';')
          break;
        if (p + 1 < len && line[p] == '#' && line[p + 1] == '|') {
          comment_depth++;
          p += 2;
          continue;
        }
      } else {
        if (p + 1 < len && line[p] == '#' && line[p + 1] == '|') {
          comment_depth++;
          p += 2;
          continue;
        }
        if (p + 1 < len && line[p] == '|' && line[p + 1] == '#') {
          comment_depth--;
          p += 2;
          continue;
        }
      }
      p++;
    }

    if (comment_depth > 0)
      continue;

    p = 0;
    while (p < len && (line[p] == ' ' || line[p] == '\t'))
      ++p;
    if (p >= len || line[p] != '(')
      continue;

    size_t d = p + 1;
    while (d < len && (line[d] == ' ' || line[d] == '\t'))
      ++d;

    /* (define-syntax name ...) */
    if (d + 13 <= len && !memcmp(line + d, "define-syntax", 13) &&
        (d + 13 == len || line[d + 13] == ' ' || line[d + 13] == '\t')) {
      d += 13;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && (sample_scheme_is_ident_start_(line[d]) ||
                      (unsigned char)line[d] >= 128)) {
        size_t id_start = d;
        while (d < len && (sample_scheme_is_ident_char_(line[d]) ||
                           (unsigned char)line[d] >= 128))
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
        continue;
      }
    }

    /* (define-record-type name ...) */
    if (d + 18 <= len && !memcmp(line + d, "define-record-type", 18) &&
        (d + 18 == len || line[d + 18] == ' ' || line[d + 18] == '\t')) {
      d += 18;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && line[d] == '(') {
        ++d;
        while (d < len && (line[d] == ' ' || line[d] == '\t'))
          ++d;
      }
      if (d < len && (sample_scheme_is_ident_start_(line[d]) ||
                      (unsigned char)line[d] >= 128)) {
        size_t id_start = d;
        while (d < len && (sample_scheme_is_ident_char_(line[d]) ||
                           (unsigned char)line[d] >= 128))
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
        sym->kind = SAMPLE_SYM_STRUCT;
        continue;
      }
    }

    /* (define (name ...) ...) or (define name ...) */
    if (d + 6 <= len && !memcmp(line + d, "define", 6) &&
        (d + 6 == len || line[d + 6] == ' ' || line[d + 6] == '\t')) {
      d += 6;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d < len && line[d] == '(') {
        ++d;
        while (d < len && (line[d] == ' ' || line[d] == '\t'))
          ++d;
      }
      if (d < len && (sample_scheme_is_ident_start_(line[d]) ||
                      (unsigned char)line[d] >= 128)) {
        size_t id_start = d;
        while (d < len && (sample_scheme_is_ident_char_(line[d]) ||
                           (unsigned char)line[d] >= 128))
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
        sym->kind = SAMPLE_SYM_FUNCTION;
        continue;
      }
    }

    /* (library (name ...) ...) */
    if (d + 7 <= len && !memcmp(line + d, "library", 7) &&
        (d + 7 == len || line[d + 7] == ' ' || line[d + 7] == '\t')) {
      d += 7;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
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
        sym->kind = SAMPLE_SYM_HEADER;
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

static const SampleLanguageProfile sample_language_scheme_ = {
    "Scheme",
    "scheme",
    "scheme-langserver",
    sample_scheme_extensions_,
    sample_scheme_is_ident_start_,
    sample_scheme_is_ident_char_,
    sample_syntax_scheme_,
    sample_scheme_outline_parse_,
    sample_scheme_docs_,
    sizeof(sample_scheme_docs_) / sizeof(sample_scheme_docs_[0]),
    sample_scheme_keywords_,
    sizeof(sample_scheme_keywords_) / sizeof(sample_scheme_keywords_[0])};

/* =========================================================================
 * 3. PROLOG PROFILE
 * ========================================================================= */

static const char *const sample_prolog_extensions_[] = {".pl", ".pro", NULL};

static bool sample_prolog_is_ident_start_(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool sample_prolog_is_ident_char_(char c) {
  return sample_prolog_is_ident_start_(c) || (c >= '0' && c <= '9');
}

static bool sample_prolog_is_keyword_(const char *s, size_t len) {
  static const char *const kw[] = {
      "module",  "use_module", "dynamic", "discontiguous", "multifile",
      "is",      "mod",        "div",     "rem",           "true",
      "fail",    "false",      "halt",    "repeat",        "findall",
      "bagof",   "setof",      "maplist", "member",        "append",
      "length",  "write",      "writeln", "format",        "nl",
      "consult", "trace",      "spy",     "nospy"};
  for (size_t i = 0; i < sizeof(kw) / sizeof(kw[0]); ++i) {
    if (strlen(kw[i]) == len && !memcmp(s, kw[i], len))
      return true;
  }
  return false;
}

static size_t sample_syntax_prolog_lex_(const TimuiBorlandTextSnapshot *s,
                                        TimuiBorlandDecoration *spans) {
  size_t off = 0, count = 0;
  while (off < s->length) {
    size_t begin = off;
    TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
    unsigned char c = (unsigned char)s->bytes.ptr[off];

    if (c == '%') {
      off++;
      while (off < s->length && s->bytes.ptr[off] != '\r' &&
             s->bytes.ptr[off] != '\n')
        off++;
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '/' && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '*') {
      off += 2;
      while (off < s->length) {
        if (off + 1 < s->length && s->bytes.ptr[off] == '*' &&
            s->bytes.ptr[off + 1] == '/') {
          off += 2;
          break;
        }
        off++;
      }
      role = TIMUI_BORLAND_SYNTAX_COMMENT;
    } else if (c == '"' || c == '\'') {
      unsigned char quote = c;
      off++;
      while (off < s->length) {
        if (s->bytes.ptr[off] == '\\' && off + 1 < s->length) {
          off += 2;
        } else if ((unsigned char)s->bytes.ptr[off] == quote) {
          off++;
          break;
        } else if (s->bytes.ptr[off] == '\n' || s->bytes.ptr[off] == '\r') {
          break;
        } else {
          off++;
        }
      }
      role = TIMUI_BORLAND_SYNTAX_STRING;
    } else if ((c == ':' || c == '?') && off + 1 < s->length &&
               s->bytes.ptr[off + 1] == '-') {
      off += 2;
      role = TIMUI_BORLAND_SYNTAX_DIRECTIVE;
    } else if (c >= '0' && c <= '9') {
      off++;
      while (off < s->length) {
        if (s->bytes.ptr[off] >= '0' && s->bytes.ptr[off] <= '9') {
          off++;
        } else if (s->bytes.ptr[off] == '.' && off + 1 < s->length &&
                   s->bytes.ptr[off + 1] >= '0' &&
                   s->bytes.ptr[off + 1] <= '9') {
          off += 2;
        } else {
          break;
        }
      }
      role = TIMUI_BORLAND_SYNTAX_NUMBER;
    } else if ((c >= 'A' && c <= 'Z') || c == '_') {
      off++;
      while (off < s->length &&
             (sample_prolog_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      role = TIMUI_BORLAND_SYNTAX_TYPE;
    } else if (c >= 'a' && c <= 'z') {
      off++;
      while (off < s->length &&
             (sample_prolog_is_ident_char_(s->bytes.ptr[off]) ||
              (unsigned char)s->bytes.ptr[off] >= 128))
        off++;
      if (sample_prolog_is_keyword_(s->bytes.ptr + begin, off - begin))
        role = TIMUI_BORLAND_SYNTAX_KEYWORD;
    } else {
      if (c >= 128) {
        uint32_t cp = 0;
        int n = timui_utf8_decode(s->bytes.ptr + off, s->length - off, &cp);
        off += (n > 0 ? (size_t)n : 1);
      } else {
        off++;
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
      count++;
    }
  }
  return count;
}

static TimuiBorlandResult sample_syntax_prolog_(
    const TimuiBorlandContext *ctx, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans,
    size_t *out_count) {
  (void)ctx;
  if (!snap || !scratch || !out_spans || !out_count)
    return TIMUI_BORLAND_INVALID_ARGUMENT;
  if (snap->length == 0 || !snap->bytes.ptr) {
    *out_spans = NULL;
    *out_count = 0;
    return TIMUI_BORLAND_OK;
  }
  size_t count = sample_syntax_prolog_lex_(snap, NULL);
  TimuiBorlandDecoration *spans = NULL;
  if (count > 0) {
    spans = (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
        scratch, count * sizeof(*spans), sizeof(uint64_t));
    if (!spans)
      return TIMUI_BORLAND_LIMIT;
    sample_syntax_prolog_lex_(snap, spans);
  }
  *out_spans = spans;
  *out_count = count;
  return TIMUI_BORLAND_OK;
}

static size_t sample_prolog_outline_parse_(const TimuiBorlandTextSnapshot *snap,
                                           SampleSymbol *out, size_t cap) {
  size_t count = 0, line_idx;
  bool in_block_comment = false;
  if (!snap || !snap->bytes.ptr || !out || !cap)
    return 0;
  for (line_idx = 0; line_idx < snap->line_count && count < cap; ++line_idx) {
    size_t lstart = 0, lend = 0, ldend = 0;
    const char *line;
    size_t len;
    if (timui_borland_text_line(snap, line_idx, &lstart, &lend, &ldend) !=
        TIMUI_BORLAND_OK)
      continue;
    line = snap->bytes.ptr + lstart;
    len = lend - lstart;

    /* Update block comment state */
    size_t p = 0;
    while (p < len) {
      if (!in_block_comment) {
        if (line[p] == '%')
          break;
        if (p + 1 < len && line[p] == '/' && line[p + 1] == '*') {
          in_block_comment = true;
          p += 2;
          continue;
        }
      } else {
        if (p + 1 < len && line[p] == '*' && line[p + 1] == '/') {
          in_block_comment = false;
          p += 2;
          continue;
        }
      }
      p++;
    }

    if (in_block_comment || len == 0 || line[0] == ' ' || line[0] == '\t' ||
        line[0] == '%')
      continue;

    /* Check :- module(name, ...) */
    if (len >= 2 && line[0] == ':' && line[1] == '-') {
      size_t d = 2;
      while (d < len && (line[d] == ' ' || line[d] == '\t'))
        ++d;
      if (d + 6 <= len && !memcmp(line + d, "module", 6) &&
          (d + 6 == len || line[d + 6] == ' ' || line[d + 6] == '\t' ||
           line[d + 6] == '(')) {
        d += 6;
        while (d < len && (line[d] == ' ' || line[d] == '\t'))
          ++d;
        if (d < len && line[d] == '(') {
          ++d;
          while (d < len && (line[d] == ' ' || line[d] == '\t'))
            ++d;
          size_t id_start = d;
          if (d < len && line[d] == '\'') {
            ++d;
            id_start = d;
            while (d < len && line[d] != '\'')
              ++d;
          } else {
            while (d < len && sample_prolog_is_ident_char_(line[d]))
              ++d;
          }
          if (d > id_start) {
            SampleSymbol *sym = &out[count++];
            size_t nlen = (d - id_start) < sizeof(sym->name) - 1
                              ? (d - id_start)
                              : sizeof(sym->name) - 1;
            memcpy(sym->name, line + id_start, nlen);
            sym->name[nlen] = '\0';
            sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature),
                                       line, len);
            sym->line = line_idx;
            sym->byte_offset = lstart + id_start;
            sym->kind = SAMPLE_SYM_HEADER;
            continue;
          }
        }
      }
      continue;
    }

    /* Top-level predicate clause at column 0 */
    if (line[0] >= 'a' && line[0] <= 'z') {
      size_t d = 0;
      while (d < len && sample_prolog_is_ident_char_(line[d]))
        ++d;
      size_t k = d;
      while (k < len && (line[k] == ' ' || line[k] == '\t'))
        ++k;
      if (k < len && (line[k] == '(' || line[k] == '.' ||
                      (k + 1 < len && line[k] == ':' && line[k + 1] == '-'))) {
        char name[64];
        size_t nlen = d < sizeof(name) - 1 ? d : sizeof(name) - 1;
        memcpy(name, line, nlen);
        name[nlen] = '\0';
        if (!strcmp(name, "use_module") || !strcmp(name, "dynamic") ||
            !strcmp(name, "multifile") || !strcmp(name, "discontiguous"))
          continue;
        /* Deduplicate consecutive clauses of same predicate name */
        if (count > 0 && !strcmp(out[count - 1].name, name))
          continue;
        SampleSymbol *sym = &out[count++];
        memcpy(sym->name, name, nlen + 1);
        sample_intel_copy_trimmed_(sym->signature, sizeof(sym->signature), line,
                                   len);
        sym->line = line_idx;
        sym->byte_offset = lstart;
        sym->kind = SAMPLE_SYM_FUNCTION;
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

static const char *const sample_prolog_keywords_[] = {
    "module", "use_module", "dynamic", "discontiguous", "multifile", "is",
    "mod",    "div",        "rem",     "true",          "fail",      "false",
    "halt",   "repeat",     "findall", "bagof",         "setof",     "maplist",
    "member", "append",     "length",  "write",         "writeln",   "format",
    "nl",     "consult",    "trace",   "spy",           "nospy"};

static const SampleLanguageProfile sample_language_prolog_ = {
    "Prolog",
    "prolog",
    "swipl",
    sample_prolog_extensions_,
    sample_prolog_is_ident_start_,
    sample_prolog_is_ident_char_,
    sample_syntax_prolog_,
    sample_prolog_outline_parse_,
    sample_prolog_docs_,
    sizeof(sample_prolog_docs_) / sizeof(sample_prolog_docs_[0]),
    sample_prolog_keywords_,
    sizeof(sample_prolog_keywords_) / sizeof(sample_prolog_keywords_[0])};

/* =========================================================================
 * 4. LANGUAGE RESOLVER
 * ========================================================================= */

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
sample_language_for_path_(const char *path, bool turbo) {
  if (turbo) {
    if (path) {
      if (sample_language_matches_path_(&sample_language_scheme_, path))
        return &sample_language_scheme_;
      if (sample_language_matches_path_(&sample_language_prolog_, path))
        return &sample_language_prolog_;
    }
    return &sample_language_c11_;
  }
  if (path) {
    if (sample_language_matches_path_(&sample_language_c11_, path))
      return &sample_language_c11_;
    if (sample_language_matches_path_(&sample_language_haskell_, path))
      return &sample_language_haskell_;
    if (sample_language_matches_path_(&sample_language_scheme_, path))
      return &sample_language_scheme_;
    if (sample_language_matches_path_(&sample_language_prolog_, path))
      return &sample_language_prolog_;
  }
  return NULL;
}

#endif /* TIMUI_BORLAND_SAMPLE_LANGUAGES_H */
