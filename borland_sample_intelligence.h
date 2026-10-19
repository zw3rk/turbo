/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
 * Modern IDE extensions: Structural AST/Outline, LSP (completions/hover/
 * definitions), and Debugger (breakpoints, stepping, frame inspect). */
#ifndef TIMUI_BORLAND_SAMPLE_INTELLIGENCE_H
#define TIMUI_BORLAND_SAMPLE_INTELLIGENCE_H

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

static size_t sample_intel_word_at_lang_(const SampleLanguageProfile *lang,
                                         const TimuiBorlandTextSnapshot *snap,
                                         size_t cursor, bool prefix_only,
                                         char *out_word, size_t cap,
                                         size_t *out_start, size_t *out_end) {
  size_t s, e;
  bool (*is_id_char)(char) =
      lang ? lang->is_ident_char : sample_intel_is_ident_char_;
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

static void sample_complete_push_(const char *cand, size_t cand_len,
                                  const char *prefix, size_t prefix_len,
                                  bool allow_exact, const char *detail,
                                  char items[][64], char details[][64],
                                  size_t *count, size_t max_items) {
  size_t j;
  if (!cand || !cand_len || cand_len >= 60u || *count >= max_items)
    return;
  if (prefix_len > 0) {
    if (cand_len < prefix_len || (!allow_exact && cand_len == prefix_len) ||
        memcmp(cand, prefix, prefix_len) != 0)
      return;
  }
  for (j = 0; j < *count; ++j)
    if (strlen(items[j]) == cand_len && !memcmp(items[j], cand, cand_len))
      return;
  memcpy(items[*count], cand, cand_len);
  items[*count][cand_len] = '\0';
  if (details)
    (void)snprintf(details[*count], 64, "%s", detail ? detail : "");
  ++(*count);
}

/* Build completion candidates matching `prefix` from:
 * 1. AST symbols from outline parser
 * 2. Buffer words
 * 3. Built-in language documentation (lang->builtin_docs)
 * 4. Language keywords (lang->keywords) */
static size_t sample_complete_collect_lang_(
    const SampleApp *app, const SampleLanguageProfile *lang,
    const TimuiBorlandTextSnapshot *snap, const char *prefix, size_t prefix_len,
    char items[][64], char details[][64], size_t max_items) {
  size_t count = 0, i;
  SampleSymbol syms[32];
  size_t sym_count;
  size_t (*parse_outline)(const TimuiBorlandTextSnapshot *, SampleSymbol *,
                          size_t) = lang ? lang->parse_outline : NULL;
  bool (*is_id_start)(char) =
      lang ? lang->is_ident_start : sample_intel_is_ident_start_;
  bool (*is_id_char)(char) =
      lang ? lang->is_ident_char : sample_intel_is_ident_char_;
  const SampleStdDoc *builtin_docs = lang ? lang->builtin_docs : NULL;
  size_t builtin_doc_count = lang ? lang->builtin_doc_count : 0;
  const char *const *keywords = lang ? lang->keywords : NULL;
  size_t keyword_count = lang ? lang->keyword_count : 0;

  if (!items || !max_items)
    return 0;

  /* 1. Document symbols */
  if (parse_outline && snap) {
    sym_count = parse_outline(snap, syms, 32);
    for (i = 0; i < sym_count && count < max_items; ++i) {
      char detail[64];
      (void)snprintf(detail, sizeof detail, "[%s] L%zu",
                     sample_symbol_kind_tag_(syms[i].kind), syms[i].line + 1u);
      sample_complete_push_(syms[i].name, strlen(syms[i].name), prefix,
                            prefix_len, false, detail, items, details, &count,
                            max_items);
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
        sample_complete_push_(snap->bytes.ptr + start, pos - start, prefix,
                              prefix_len, false, "[ident]", items, details,
                              &count, max_items);
      } else {
        ++pos;
      }
    }
  }

  /* 3. Builtin docs */
  if (builtin_docs) {
    for (i = 0; i < builtin_doc_count && count < max_items; ++i) {
      const char *name = builtin_docs[i].name;
      if (name)
        sample_complete_push_(name, strlen(name), prefix, prefix_len, false,
                              "[stdlib]", items, details, &count, max_items);
    }
  }

  /* 4. Keywords */
  if (keywords) {
    for (i = 0; i < keyword_count && count < max_items; ++i) {
      const char *kw = keywords[i];
      if (kw)
        sample_complete_push_(kw, strlen(kw), prefix, prefix_len, false, "[kw]",
                              items, details, &count, max_items);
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

static bool sample_parse_diag_line_(const char *line, size_t len,
                                    size_t *out_line1, bool *out_is_err,
                                    const char **out_msg, size_t *out_msg_len) {
  const char *err_tag = NULL;
  bool is_err = false;
  size_t i;
  for (i = 0; i + 8 < len; ++i) {
    if (!memcmp(line + i, ": error:", 8) ||
        (i + 14 <= len && !memcmp(line + i, ": fatal error:", 14))) {
      err_tag = line + i;
      is_err = true;
      break;
    }
    if (i + 10 <= len && !memcmp(line + i, ": warning:", 10)) {
      err_tag = line + i;
      is_err = false;
      break;
    }
  }
  if (!err_tag)
    return false;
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
      if (diag_line >= 1) {
        if (out_line1)
          *out_line1 = diag_line;
        if (out_is_err)
          *out_is_err = is_err;
        if (out_msg)
          *out_msg = err_tag + 2;
        if (out_msg_len)
          *out_msg_len = (size_t)(line + len - (err_tag + 2));
        return true;
      }
    }
  }
  return false;
}

static bool sample_find_diag_in_src_(const char *src, size_t src_len,
                                     size_t query_line1, size_t *out_line1,
                                     bool *out_is_err, char *out_buf,
                                     size_t cap) {
  size_t pos = 0, used = 0;
  bool found = false;
  if (out_buf && cap > 0)
    out_buf[0] = '\0';
  while (pos < src_len) {
    size_t len = 0, dline = 0, mlen = 0;
    size_t next_pos = sample_line_span_(src, src_len, pos, &len);
    bool is_err = false;
    const char *msg = NULL;
    if (sample_parse_diag_line_(src + pos, len, &dline, &is_err, &msg, &mlen) &&
        (query_line1 == 0 || dline == query_line1)) {
      if (!found) {
        found = true;
        if (out_line1)
          *out_line1 = dline;
        if (out_is_err)
          *out_is_err = is_err;
        if (out_buf && cap > 0 && msg) {
          int n = snprintf(out_buf, cap, "L%zu: %.*s", dline, (int)mlen, msg);
          if (n > 0)
            used = (size_t)n < cap ? (size_t)n : cap - 1u;
        }
        if (query_line1 == 0)
          return true;
      } else {
        if (is_err && out_is_err)
          *out_is_err = true;
        if (out_buf && cap > used + 4u && msg) {
          int n =
              snprintf(out_buf + used, cap - used, " | %.*s", (int)mlen, msg);
          if (n > 0)
            used = used + (size_t)n < cap ? used + (size_t)n : cap - 1u;
        }
      }
    }
    pos = next_pos;
  }
  return found;
}

static bool sample_find_diag_for_line_(const SampleApp *app, size_t query_line1,
                                       bool *out_is_err, char *out_buf,
                                       size_t cap) {
  if (!app)
    return false;
  if (app->lsp_diag_len > 0 &&
      sample_find_diag_in_src_(app->lsp_diag_text, app->lsp_diag_len,
                               query_line1, NULL, out_is_err, out_buf, cap))
    return true;
  if (app->tool_len > 0 &&
      sample_find_diag_in_src_(app->tool_text, app->tool_len, query_line1, NULL,
                               out_is_err, out_buf, cap))
    return true;
  return false;
}

static bool sample_cursor_line_diag_(SampleApp *app, char *out_buf, size_t cap,
                                     bool *out_is_err) {
  SampleModel model;
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view;
  TimuiBorlandTextSnapshot snap;
  TimuiBorlandEditorPosition pos;
  if (!app || app->modal || (!app->run_supported && !app->tty_session) ||
      (!app->lsp_diag_len && !app->tool_len) || !app->workbench ||
      !sample_model_(app, &model))
    return false;
  view = sample_active_editor_view_(app, &model, &file, NULL);
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK ||
      timui_borland_editor_position(&app->context, &snap, &view->state,
                                    &view->options, &pos) != TIMUI_BORLAND_OK)
    return false;
  return sample_find_diag_for_line_(app, pos.physical_row + 1u, out_is_err,
                                    out_buf, cap);
}

static size_t sample_parse_diag_source_(const char *src, size_t src_len,
                                        const TimuiBorlandTextSnapshot *snap,
                                        TimuiBorlandDecoration *temp,
                                        size_t count, size_t cap) {
  size_t pos = 0;
  while (pos < src_len && count < cap) {
    size_t len = 0, diag_line = 0;
    size_t next_pos = sample_line_span_(src, src_len, pos, &len);
    if (sample_parse_diag_line_(src + pos, len, &diag_line, NULL, NULL, NULL) &&
        diag_line >= 1 && diag_line <= snap->line_count) {
      size_t ls = 0, le = 0, lde = 0;
      if (timui_borland_text_line(snap, diag_line - 1u, &ls, &le, &lde) ==
              TIMUI_BORLAND_OK &&
          le > ls) {
        temp[count++] =
            (TimuiBorlandDecoration){snap->document_id,
                                     snap->generation,
                                     snap->revision,
                                     ls,
                                     le,
                                     TIMUI_BORLAND_DECORATION_DIAGNOSTIC,
                                     TIMUI_BORLAND_SYNTAX_PLAIN,
                                     TIMUI_ATTR_UNDERLINE | TIMUI_ATTR_BOLD};
      }
    }
    pos = next_pos;
  }
  return count;
}

/* Parse compiler and live LSP diagnostic lines (`file:line:col:
 * error|warning:`) from `tool_text` and `lsp_diag_text` and append
 * `TIMUI_BORLAND_DECORATION_DIAGNOSTIC` spans for matching lines in `snap`. */
static size_t
sample_diagnostics_decorations_(const SampleApp *app, const SampleFile *file,
                                const TimuiBorlandTextSnapshot *snap,
                                TimuiBorlandScratch *scratch,
                                const TimuiBorlandDecoration **out_spans) {
  TimuiBorlandDecoration temp[32];
  size_t count = 0;
  if (out_spans)
    *out_spans = NULL;
  if (!app || !file || !snap || !scratch ||
      (!app->tool_len && !app->lsp_diag_len))
    return 0;
  if (app->tool_len > 0)
    count = sample_parse_diag_source_(app->tool_text, app->tool_len, snap, temp,
                                      count, 32);
  if (app->lsp_diag_len > 0)
    count = sample_parse_diag_source_(app->lsp_diag_text, app->lsp_diag_len,
                                      snap, temp, count, 32);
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

static void sample_lsp_poll_(SampleApp *app) {
  if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
    TurboCResult poll_res = turbo_c_job_poll(&app->lsp_job, timui_now_ms());
    if (poll_res == TURBO_C_IO_ERROR && !app->lsp_diag_mode) {
      sample_msg_and_log_(app, "LSP poll: I/O failure", true);
    }
    if (app->lsp_job.state == TURBO_C_JOB_DONE) {
      if (app->lsp_diag_mode) {
        app->lsp_diag_mode = false;
        app->lsp_diag_len = borland_sample_printable(
            app->lsp_job.output, app->lsp_job.output_len, app->lsp_diag_text,
            sizeof(app->lsp_diag_text));
        while (app->lsp_diag_len > 0 &&
               (app->lsp_diag_text[app->lsp_diag_len - 1] == '\n' ||
                app->lsp_diag_text[app->lsp_diag_len - 1] == '\r' ||
                app->lsp_diag_text[app->lsp_diag_len - 1] == ' '))
          app->lsp_diag_text[--app->lsp_diag_len] = '\0';
      } else if (app->lsp_job.output_len > 0) {
        if (app->lsp_job.output_len > 4 &&
            !memcmp(app->lsp_job.output, "FIX:", 4)) {
          const char *raw = app->lsp_job.output + 4;
          size_t rlen = app->lsp_job.output_len - 4, p = 0;
          size_t sb = 0, eb = 0;
          while (p < rlen && raw[p] >= '0' && raw[p] <= '9')
            sb = sb * 10u + (size_t)(raw[p++] - '0');
          if (p < rlen && raw[p] == ':') {
            ++p;
            while (p < rlen && raw[p] >= '0' && raw[p] <= '9')
              eb = eb * 10u + (size_t)(raw[p++] - '0');
            if (p < rlen && raw[p] == ':') {
              ++p;
              size_t tstart = p;
              while (p < rlen && raw[p] != '\n')
                ++p;
              size_t tlen = p - tstart;
              if (p < rlen && raw[p] == '\n')
                ++p;
              const char *nt = raw + p;
              size_t nt_len = rlen - p;
              SampleModel model;
              SampleFile *file = NULL;
              TimuiBorlandWorkbenchEditorView *view = NULL;
              if (sample_model_(app, &model) &&
                  (view = sample_active_editor_view_(app, &model, &file,
                                                     NULL)) != NULL &&
                  file && file->text && !view->options.read_only) {
                TimuiBorlandTextSnapshot snap, after;
                if (timui_borland_text_snapshot(file->text, &snap) ==
                        TIMUI_BORLAND_OK &&
                    sb <= eb && eb <= snap.length &&
                    borland_sample_text_replace_span(file->text, snap.revision,
                                                     sb, eb, nt, nt_len) ==
                        TIMUI_BORLAND_OK &&
                    timui_borland_text_snapshot(file->text, &after) ==
                        TIMUI_BORLAND_OK) {
                  TimuiBorlandEditorState cand = view->state;
                  cand.cursor = cand.anchor = sb + nt_len;
                  if (timui_borland_editor_reveal(
                          &app->context, &after, &cand, &view->options,
                          &view->state) == TIMUI_BORLAND_OK &&
                      view->epoch < UINT64_MAX &&
                      model.value.workspace.epoch < UINT64_MAX) {
                    ++view->epoch;
                    ++model.value.workspace.epoch;
                    (void)timui_borland_workbench_editor_replace(app->workbench,
                                                                 &model.value);
                  }
                  app->lsp_diag_len = 0;
                  app->lsp_diag_text[0] = '\0';
                  app->lsp_diag_rev = 0;
                  app->lsp_diag_due_ms = 0;
                  char msg[192];
                  (void)snprintf(msg, sizeof msg, "LSP: %.*s", (int)tlen,
                                 raw + tstart);
                  sample_msg_and_log_(app, msg, false);
                }
              }
            }
          }
        } else {
          char clean[512];
          size_t clen = borland_sample_printable(app->lsp_job.output,
                                                 app->lsp_job.output_len, clean,
                                                 sizeof clean);
          while (clen > 0 &&
                 (clean[clen - 1] == '\n' || clean[clen - 1] == '\r' ||
                  clean[clen - 1] == ' '))
            clean[--clen] = '\0';
          if (clen > 0) {
            if (!strncmp(clean, "DEF:", 4)) {
              char msg[256];
              (void)snprintf(msg, sizeof msg, "LSP definition: %s", clean + 4);
              sample_msg_and_log_(app, msg, false);
            } else {
              char first_line[160];
              size_t fl = 0;
              while (fl < clen && fl + 1 < sizeof(first_line) &&
                     clean[fl] != '\n')
                ++fl;
              memcpy(first_line, clean, fl);
              first_line[fl] = '\0';
              if (first_line[0])
                sample_message_(app, first_line, false);
              sample_log_message_(app, clean);
            }
          }
        }
      }
      if (turbo_c_job_release(&app->lsp_job) != TURBO_C_OK)
        return;
      timui_request_redraw(app->ui);
    }
    return;
  }
  if (app->tty_session && !app->args.demo && app->file_count > 0 &&
      app->files[0].text) {
    TimuiBorlandTextSnapshot snap;
    if (timui_borland_text_snapshot(app->files[0].text, &snap) ==
        TIMUI_BORLAND_OK) {
      uint64_t rev_tag = snap.revision + 1u;
      uint64_t now = timui_now_ms();
      if (app->lsp_diag_rev != rev_tag) {
        if (app->lsp_diag_pending_rev != rev_tag) {
          app->lsp_diag_pending_rev = rev_tag;
          app->lsp_diag_due_ms = (app->lsp_diag_rev == 0) ? now : (now + 500u);
        }
        if (now >= app->lsp_diag_due_ms) {
          const SampleLanguageProfile *lang =
              sample_app_language_(app, app->files[0].path);
          app->lsp_diag_rev = rev_tag;
          if (lang && lang->lsp_server_bin && lang->lsp_language_id) {
            char buf_copy[8192];
            size_t copy_n = snap.length < sizeof(buf_copy) - 1u
                                ? snap.length
                                : sizeof(buf_copy) - 1u;
            TurboCJobOptions opt = {4000, 80, TURBO_C_OUTPUT_BYTES};
            if (copy_n > 0 && snap.bytes.ptr)
              memcpy(buf_copy, snap.bytes.ptr, copy_n);
            buf_copy[copy_n] = '\0';
            app->lsp_diag_mode = true;
            if (turbo_c_lsp_query_start_lang_buf_(
                    &app->lsp_job, lang->lsp_server_bin, lang->lsp_language_id,
                    "diag", app->files[0].path, 0, 0, buf_copy, opt,
                    now) != TURBO_C_OK) {
              app->lsp_diag_mode = false;
            }
          }
        }
      }
    }
  }
}

static void sample_dbg_poll_(SampleApp *app) {
  if (app->dbg.job.state == TURBO_C_JOB_IDLE)
    return;
  TurboCResult poll_res = turbo_c_job_poll(&app->dbg.job, timui_now_ms());
  if (poll_res == TURBO_C_IO_ERROR) {
    sample_msg_and_log_(app, "Debugger poll: I/O failure", true);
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
      return;
    timui_request_redraw(app->ui);
  }
}

static void sample_syntax_(SampleApp *app,
                           TimuiBorlandWorkbenchEditorInput *input) {
  struct {
    const TimuiBorlandDecoration *spans, *diags;
    size_t scnt, dcnt;
  } items[SAMPLE_FILES];
  size_t total = 0, files_with_spans = 0, total_diags = 0, single_idx = 0, i;
  input->decorations = NULL;
  input->decoration_count = 0;
  if (!app->scratch.data || !app->scratch.capacity)
    return;
  timui_borland_scratch_reset(&app->scratch);
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot snap;
    const char *path = app->files[i].path;
    TimuiBorlandResult r = TIMUI_BORLAND_OK;
    items[i].spans = NULL;
    items[i].scnt = 0;
    items[i].diags = NULL;
    items[i].dcnt = 0;
    if (!app->files[i].text ||
        timui_borland_text_snapshot(app->files[i].text, &snap) !=
            TIMUI_BORLAND_OK)
      continue;
    const SampleLanguageProfile *lang = sample_app_language_(app, path);
    if (lang)
      r = lang->tokenize(&app->context, &snap, &app->scratch, &items[i].spans,
                         &items[i].scnt);
    if (r != TIMUI_BORLAND_OK) {
      items[i].spans = NULL;
      items[i].scnt = 0;
    }
    if ((app->run_supported || app->tty_session) &&
        (app->tool_len > 0 || app->lsp_diag_len > 0)) {
      items[i].dcnt = sample_diagnostics_decorations_(
          app, &app->files[i], &snap, &app->scratch, &items[i].diags);
      total_diags += items[i].dcnt;
    }
    if (items[i].scnt > 0 && items[i].spans) {
      if (total > SIZE_MAX - items[i].scnt)
        return;
      total += items[i].scnt;
      single_idx = i;
      ++files_with_spans;
    }
  }
  total += total_diags;
  if (!total)
    return;
  if (files_with_spans == 1u && total_diags == 0u) {
    input->decorations = items[single_idx].spans;
    input->decoration_count = items[single_idx].scnt;
    return;
  }
  if (total <= SIZE_MAX / sizeof(TimuiBorlandDecoration)) {
    TimuiBorlandDecoration *combined =
        (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
            &app->scratch, total * sizeof *combined, sizeof(uint64_t));
    if (combined) {
      size_t offset = 0;
      for (i = 0; i < app->file_count; ++i) {
        if (items[i].scnt > 0 && items[i].spans) {
          memcpy(combined + offset, items[i].spans,
                 items[i].scnt * sizeof *combined);
          offset += items[i].scnt;
        }
        if (items[i].dcnt > 0 && items[i].diags) {
          memcpy(combined + offset, items[i].diags,
                 items[i].dcnt * sizeof *combined);
          offset += items[i].dcnt;
        }
      }
      input->decorations = combined;
      input->decoration_count = total;
    }
  }
}

static inline bool sample_list_step_(size_t *selected, size_t count, int dir) {
  if (!selected || !count)
    return false;
  if (dir > 0)
    *selected = (*selected + 1u) % count;
  else if (dir < 0)
    *selected = *selected > 0 ? *selected - 1u : count - 1u;
  return dir != 0;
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
        if (sample_list_step_(selected, item_count,
                              ev.as.mouse.wheel_y < 0 ? 1 : -1))
          timui_request_redraw(app->ui);
      }
    } else if (ev.kind == TIMUI_EVENT_TEXT) {
      (void)timui_frame_event_claim(frame, events[i].token);
    } else if (ev.kind == TIMUI_EVENT_KEY &&
               ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (sample_modal_dismiss_key_(&ev))
        break;
      (void)timui_frame_event_claim(frame, events[i].token);
      if (ev.as.key.key == TIMUI_KEY_DOWN) {
        if (sample_list_step_(selected, item_count, 1))
          timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        if (sample_list_step_(selected, item_count, -1))
          timui_request_redraw(app->ui);
      }
    }
  }
}

static bool sample_complete_trigger_(SampleApp *app, SampleModel *model) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  char prefix[64];
  size_t prefix_len, wstart = 0, wend = 0;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return false;
  const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
  prefix_len =
      sample_intel_word_at_lang_(lang, &snap, view->state.cursor, true, prefix,
                                 sizeof prefix, &wstart, &wend);
  app->complete.count = sample_complete_collect_lang_(
      app, lang, &snap, prefix, prefix_len, app->complete.items,
      app->complete.details, 16);
  app->complete.word_start = wstart;
  app->complete.selected = 0;
  app->complete.visible = app->complete.count > 0;
  return true;
}

static int sample_complete_open_(SampleApp *app, SampleModel *model,
                                 const TimuiBorlandWorkbenchAction *action) {
  if (!sample_complete_trigger_(app, model))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (!app->complete.visible)
    sample_message_(app, "Complete: no matching symbols", false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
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
      (void)timui_frame_event_claim(frame, events[i].token);
      if (sample_model_(app, &model) && sample_complete_trigger_(app, &model))
        timui_request_redraw(app->ui);
      continue;
    }
    if (!app->complete.visible)
      continue;
    if (ev.kind == TIMUI_EVENT_KEY && ev.as.key.action != TIMUI_KEY_RELEASE) {
      if (ev.as.key.key == TIMUI_KEY_DOWN) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (sample_list_step_(&app->complete.selected, app->complete.count, 1))
          timui_request_redraw(app->ui);
      } else if (ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (sample_list_step_(&app->complete.selected, app->complete.count, -1))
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
      if (ev.kind == TIMUI_EVENT_TEXT &&
          sample_macos_option_key_(ev.as.text.codepoint) != 0)
        break;
    }
  }
}

static inline size_t sample_list_scroll_(size_t selected, size_t max_vis) {
  return selected >= max_vis ? selected - max_vis + 1u : 0u;
}

static void sample_paint_outline_modal_(const SampleApp *app,
                                        TimuiCellBuffer *buffer,
                                        const TimuiBorlandWindowState *mw) {
  /* Symbol Outline (AST) modal card selection highlight & signature info. */
  if (app->outline.visible && app->outline.count > 0 && mw->rect.h >= 10 &&
      mw->rect.w >= 36) {
    size_t max_vis = (size_t)(mw->rect.h - 6);
    size_t scroll = sample_list_scroll_(app->outline.selected, max_vis);
    int r;
    (void)sample_card_fill_interior_(buffer, mw);
    for (r = 0;
         (size_t)r < max_vis && (scroll + (size_t)r) < app->outline.count;
         ++r) {
      size_t idx = scroll + (size_t)r;
      bool is_sel = (idx == app->outline.selected);
      TimuiStyle st =
          is_sel ? SAMPLE_CARD_SELECT_STYLE : SAMPLE_CARD_BASE_STYLE;
      char line_buf[128];
      int ry = mw->rect.y + 2 + r;
      int rx = mw->rect.x + 3;
      int rw = mw->rect.w - 6;
      int ln = snprintf(line_buf, sizeof line_buf, "%s L%-4zu [%s] %s",
                        is_sel ? ">" : " ", app->outline.symbols[idx].line + 1u,
                        sample_symbol_kind_tag_(app->outline.symbols[idx].kind),
                        app->outline.symbols[idx].signature);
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

static void sample_paint_intelligence_overlay_(SampleApp *app,
                                               SampleModel *model,
                                               TimuiCellBuffer *buffer) {
  /* Debugger Breakpoint (●) & Active Execution Line (▶) in Editor Gutter,
   * plus Floating Auto-Complete Popup (Ctrl-Space). */
  if (app->modal || model->value.workspace.window_count == 0)
    return;
  SampleFile *file = NULL;
  TimuiBorlandWindowState *win = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, &win);
  TimuiBorlandTextSnapshot snap;
  if (!view || !win || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return;
  TimuiRect content = {win->rect.x + 1, win->rect.y + 1,
                       win->rect.w > 2 ? win->rect.w - 2 : 0,
                       win->rect.h > 2 ? win->rect.h - 2 : 0};

  if ((app->run_supported || app->tty_session) && view->options.gutter &&
      content.w > 6 &&
      (app->dbg.breakpoint_count > 0 || app->dbg.active_line > 0 ||
       app->lsp_diag_len > 0 || app->tool_len > 0)) {
    int r;
    for (r = 0; r < content.h; ++r) {
      size_t phys_line = view->state.scroll_y + (size_t)r + 1u;
      int gy = content.y + r;
      int gx = content.x;
      const char *mark = NULL;
      TimuiStyle st = {0};
      if (gy >= buffer->h || gx + 2 >= buffer->w || phys_line > snap.line_count)
        continue;
      if (app->dbg.active_line == phys_line) {
        TimuiCell *gc = timui_cells_get(buffer, gx + 1, gy);
        mark = app->args.ascii ? ">" : "\342\226\266";
        st = (TimuiStyle){0xffff55u, gc ? gc->bg : 0x0000aau, TIMUI_ATTR_BOLD};
        gx = gx + 1;
      } else {
        size_t b;
        for (b = 0; b < app->dbg.breakpoint_count; ++b) {
          if (app->dbg.breakpoints[b] == phys_line) {
            TimuiCell *gc = timui_cells_get(buffer, gx, gy);
            mark = app->args.ascii ? "B" : "\342\227\217";
            st = (TimuiStyle){0xff5555u, gc ? gc->bg : 0x0000aau,
                              TIMUI_ATTR_BOLD};
            break;
          }
        }
        if (!mark) {
          bool is_err = false;
          if (sample_find_diag_for_line_(app, phys_line, &is_err, NULL, 0)) {
            TimuiCell *gc = timui_cells_get(buffer, gx, gy);
            mark = "!";
            st = (TimuiStyle){is_err ? 0xff5555u : 0xffff55u,
                              gc ? gc->bg : 0x0000aau, TIMUI_ATTR_BOLD};
          }
        }
      }
      if (mark)
        timui_draw_text(buffer, gx, gy, (TimuiStr){mark, strlen(mark)}, st);
    }
  }

  if (app->complete.visible && app->complete.count > 0 && content.w > 12 &&
      content.h > 2) {
    TimuiBorlandEditorPosition pos;
    if (timui_borland_editor_position(&app->context, &snap, &view->state,
                                      &view->options,
                                      &pos) == TIMUI_BORLAND_OK) {
      int cur_x = content.x + (view->options.gutter ? 6 : 0) +
                  (int)(pos.cell_column > view->state.scroll_x
                            ? pos.cell_column - view->state.scroll_x
                            : 0);
      int cur_y =
          content.y + (int)(pos.physical_row > view->state.scroll_y
                                ? pos.physical_row - view->state.scroll_y
                                : 0);
      int vis_items = app->complete.count > 7u ? 7 : (int)app->complete.count;
      int pw = 34, ph = vis_items + 2;
      int px = cur_x;
      int py = cur_y + 1;
      size_t idx_scroll = 0;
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
      idx_scroll =
          sample_list_scroll_(app->complete.selected, (size_t)vis_items);
      sample_draw_box_(buffer, (TimuiRect){px, py, pw, ph},
                       &app->style.appearance.border_inactive, bdr_st, &row_st,
                       (TimuiStr){" Complete ", 10});
      for (r = 0;
           r < vis_items && (idx_scroll + (size_t)r) < app->complete.count;
           ++r) {
        size_t cidx = idx_scroll + (size_t)r;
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

static void sample_editor_reveal_offset_(SampleApp *app,
                                         TimuiBorlandWorkbenchEditorView *view,
                                         const TimuiBorlandTextSnapshot *snap,
                                         size_t offset) {
  TimuiBorlandEditorState cand = view->state;
  cand.cursor = cand.anchor = offset;
  if (timui_borland_editor_reveal(&app->context, snap, &cand, &view->options,
                                  &view->state) == TIMUI_BORLAND_OK &&
      view->epoch < UINT64_MAX)
    ++view->epoch;
}

typedef struct {
  SampleFile *file;
  TimuiBorlandWorkbenchEditorView *view;
  TimuiBorlandTextSnapshot snap;
  const SampleLanguageProfile *lang;
  char word[64];
  SampleSymbol sym;
  bool has_sym;
} SampleIntelCursorContext;

static int sample_intel_cursor_context_(SampleApp *app, SampleModel *model,
                                        SampleIntelCursorContext *ctx) {
  memset(ctx, 0, sizeof *ctx);
  ctx->view = sample_active_editor_view_(app, model, &ctx->file, NULL);
  if (!ctx->view || !ctx->file || !ctx->file->text ||
      timui_borland_text_snapshot(ctx->file->text, &ctx->snap) !=
          TIMUI_BORLAND_OK)
    return 0;
  ctx->lang = sample_app_language_(app, ctx->file->path);
  size_t wlen = sample_intel_word_at_lang_(
      ctx->lang, &ctx->snap, ctx->view->state.cursor, false, ctx->word,
      sizeof ctx->word, NULL, NULL);
  if (!wlen)
    return -1;
  size_t scount =
      ctx->lang ? ctx->lang->parse_outline(&ctx->snap, app->outline.symbols, 32)
                : 0;
  for (size_t i = 0; i < scount; ++i) {
    if (!strcmp(app->outline.symbols[i].name, ctx->word)) {
      ctx->sym = app->outline.symbols[i];
      ctx->has_sym = true;
      break;
    }
  }
  return 1;
}

static bool sample_intel_lsp_fallback_(SampleApp *app,
                                       const SampleLanguageProfile *lang,
                                       const TimuiBorlandTextSnapshot *snap,
                                       size_t cursor, const char *mode,
                                       const char *path) {
  size_t line0 = 0, utf16_col0 = 0;
  char buf_copy[8192];
  size_t copy_n;
  if (!lang || !lang->lsp_server_bin || !lang->lsp_language_id ||
      !sample_lsp_utf16_pos_(snap, cursor, &line0, &utf16_col0))
    return false;
  copy_n = snap->length < sizeof(buf_copy) - 1u ? snap->length
                                                : sizeof(buf_copy) - 1u;
  if (copy_n > 0 && snap->bytes.ptr)
    memcpy(buf_copy, snap->bytes.ptr, copy_n);
  buf_copy[copy_n] = '\0';
  TurboCJobOptions opt = {5000, 80, TURBO_C_OUTPUT_BYTES};
  if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
    int tries = 0;
    (void)turbo_c_job_cancel(&app->lsp_job, timui_now_ms());
    while (app->lsp_job.state != TURBO_C_JOB_IDLE && tries++ < 60) {
      (void)turbo_c_job_poll(&app->lsp_job, timui_now_ms());
      if (app->lsp_job.state == TURBO_C_JOB_DONE) {
        (void)turbo_c_job_release(&app->lsp_job);
        break;
      }
      struct pollfd fd = {app->lsp_job.pipe_fd, POLLIN, 0};
      (void)poll(&fd, 1, 5);
    }
  }
  turbo_c_job_reset(&app->lsp_job, timui_now_ms());
  app->lsp_diag_mode = false;
  if (app->lsp_job.state == TURBO_C_JOB_IDLE &&
      turbo_c_lsp_query_start_lang_buf_(
          &app->lsp_job, lang->lsp_server_bin, lang->lsp_language_id, mode,
          path, line0, utf16_col0, buf_copy, opt, timui_now_ms()) == TURBO_C_OK)
    return true;
  return false;
}

static int sample_goto_def_(SampleApp *app, SampleModel *model,
                            const TimuiBorlandWorkbenchAction *action) {
  SampleIntelCursorContext ctx;
  int rc = sample_intel_cursor_context_(app, model, &ctx);
  if (rc == 0)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (rc < 0) {
    sample_message_(app, "Go to Definition: no identifier under cursor", false);
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  if (ctx.has_sym) {
    char msg[160];
    sample_editor_reveal_offset_(app, ctx.view, &ctx.snap, ctx.sym.byte_offset);
    (void)snprintf(msg, sizeof msg, "Defined at %s:%zu — %s", ctx.file->title,
                   ctx.sym.line + 1u, ctx.sym.signature);
    sample_msg_and_log_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  char msg[128];
  if (sample_intel_lsp_fallback_(app, ctx.lang, &ctx.snap,
                                 ctx.view->state.cursor, "def", ctx.file->path))
    (void)snprintf(msg, sizeof msg, "Go to Definition: querying %s for '%s'...",
                   ctx.lang->lsp_server_bin, ctx.word);
  else
    (void)snprintf(msg, sizeof msg,
                   "Go to Definition: '%s' not found in buffer", ctx.word);
  sample_message_(app, msg, false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_hover_(SampleApp *app, SampleModel *model,
                         const TimuiBorlandWorkbenchAction *action) {
  SampleIntelCursorContext ctx;
  int rc = sample_intel_cursor_context_(app, model, &ctx);
  if (rc == 0)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  if (rc < 0) {
    size_t line0 = 0, col0 = 0;
    char dmsg[160];
    if (sample_lsp_utf16_pos_(&ctx.snap, ctx.view->state.cursor, &line0,
                              &col0) &&
        sample_find_diag_for_line_(app, line0 + 1u, NULL, dmsg, sizeof dmsg)) {
      sample_msg_and_log_(app, dmsg, false);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
    sample_message_(app, "Hover: no symbol under cursor", false);
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  }
  if (ctx.has_sym) {
    char msg[192];
    (void)snprintf(msg, sizeof msg, "[%s] %s (line %zu)",
                   sample_symbol_kind_tag_(ctx.sym.kind), ctx.sym.signature,
                   ctx.sym.line + 1u);
    sample_msg_and_log_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  if (ctx.lang) {
    for (size_t i = 0; i < ctx.lang->builtin_doc_count; ++i) {
      if (!strcmp(ctx.lang->builtin_docs[i].name, ctx.word)) {
        sample_msg_and_log_(app, ctx.lang->builtin_docs[i].signature, false);
        return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
      }
    }
  }
  char msg[128];
  if (sample_intel_lsp_fallback_(app, ctx.lang, &ctx.snap,
                                 ctx.view->state.cursor, "hover",
                                 ctx.file->path))
    (void)snprintf(msg, sizeof msg, "Hover: querying %s for '%s'...",
                   ctx.lang->lsp_server_bin, ctx.word);
  else
    (void)snprintf(msg, sizeof msg, "Hover: no local doc for '%s'", ctx.word);
  sample_message_(app, msg, false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_quick_fix_(SampleApp *app, SampleModel *model,
                             const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
  char msg[128];
  if (sample_intel_lsp_fallback_(app, lang, &snap, view->state.cursor, "fix",
                                 file->path)) {
    (void)snprintf(msg, sizeof msg, "Quick Fix: querying %s...",
                   lang->lsp_server_bin);
    sample_message_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  sample_message_(app, "Quick Fix: no LSP server configured", true);
  return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
}

static int sample_outline_open_(SampleApp *app, SampleModel *model,
                                const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  size_t i, scount, at = 0;
  char body[2048];
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
  scount = lang ? lang->parse_outline(&snap, app->outline.symbols, 32) : 0;
  app->outline.count = scount;
  app->outline.selected = 0;
  body[0] = '\0';
  if (scount == 0) {
    (void)snprintf(body, sizeof body, "  (No top-level symbols found)\n");
    at = strlen(body);
  } else {
    for (i = 0; i < scount; ++i) {
      const char *tag = sample_symbol_kind_tag_(app->outline.symbols[i].kind);
      int n = snprintf(body + at, sizeof body - at, " L%-4zu %-7s %s\n",
                       app->outline.symbols[i].line + 1u, tag,
                       app->outline.symbols[i].name);
      if (n > 0 && at + (size_t)n < sizeof body)
        at += (size_t)n;
    }
  }
  if (!sample_dialog_(app, model, action,
                      SAMPLE_SPAN("Symbol Outline (AST): Up/Down/Enter"), false,
                      (TimuiBorlandSpan){body, at}, false))
    return 0;
  app->outline.visible = true;
  return 1;
}

static int sample_outline_submit_(SampleApp *app, SampleModel *model,
                                  const TimuiBorlandWorkbenchAction *action) {
  size_t sel = app->outline.selected;
  size_t target_offset = 0, target_line = 0;
  char sym_name[64];
  bool valid = (app->outline.count > 0 && sel < app->outline.count);
  sym_name[0] = '\0';
  if (valid) {
    target_offset = app->outline.symbols[sel].byte_offset;
    target_line = app->outline.symbols[sel].line;
    (void)snprintf(sym_name, sizeof sym_name, "%s",
                   app->outline.symbols[sel].name);
  }
  sample_remove_modal_(app, model);
  if (valid) {
    SampleFile *file = NULL;
    TimuiBorlandWorkbenchEditorView *view =
        sample_active_editor_view_(app, model, &file, NULL);
    TimuiBorlandTextSnapshot snap;
    if (view && file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK) {
      sample_editor_reveal_offset_(app, view, &snap, target_offset);
    }
  }
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  sample_close_modal_(app);
  if (valid) {
    char msg[128];
    (void)snprintf(msg, sizeof msg, "Jumped to %s (line %zu)", sym_name,
                   target_line + 1u);
    sample_message_(app, msg, false);
  }
  return 1;
}

static int
sample_dbg_breakpoint_toggle_(SampleApp *app, SampleModel *model,
                              const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  TimuiBorlandEditorPosition pos;
  size_t line_1based, i;
  char msg[128];
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK ||
      timui_borland_editor_position(&app->context, &snap, &view->state,
                                    &view->options, &pos) != TIMUI_BORLAND_OK)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  line_1based = pos.physical_row + 1u;
  for (i = 0; i < app->dbg.breakpoint_count; ++i) {
    if (app->dbg.breakpoints[i] == line_1based) {
      memmove(app->dbg.breakpoints + i, app->dbg.breakpoints + i + 1u,
              (app->dbg.breakpoint_count - i - 1u) *
                  sizeof(*app->dbg.breakpoints));
      --app->dbg.breakpoint_count;
      (void)snprintf(msg, sizeof msg, "Breakpoint cleared at %s:%zu",
                     file->title, line_1based);
      sample_message_(app, msg, false);
      sample_log_message_(app, msg);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
  }
  if (app->dbg.breakpoint_count < 16u) {
    app->dbg.breakpoints[app->dbg.breakpoint_count++] = line_1based;
    (void)snprintf(msg, sizeof msg, "Breakpoint set at %s:%zu", file->title,
                   line_1based);
    sample_message_(app, msg, false);
    sample_log_message_(app, msg);
  }
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
}

static int sample_dbg_step_start_(SampleApp *app, const SampleFile *file,
                                  const TimuiBorlandTextSnapshot *source,
                                  uint64_t command_id) {
  const SampleLanguageProfile *lang = sample_app_language_(app, file->path);
  if (!lang || !lang->debugger_bin) {
    sample_message_(app, "Debugger: not available for active language", false);
    return 1;
  }
  const char *cc = sample_lang_compiler_(lang);
  SampleModel model;
  size_t stop_line = 0;
  bool step_into = (command_id == SAMPLE_DBG_STEP_INTO);
  TurboCJobOptions options = {app->args.compile_timeout_ms, 80,
                              TURBO_C_OUTPUT_BYTES};
  if (sample_model_(app, &model)) {
    TimuiBorlandWorkbenchEditorView *v =
        sample_view_by_document_(&model, file->id);
    if (v) {
      TimuiBorlandEditorPosition pos;
      if (timui_borland_editor_position(&app->context, source, &v->state,
                                        &v->options, &pos) == TIMUI_BORLAND_OK)
        stop_line = pos.physical_row + 1u;
    }
  }
  if (command_id == SAMPLE_DBG_RUN_CURSOR) {
    app->dbg.steps = 0;
  } else {
    if (app->dbg.breakpoint_count > 0)
      stop_line = app->dbg.breakpoints[0];
    ++app->dbg.steps;
  }
  turbo_c_job_reset(&app->dbg.job, timui_now_ms());
  if (turbo_c_debug_step_start_lang(
          &app->dbg.job, cc, lang->debugger_bin, file->path, stop_line,
          app->dbg.steps, step_into, options, timui_now_ms()) == TURBO_C_OK) {
    app->dbg.active_line = stop_line > 0 ? stop_line + app->dbg.steps : 1u;
    if (app->run_supported || app->tty_session)
      app->dock_bottom = true;
    sample_message_(app,
                    command_id == SAMPLE_DBG_RUN_CURSOR
                        ? "Debugger: running to cursor..."
                    : step_into ? "Debugger: tracing into..."
                                : "Debugger: stepping over...",
                    false);
  } else {
    sample_message_(app, "Debugger: failed to spawn debugger / compiler", true);
  }
  return 1;
}

#endif
