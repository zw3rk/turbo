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
  size_t s, e, len;
  bool (*is_id_char)(char) =
      lang ? lang->is_ident_char : sample_intel_is_ident_char_;
  if (!snap || !snap->bytes.ptr || !cap) {
    (void)sample_copy_str_(out_word, cap, "");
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
  len = e > s ? e - s : 0;
  return out_word ? sample_copy_span_(out_word, cap, snap->bytes.ptr + s, len)
                  : (len < cap ? len : cap - 1u);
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
  (void)sample_copy_span_(items[*count], 64, cand, cand_len);
  if (details)
    (void)sample_copy_str_(details[*count], 64, detail);
  ++(*count);
}

/* Build completion candidates matching `prefix` from AST symbols, buffer
 * words, built-in language documentation, and language keywords. */
static size_t sample_complete_collect_lang_(
    const SampleLanguageProfile *lang, const TimuiBorlandTextSnapshot *snap,
    const char *prefix, size_t prefix_len, char items[][64], char details[][64],
    size_t max_items) {
  size_t count = 0, i;
  SampleSymbol syms[32];
  bool (*is_id_start)(char) =
      lang ? lang->is_ident_start : sample_intel_is_ident_start_;
  bool (*is_id_char)(char) =
      lang ? lang->is_ident_char : sample_intel_is_ident_char_;

  if (!items || !max_items)
    return 0;

  if (lang && lang->parse_outline && snap) {
    size_t sym_count = lang->parse_outline(snap, syms, 32);
    for (i = 0; i < sym_count && count < max_items; ++i) {
      char detail[64];
      (void)snprintf(detail, sizeof detail, "[%s] L%zu",
                     sample_symbol_kind_tag_(syms[i].kind), syms[i].line + 1u);
      sample_complete_push_(syms[i].name, strlen(syms[i].name), prefix,
                            prefix_len, false, detail, items, details, &count,
                            max_items);
    }
  }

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
      } else
        ++pos;
    }
  }

  if (lang && lang->builtin_docs)
    for (i = 0; i < lang->builtin_doc_count && count < max_items; ++i)
      if (lang->builtin_docs[i].name)
        sample_complete_push_(lang->builtin_docs[i].name,
                              strlen(lang->builtin_docs[i].name), prefix,
                              prefix_len, false, "[stdlib]", items, details,
                              &count, max_items);

  if (lang && lang->keywords)
    for (i = 0; i < lang->keyword_count && count < max_items; ++i)
      if (lang->keywords[i])
        sample_complete_push_(lang->keywords[i], strlen(lang->keywords[i]),
                              prefix, prefix_len, false, "[kw]", items, details,
                              &count, max_items);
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
  for (size_t i = 0; i + 8 < len; ++i) {
    if (!memcmp(line + i, ": error:", 8) ||
        (i + 14 <= len && !memcmp(line + i, ": fatal error:", 14))) {
      err_tag = line + i;
      is_err = true;
      break;
    }
    if (i + 10 <= len && !memcmp(line + i, ": warning:", 10)) {
      err_tag = line + i;
      break;
    }
  }
  if (!err_tag)
    return false;
  const char *p = err_tag;
  while (p > line && p[-1] >= '0' && p[-1] <= '9')
    --p;
  if (p <= line || p[-1] != ':')
    return false;
  const char *col_colon = p - 1, *lp = col_colon;
  while (lp > line && lp[-1] >= '0' && lp[-1] <= '9')
    --lp;
  if (lp >= col_colon || lp <= line || lp[-1] != ':')
    return false;
  size_t diag_line = 0;
  for (const char *d = lp; d < col_colon; ++d)
    diag_line = diag_line * 10u + (size_t)(*d - '0');
  if (diag_line < 1)
    return false;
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

typedef struct {
  const char *src;
  size_t src_len, pos, line1, msg_len;
  const char *msg;
  bool is_err;
} SampleDiagIter;

static bool sample_diag_next_(SampleDiagIter *it) {
  while (it->pos < it->src_len) {
    size_t len = 0;
    size_t next = sample_line_span_(it->src, it->src_len, it->pos, &len);
    const char *line = it->src + it->pos;
    it->pos = next;
    if (sample_parse_diag_line_(line, len, &it->line1, &it->is_err, &it->msg,
                                &it->msg_len))
      return true;
  }
  return false;
}

static bool sample_find_diag_in_src_(const char *src, size_t src_len,
                                     size_t query_line1, bool *out_is_err,
                                     char *out_buf, size_t cap) {
  SampleDiagIter it = {src, src_len, 0, 0, 0, NULL, false};
  size_t used = 0;
  bool found = false;
  if (out_buf && cap > 0)
    out_buf[0] = '\0';
  while (sample_diag_next_(&it)) {
    if (it.line1 != query_line1)
      continue;
    if (!found) {
      found = true;
      if (out_is_err)
        *out_is_err = it.is_err;
    } else if (it.is_err && out_is_err) {
      *out_is_err = true;
    }
    if (out_buf && cap > (used ? used + 4u : 0u) && it.msg) {
      int n = used ? snprintf(out_buf + used, cap - used, " | %.*s",
                              (int)it.msg_len, it.msg)
                   : snprintf(out_buf, cap, "L%zu: %.*s", it.line1,
                              (int)it.msg_len, it.msg);
      if (n > 0)
        used = used + (size_t)n < cap ? used + (size_t)n : cap - 1u;
    }
  }
  return found;
}

static bool sample_find_diag_for_line_(const SampleApp *app, size_t query_line1,
                                       bool *out_is_err, char *out_buf,
                                       size_t cap) {
  return app &&
         ((app->lsp_diag_len > 0 &&
           sample_find_diag_in_src_(app->lsp_diag_text, app->lsp_diag_len,
                                    query_line1, out_is_err, out_buf, cap)) ||
          (app->tool_len > 0 &&
           sample_find_diag_in_src_(app->tool_text, app->tool_len, query_line1,
                                    out_is_err, out_buf, cap)));
}

static size_t sample_active_cursor_line1_(SampleApp *app, SampleModel *model,
                                          SampleFile **out_file) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  TimuiBorlandTextSnapshot snap;
  TimuiBorlandEditorPosition pos;
  if (!view || !file || !file->text ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK ||
      timui_borland_editor_position(&app->context, &snap, &view->state,
                                    &view->options, &pos) != TIMUI_BORLAND_OK)
    return 0;
  if (out_file)
    *out_file = file;
  return pos.physical_row + 1u;
}

static bool sample_cursor_line_diag_(SampleApp *app, char *out_buf, size_t cap,
                                     bool *out_is_err) {
  SampleModel model;
  size_t line1;
  if (!app || app->modal || (!app->run_supported && !app->tty_session) ||
      (!app->lsp_diag_len && !app->tool_len) || !app->workbench ||
      !sample_model_(app, &model))
    return false;
  line1 = sample_active_cursor_line1_(app, &model, NULL);
  return line1 > 0 &&
         sample_find_diag_for_line_(app, line1, out_is_err, out_buf, cap);
}

static size_t sample_parse_diag_source_(const char *src, size_t src_len,
                                        const TimuiBorlandTextSnapshot *snap,
                                        TimuiBorlandDecoration *temp,
                                        size_t count, size_t cap) {
  SampleDiagIter it = {src, src_len, 0, 0, 0, NULL, false};
  while (count < cap && sample_diag_next_(&it)) {
    size_t ls = 0, le = 0, lde = 0;
    if (it.line1 <= snap->line_count &&
        timui_borland_text_line(snap, it.line1 - 1u, &ls, &le, &lde) ==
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
  return count;
}

/* Parse compiler and live LSP diagnostic lines (`file:line:col:
 * error|warning:`) from `tool_text` and `lsp_diag_text` and append
 * `TIMUI_BORLAND_DECORATION_DIAGNOSTIC` spans for matching lines in `snap`. */
static size_t sample_diagnostics_decorations_(
    const SampleApp *app, const TimuiBorlandTextSnapshot *snap,
    TimuiBorlandScratch *scratch, const TimuiBorlandDecoration **out_spans) {
  TimuiBorlandDecoration temp[32];
  size_t count = 0;
  if (out_spans)
    *out_spans = NULL;
  if (!app || !snap || !scratch || (!app->tool_len && !app->lsp_diag_len))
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

static size_t sample_clean_trimmed_(const char *src, size_t src_len, char *dst,
                                    size_t cap) {
  size_t n = borland_sample_printable(src, src_len, dst, cap);
  while (n > 0 &&
         (dst[n - 1] == '\n' || dst[n - 1] == '\r' || dst[n - 1] == ' '))
    dst[--n] = '\0';
  return n;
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

/* Commit one span replacement in `file` through `view` and publish the changed
 * model through the workbench replacement API. Before publishing, every view
 * bound to the edited document is refreshed from the post-edit snapshot: the
 * originating view reveals the replacement end, other shared views revalidate
 * against it through the public empty-edit rebase, and all of them adopt the
 * post-edit revision, so the replacement validates against the document
 * instead of stranding stale views. The workbench result decides the return
 * value; a refused replacement is reported as failure. */
static bool sample_editor_replace_view_span_and_reveal_(
    SampleApp *app, SampleModel *model, TimuiBorlandWorkbenchEditorView *view,
    SampleFile *file, size_t sb, size_t eb, const char *nt, size_t nt_len) {
  TimuiBorlandTextSnapshot snap, after;
  TimuiBorlandResult replace;
  size_t i;
  if (!view || !file || !file->text || view->options.read_only ||
      timui_borland_text_snapshot(file->text, &snap) != TIMUI_BORLAND_OK)
    return false;
  if (eb == SIZE_MAX)
    eb = view->state.cursor;
  if (sb > eb || eb > snap.length)
    return false;
  if (borland_sample_text_replace_span(file->text, snap.revision, sb, eb, nt,
                                       nt_len) != TIMUI_BORLAND_OK ||
      timui_borland_text_snapshot(file->text, &after) != TIMUI_BORLAND_OK)
    return false;
  for (i = 0; i < model->value.view_count; ++i) {
    TimuiBorlandWorkbenchEditorView *bound = &model->views[i];
    if (bound->state.document_id != file->id)
      continue;
    if (bound->state.view_id == view->state.view_id) {
      sample_editor_reveal_offset_(app, bound, &after, sb + nt_len);
    } else {
      TimuiBorlandEditorState rebased;
      if (timui_borland_editor_rebase(&app->context, &snap, &after, NULL, 0u,
                                      &bound->state,
                                      &rebased) == TIMUI_BORLAND_OK)
        bound->state = rebased;
    }
    bound->state.revision = after.revision;
  }
  if (model->value.workspace.epoch < UINT64_MAX)
    ++model->value.workspace.epoch;
  replace =
      timui_borland_workbench_editor_replace(app->workbench, &model->value);
  return replace == TIMUI_BORLAND_OK;
}
/* Active-document convenience form used by editor-driven completions. */
static bool sample_editor_replace_span_and_reveal_(SampleApp *app,
                                                   SampleModel *model,
                                                   size_t sb, size_t eb,
                                                   const char *nt,
                                                   size_t nt_len) {
  SampleFile *file = NULL;
  TimuiBorlandWorkbenchEditorView *view =
      sample_active_editor_view_(app, model, &file, NULL);
  if (!view || !file)
    return false;
  return sample_editor_replace_view_span_and_reveal_(app, model, view, file, sb,
                                                     eb, nt, nt_len);
}

static bool sample_lsp_start_snap_(SampleApp *app,
                                   const SampleLanguageProfile *lang,
                                   const TimuiBorlandTextSnapshot *snap,
                                   const char *mode, const char *path,
                                   size_t line0, size_t utf16_col0,
                                   uint64_t timeout_ms, uint64_t now_ms) {
  char buf_copy[8192];
  TurboCJobOptions opt = {timeout_ms, 80, TURBO_C_OUTPUT_BYTES};
  const char *lsp_bin = sample_lang_lsp_bin_(lang);
  if (!lang || !lsp_bin || !lang->lsp_language_id || !snap)
    return false;
  (void)sample_copy_span_(buf_copy, sizeof(buf_copy), snap->bytes.ptr,
                          snap->length);
  if (turbo_c_lsp_query_start_lang_buf_(
          &app->lsp_job, lsp_bin, lang->lsp_language_id, mode, path, line0,
          utf16_col0, buf_copy, opt, now_ms) != TURBO_C_OK) {
    if (!strcmp(mode, "fix"))
      app->lsp_fix.valid = false;
    return false;
  }
  /* A FIX: completion applies offsets to the exact document and revision this
   * request was taken against, never to whatever is active when it lands. */
  if (!strcmp(mode, "fix"))
    app->lsp_fix = (SampleCompileTag){snap->document_id,
                                      snap->generation,
                                      snap->revision,
                                      snap->state_id,
                                      0,
                                      0,
                                      true};
  return true;
}

static void sample_lsp_poll_(SampleApp *app) {
  if (app->lsp_job.state != TURBO_C_JOB_IDLE) {
    TurboCResult poll_res = turbo_c_job_poll(&app->lsp_job, timui_now_ms());
    if (poll_res == TURBO_C_IO_ERROR && !app->lsp_diag_mode)
      sample_msg_and_log_(app, "LSP poll: I/O failure", true);
    if (app->lsp_job.state == TURBO_C_JOB_DONE) {
      if (app->lsp_diag_mode) {
        app->lsp_diag_mode = false;
        app->lsp_diag_len = sample_clean_trimmed_(
            app->lsp_job.output, app->lsp_job.output_len, app->lsp_diag_text,
            sizeof(app->lsp_diag_text));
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
              SampleModel model;
              SampleFile *fix_file = NULL;
              TimuiBorlandWorkbenchEditorView *fix_view = NULL;
              TimuiBorlandTextSnapshot fix_snap;
              bool fix_ok = false;
              /* Apply the response to the exact document and revision the
              request was taken against; never to whatever is active now. */
              if (app->lsp_fix.valid && sample_model_(app, &model)) {
                fix_file =
                    sample_file_(app, app->lsp_fix.id, app->lsp_fix.generation);
                if (fix_file && fix_file->text &&
                    timui_borland_text_snapshot(fix_file->text, &fix_snap) ==
                        TIMUI_BORLAND_OK &&
                    fix_snap.revision <= app->lsp_fix.revision)
                  fix_view = sample_view_by_document_(&model, fix_file->id);
              }
              if (fix_view)
                fix_ok = sample_editor_replace_view_span_and_reveal_(
                    app, &model, fix_view, fix_file, sb, eb, raw + p, rlen - p);
              app->lsp_fix.valid = false;
              if (fix_ok) {
                app->lsp_diag_len = 0;
                app->lsp_diag_text[0] = '\0';
                app->lsp_diag_rev = app->lsp_diag_due_ms = 0;
                char msg[192];
                (void)snprintf(msg, sizeof msg, "LSP: %.*s", (int)tlen,
                               raw + tstart);
                sample_msg_and_log_(app, msg, false);
              } else if (!fix_view) {
                /* The request's document no longer exists or its revision has
                 * moved past the request: report and apply nothing. */
                sample_msg_and_log_(app, "LSP: quick fix target changed", true);
              }
            }
          }
        } else {
          char clean[512];
          size_t clen = sample_clean_trimmed_(app->lsp_job.output,
                                              app->lsp_job.output_len, clean,
                                              sizeof clean);
          if (clen > 0) {
            if (!strncmp(clean, "DEF:", 4)) {
              char msg[256];
              (void)snprintf(msg, sizeof msg, "LSP definition: %s", clean + 4);
              sample_msg_and_log_(app, msg, false);
            } else {
              char first[160];
              sample_first_line_(clean, clen, first, sizeof(first));
              if (first[0])
                sample_message_(app, first, false);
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
  /* Read-only viewers open on the command bar's "Read-only:" notice; their
   * passive document never triggers the revision path below, so a spontaneous
   * startup query would only displace that notice. On-demand LSP queries
   * (hover, definition, quick fix, explicit diag) stay available. */
  if (app->tty_session && !app->args.demo && !app->args.read_only &&
      app->file_count > 0 && app->files[0].text) {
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
          app->lsp_diag_mode = sample_lsp_start_snap_(
              app, lang, &snap, "diag", app->files[0].path, 0, 0, 4000, now);
        }
      }
    }
  }
}

static void sample_dbg_poll_(SampleApp *app) {
  if (app->dbg.job.state == TURBO_C_JOB_IDLE)
    return;
  if (turbo_c_job_poll(&app->dbg.job, timui_now_ms()) == TURBO_C_IO_ERROR)
    sample_msg_and_log_(app, "Debugger poll: I/O failure", true);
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
    const TimuiBorlandDecoration *spans;
    size_t cnt;
  } parts[2u * SAMPLE_FILES];
  size_t nparts = 0, total = 0, i;
  input->decorations = NULL;
  input->decoration_count = 0;
  if (!app->scratch.data || !app->scratch.capacity)
    return;
  timui_borland_scratch_reset(&app->scratch);
  for (i = 0; i < app->file_count; ++i) {
    TimuiBorlandTextSnapshot snap;
    const TimuiBorlandDecoration *spans = NULL, *diags = NULL;
    size_t scnt = 0, dcnt = 0;
    if (!app->files[i].text ||
        timui_borland_text_snapshot(app->files[i].text, &snap) !=
            TIMUI_BORLAND_OK)
      continue;
    const SampleLanguageProfile *lang =
        sample_app_language_(app, app->files[i].path);
    if (lang && lang->tokenize(&app->context, &snap, &app->scratch, &spans,
                               &scnt) != TIMUI_BORLAND_OK) {
      spans = NULL;
      scnt = 0;
    }
    if ((app->run_supported || app->tty_session) &&
        (app->tool_len > 0 || app->lsp_diag_len > 0))
      dcnt = sample_diagnostics_decorations_(app, &snap, &app->scratch, &diags);
    const TimuiBorlandDecoration *pair_s[2] = {spans, diags};
    size_t pair_n[2] = {scnt, dcnt};
    for (size_t k = 0; k < 2u; ++k)
      if (pair_n[k] > 0 && pair_s[k]) {
        if (total > SIZE_MAX - pair_n[k])
          return;
        parts[nparts].spans = pair_s[k];
        parts[nparts++].cnt = pair_n[k];
        total += pair_n[k];
      }
  }
  if (!nparts)
    return;
  if (nparts == 1u) {
    input->decorations = parts[0].spans;
    input->decoration_count = parts[0].cnt;
    return;
  }
  if (total <= SIZE_MAX / sizeof(TimuiBorlandDecoration)) {
    TimuiBorlandDecoration *combined =
        (TimuiBorlandDecoration *)timui_borland_scratch_alloc(
            &app->scratch, total * sizeof *combined, sizeof(uint64_t));
    if (combined) {
      size_t offset = 0;
      for (i = 0; i < nparts; ++i) {
        memcpy(combined + offset, parts[i].spans,
               parts[i].cnt * sizeof *combined);
        offset += parts[i].cnt;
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
      if ((ev.as.key.key == TIMUI_KEY_DOWN || ev.as.key.key == TIMUI_KEY_UP) &&
          sample_list_step_(selected, item_count,
                            ev.as.key.key == TIMUI_KEY_DOWN ? 1 : -1))
        timui_request_redraw(app->ui);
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
      lang, &snap, prefix, prefix_len, app->complete.items,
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
      if (ev.as.key.key == TIMUI_KEY_DOWN || ev.as.key.key == TIMUI_KEY_UP) {
        (void)timui_frame_event_claim(frame, events[i].token);
        if (sample_list_step_(&app->complete.selected, app->complete.count,
                              ev.as.key.key == TIMUI_KEY_DOWN ? 1 : -1))
          timui_request_redraw(app->ui);
        continue;
      }
      if (ev.as.key.key == TIMUI_KEY_ESCAPE) {
        (void)timui_frame_event_claim(frame, events[i].token);
      } else if (ev.as.key.key == TIMUI_KEY_ENTER ||
                 ev.as.key.key == TIMUI_KEY_TAB ||
                 ev.as.key.codepoint == '\r' || ev.as.key.codepoint == '\n' ||
                 ev.as.key.codepoint == '\t') {
        SampleModel model;
        (void)timui_frame_event_claim(frame, events[i].token);
        if (app->complete.selected < app->complete.count &&
            sample_model_(app, &model)) {
          const char *chosen = app->complete.items[app->complete.selected];
          (void)sample_editor_replace_span_and_reveal_(
              app, &model, app->complete.word_start, SIZE_MAX, chosen,
              strlen(chosen));
        }
      }
      app->complete.visible = false;
      timui_request_redraw(app->ui);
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
      int ry = mw->rect.y + 2 + r, rx = mw->rect.x + 3, rw = mw->rect.w - 6;
      int ln = snprintf(line_buf, sizeof line_buf, "%s L%-4zu [%s] %s",
                        is_sel ? ">" : " ", app->outline.symbols[idx].line + 1u,
                        sample_symbol_kind_tag_(app->outline.symbols[idx].kind),
                        app->outline.symbols[idx].signature);
      timui_draw_fill(buffer, (TimuiRect){rx, ry, rw, 1}, st);
      if (ln > 0)
        sample_draw_text_clipped_(buffer, rx, ry, line_buf, (size_t)ln,
                                  (size_t)rw, st);
    }
  }
}

static void sample_paint_intelligence_overlay_(SampleApp *app,
                                               SampleModel *model,
                                               TimuiCellBuffer *buffer) {
  /* Gutter markers (▶ active line, ● breakpoint, ! diagnostic) & Complete
   * popup. */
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
      int gy = content.y + r, gx = content.x;
      const char *mark = NULL;
      uint32_t fg = 0;
      if (gy >= buffer->h || gx + 2 >= buffer->w || phys_line > snap.line_count)
        continue;
      if (app->dbg.active_line == phys_line) {
        mark = app->args.ascii ? ">" : "\342\226\266";
        fg = 0xffff55u;
        ++gx;
      } else {
        for (size_t b = 0; b < app->dbg.breakpoint_count; ++b) {
          if (app->dbg.breakpoints[b] == phys_line) {
            mark = app->args.ascii ? "B" : "\342\227\217";
            fg = 0xff5555u;
            break;
          }
        }
        if (!mark) {
          bool is_err = false;
          if (sample_find_diag_for_line_(app, phys_line, &is_err, NULL, 0)) {
            mark = "!";
            fg = is_err ? 0xff5555u : 0xffff55u;
          }
        }
      }
      if (mark) {
        TimuiCell *gc = timui_cells_get(buffer, gx, gy);
        TimuiStyle st = {fg, gc ? gc->bg : 0x0000aau, TIMUI_ATTR_BOLD};
        timui_draw_text(buffer, gx, gy, (TimuiStr){mark, strlen(mark)}, st);
      }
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
      int pw = 34, ph = vis_items + 2, px = cur_x, py = cur_y + 1, r;
      size_t idx_scroll = 0;
      TimuiStyle row_st = SAMPLE_CARD_BASE_STYLE;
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
                       &app->style.appearance.border_inactive, row_st, &row_st,
                       (TimuiStr){" Complete ", 10});
      for (r = 0;
           r < vis_items && (idx_scroll + (size_t)r) < app->complete.count;
           ++r) {
        size_t cidx = idx_scroll + (size_t)r;
        bool is_sel = (cidx == app->complete.selected);
        TimuiStyle st = is_sel ? SAMPLE_CARD_SELECT_STYLE : row_st;
        int ry = py + 1 + r;
        size_t dlen = strlen(app->complete.details[cidx]);
        if (is_sel)
          timui_draw_fill(buffer, (TimuiRect){px + 1, ry, pw - 2, 1}, st);
        sample_draw_text_clipped_(buffer, px + 2, ry, app->complete.items[cidx],
                                  strlen(app->complete.items[cidx]),
                                  (size_t)(pw - 12), st);
        if (dlen > 0 && (int)dlen < pw - 4)
          timui_draw_text(buffer, px + pw - 2 - (int)dlen, ry,
                          (TimuiStr){app->complete.details[cidx], dlen},
                          is_sel ? st : tag_st);
      }
    }
  }
}

typedef struct {
  SampleFile *file;
  TimuiBorlandWorkbenchEditorView *view;
  TimuiBorlandTextSnapshot snap;
  const SampleLanguageProfile *lang;
  char word[64];
  SampleSymbol sym;
  size_t sym_count;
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
  ctx->sym_count =
      ctx->lang ? ctx->lang->parse_outline(&ctx->snap, app->outline.symbols, 32)
                : 0;
  if (!sample_intel_word_at_lang_(ctx->lang, &ctx->snap,
                                  ctx->view->state.cursor, false, ctx->word,
                                  sizeof ctx->word, NULL, NULL))
    return -1;
  for (size_t i = 0; i < ctx->sym_count; ++i) {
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
  if (!lang || !sample_lang_lsp_bin_(lang) || !lang->lsp_language_id ||
      !sample_lsp_utf16_pos_(snap, cursor, &line0, &utf16_col0))
    return false;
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
  return app->lsp_job.state == TURBO_C_JOB_IDLE &&
         sample_lsp_start_snap_(app, lang, snap, mode, path, line0, utf16_col0,
                                5000, timui_now_ms());
}

static int sample_intel_lsp_or_msg_(SampleApp *app, SampleModel *model,
                                    const TimuiBorlandWorkbenchAction *action,
                                    const SampleIntelCursorContext *ctx,
                                    const char *mode, const char *label,
                                    const char *miss_pre,
                                    const char *miss_post) {
  char msg[128];
  if (sample_intel_lsp_fallback_(app, ctx->lang, &ctx->snap,
                                 ctx->view->state.cursor, mode,
                                 ctx->file->path))
    (void)snprintf(msg, sizeof msg, "%s: querying %s for '%s'...", label,
                   sample_lang_lsp_bin_(ctx->lang), ctx->word);
  else
    (void)snprintf(msg, sizeof msg, "%s: %s'%s'%s", label, miss_pre, ctx->word,
                   miss_post);
  sample_message_(app, msg, false);
  return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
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
  return sample_intel_lsp_or_msg_(app, model, action, &ctx, "def",
                                  "Go to Definition", "",
                                  " not found in buffer");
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
  return sample_intel_lsp_or_msg_(app, model, action, &ctx, "hover", "Hover",
                                  "no local doc for ", "");
}

static int sample_quick_fix_(SampleApp *app, SampleModel *model,
                             const TimuiBorlandWorkbenchAction *action) {
  SampleIntelCursorContext ctx;
  if (!sample_intel_cursor_context_(app, model, &ctx))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  char msg[128];
  if (sample_intel_lsp_fallback_(app, ctx.lang, &ctx.snap,
                                 ctx.view->state.cursor, "fix",
                                 ctx.file->path)) {
    (void)snprintf(msg, sizeof msg, "Quick Fix: querying %s...",
                   sample_lang_lsp_bin_(ctx.lang));
    sample_message_(app, msg, false);
    return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
  }
  sample_message_(app, "Quick Fix: no LSP server configured", true);
  return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
}

static int sample_outline_open_(SampleApp *app, SampleModel *model,
                                const TimuiBorlandWorkbenchAction *action) {
  SampleIntelCursorContext ctx;
  size_t i, at = 0;
  char body[2048];
  if (!sample_intel_cursor_context_(app, model, &ctx))
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  app->outline.count = ctx.sym_count;
  app->outline.selected = 0;
  body[0] = '\0';
  if (ctx.sym_count == 0) {
    at =
        sample_copy_str_(body, sizeof body, "  (No top-level symbols found)\n");
  } else {
    for (i = 0; i < ctx.sym_count; ++i) {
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
  const SampleSymbol *sym =
      (app->outline.count > 0 && app->outline.selected < app->outline.count)
          ? &app->outline.symbols[app->outline.selected]
          : NULL;
  sample_remove_modal_(app, model);
  if (sym) {
    SampleFile *file = NULL;
    TimuiBorlandWorkbenchEditorView *view =
        sample_active_editor_view_(app, model, &file, NULL);
    TimuiBorlandTextSnapshot snap;
    if (view && file && file->text &&
        timui_borland_text_snapshot(file->text, &snap) == TIMUI_BORLAND_OK)
      sample_editor_reveal_offset_(app, view, &snap, sym->byte_offset);
  }
  if (sample_ack_(app, model, action, true) != TIMUI_BORLAND_OK)
    return 0;
  sample_close_modal_(app);
  if (sym) {
    char msg[128];
    (void)snprintf(msg, sizeof msg, "Jumped to %s (line %zu)", sym->name,
                   sym->line + 1u);
    sample_message_(app, msg, false);
  }
  return 1;
}

static int
sample_dbg_breakpoint_toggle_(SampleApp *app, SampleModel *model,
                              const TimuiBorlandWorkbenchAction *action) {
  SampleFile *file = NULL;
  size_t line_1based = sample_active_cursor_line1_(app, model, &file), i;
  char msg[128];
  if (!line_1based)
    return sample_ack_(app, model, action, false) == TIMUI_BORLAND_OK;
  for (i = 0; i < app->dbg.breakpoint_count; ++i) {
    if (app->dbg.breakpoints[i] == line_1based) {
      memmove(app->dbg.breakpoints + i, app->dbg.breakpoints + i + 1u,
              (app->dbg.breakpoint_count - i - 1u) *
                  sizeof(*app->dbg.breakpoints));
      --app->dbg.breakpoint_count;
      (void)snprintf(msg, sizeof msg, "Breakpoint cleared at %s:%zu",
                     file->title, line_1based);
      sample_msg_and_log_(app, msg, false);
      return sample_ack_(app, model, action, true) == TIMUI_BORLAND_OK;
    }
  }
  if (app->dbg.breakpoint_count < 16u) {
    app->dbg.breakpoints[app->dbg.breakpoint_count++] = line_1based;
    (void)snprintf(msg, sizeof msg, "Breakpoint set at %s:%zu", file->title,
                   line_1based);
    sample_msg_and_log_(app, msg, false);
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
  TurboCResult launched = turbo_c_debug_step_start_lang(
      &app->dbg.job, cc, lang->debugger_bin, file->path, stop_line,
      app->dbg.steps, step_into, options, timui_now_ms());
  if (launched == TURBO_C_OK) {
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
    sample_message_(app,
                    launched == TURBO_C_UNSUPPORTED
                        ? "This preview has no toolchain."
                        : "Debugger: failed to spawn debugger / compiler",
                    true);
  }
  return 1;
}

#endif
