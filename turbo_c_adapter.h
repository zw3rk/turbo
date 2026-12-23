/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TURBO_C_ADAPTER_H
#define TIMUI_TURBO_C_ADAPTER_H
/* Sample-only POSIX adapters, independent of the library. Primary contracts:
 * https://pubs.opengroup.org/onlinepubs/9799919799/functions/posix_spawn.html
 * https://pubs.opengroup.org/onlinepubs/9699919799/functions/V2_chap02.html
 * https://pubs.opengroup.org/onlinepubs/9799919799/functions/rename.html
 *
 * Compiler and tool commands are argv expressions, never shell programs.
 * Argument safety is not a sandbox: external tools run with the application's
 * permissions.
 * The UI must keep polling at the returned deadline and drain/cancel on exit.
 * It owns the PID until release succeeds; no other code may reap this child.
 * A process deliberately leaving its group is outside this sample's scope.
 * Diagnostics are sanitized before model insertion; never write raw output
 * to the terminal. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TURBO_C_COMMAND_BYTES 4096u
#define TURBO_C_ARGC_MAX 60u
#define TURBO_C_OUTPUT_BYTES 32768u
#define TURBO_C_PATH_BYTES 4096u
#define TURBO_C_DRAIN_BYTES 16384u
typedef enum {
  TURBO_C_OK,
  TURBO_C_INVALID_ARGUMENT,
  TURBO_C_LIMIT,
  TURBO_C_BUSY,
  TURBO_C_IO_ERROR,
  TURBO_C_SPAWN_FAILED,
  TURBO_C_UNSUPPORTED
} TurboCResult;
/* Offsets, rather than interior pointers, keep copied commands valid. */
typedef struct {
  char bytes[TURBO_C_COMMAND_BYTES];
  size_t offsets[TURBO_C_ARGC_MAX];
  size_t argc, used;
} TurboCCommand;
typedef struct {
  uint64_t timeout_ms, kill_grace_ms;
  size_t output_limit;
} TurboCJobOptions;
typedef enum {
  TURBO_C_JOB_IDLE,
  TURBO_C_JOB_RUNNING,
  TURBO_C_JOB_STOPPING,
  TURBO_C_JOB_DONE,
  /* JS-hosted tool seam (TURBO_C_NO_HOST + TURBO_C_WEB_TOOL_HOST): the job
   * waits for turbo_c_job_host_result_ instead of a child process. */
  TURBO_C_JOB_PENDING_HOST
} TurboCJobState;
typedef enum {
  TURBO_C_JOB_EXITED,
  TURBO_C_JOB_TIMED_OUT,
  TURBO_C_JOB_CANCELLED,
  TURBO_C_JOB_IO_FAILED
} TurboCJobOutcome;
typedef struct {
  pid_t pid;
  int pipe_fd, pipe_eof, leader_exited, kill_sent;
  int exit_code, term_signal, error_number;
  TurboCJobState state;
  TurboCJobOutcome outcome;
  TurboCJobOptions options;
  uint64_t deadline_ms, kill_deadline_ms, drain_deadline_ms, last_now_ms;
  char output[TURBO_C_OUTPUT_BYTES + 1u];
  size_t output_len, discarded_bytes;
  int truncated;
  /* Pending-host request (see TURBO_C_JOB_PENDING_HOST). */
  uint32_t host_id;
  char host_request[4096];
  size_t host_request_len;
} TurboCJob;
#define TURBO_C_JOB_INIT ((TurboCJob){.pipe_fd = -1})
typedef struct {
  const void *bytes;
  size_t len;
  uint64_t document_id, generation, revision, request_id;
} TurboCSaveSnapshot;
typedef struct {
  uint64_t document_id, generation, revision, request_id;
} TurboCSaveReceipt;

static inline int turbo_c_operator_(unsigned char c) {
  return c == '$' || c == '`' || c == ';' || c == '|' || c == '&' || c == '<' ||
         c == '>' || c == '(' || c == ')';
}
static inline TurboCResult turbo_c_tokens_(const char *text,
                                           TurboCCommand *out) {
  size_t i = 0;
  if (!text)
    return TURBO_C_OK;
  while (text[i]) {
    int quote = 0, token = 0;
    while (text[i] == ' ' || text[i] == '\t')
      ++i;
    if (!text[i])
      break;
    if (out->argc >= TURBO_C_ARGC_MAX || out->used >= TURBO_C_COMMAND_BYTES)
      return TURBO_C_LIMIT;
    out->offsets[out->argc] = out->used;
    while (text[i]) {
      unsigned char c = (unsigned char)text[i++];
      if (!quote && (c == ' ' || c == '\t'))
        break;
      if (c < 32u || c == 127u || turbo_c_operator_(c))
        return TURBO_C_INVALID_ARGUMENT;
      token = 1;
      if (c == '\'' || c == '"') {
        if (!quote) {
          quote = c;
          continue;
        }
        if (quote == c) {
          quote = 0;
          continue;
        }
      }
      if (c == '\\' && quote != '\'') {
        c = (unsigned char)text[i];
        if (!c || c < 32u || c == 127u || turbo_c_operator_(c))
          return TURBO_C_INVALID_ARGUMENT;
        ++i;
      }
      if (out->used >= TURBO_C_COMMAND_BYTES - 1u)
        return TURBO_C_LIMIT;
      out->bytes[out->used++] = (char)c;
    }
    if (quote || !token)
      return TURBO_C_INVALID_ARGUMENT;
    if (out->used >= TURBO_C_COMMAND_BYTES)
      return TURBO_C_LIMIT;
    out->bytes[out->used++] = 0;
    ++out->argc;
  }
  return TURBO_C_OK;
}
/* Parses tool command argv (defaulting to $CC or cc when cc is NULL). Flags are
 * explicit, not read from an ambient shell. Quotes/backslashes only group
 * literal bytes; operators, substitutions, newlines and incomplete syntax
 * refuse. */
static inline TurboCResult
turbo_c_command_parse(const char *cc, const char *flags, TurboCCommand *out) {
  TurboCCommand value;
  TurboCResult r;
  if (!out)
    return TURBO_C_INVALID_ARGUMENT;
  if (!cc) {
    cc = getenv("CC");
    if (!cc || !cc[0])
      cc = "cc";
  }
  memset(&value, 0, sizeof value);
  r = turbo_c_tokens_(cc, &value);
  if (r != TURBO_C_OK)
    return r;
  if (!value.argc || !value.bytes[value.offsets[0]])
    return TURBO_C_INVALID_ARGUMENT;
  r = turbo_c_tokens_(flags, &value);
  if (r != TURBO_C_OK)
    return r;
  *out = value;
  return TURBO_C_OK;
}
static inline const char *turbo_c_command_arg(const TurboCCommand *command,
                                              size_t index) {
  if (!command || command->argc > TURBO_C_ARGC_MAX || index >= command->argc ||
      command->offsets[index] >= command->used ||
      command->used > TURBO_C_COMMAND_BYTES)
    return NULL;
  return command->bytes + command->offsets[index];
}
static inline int turbo_c_path_valid_(const char *path) {
  size_t n = 0;
  if (!path || !path[0])
    return 0;
  while (n <= TURBO_C_PATH_BYTES && path[n])
    ++n;
  return n <= TURBO_C_PATH_BYTES;
}
/* A leading '-' can be an option and '@' a compiler response file. Prefix
 * these relative paths without changing their filesystem identity. The
 * caller has already checked the path budget. Ordinary operands stay exact. */
static inline const char *
turbo_c_path_operand_(const char *path,
                      char normalized[TURBO_C_PATH_BYTES + 3u]) {
  if (path[0] != '-' && path[0] != '@')
    return path;
  normalized[0] = '.';
  normalized[1] = '/';
  memcpy(normalized + 2, path, strlen(path) + 1u);
  return normalized;
}
static inline int turbo_c_pipe_fd_(int *fd, int nonblocking) {
  int flags;
  if (*fd < 3) {
    int replacement = fcntl(*fd, F_DUPFD, 3);
    if (replacement < 0)
      return -1;
    (void)close(*fd);
    *fd = replacement;
  }
  flags = fcntl(*fd, F_GETFD);
  if (flags < 0 || fcntl(*fd, F_SETFD, flags | FD_CLOEXEC) < 0)
    return -1;
  if (nonblocking) {
    flags = fcntl(*fd, F_GETFL);
    if (flags < 0 || fcntl(*fd, F_SETFL, flags | O_NONBLOCK) < 0)
      return -1;
  }
  return 0;
}
static inline void turbo_c_close_fd_(int *fd) {
  if (fd && *fd >= 0) {
    (void)close(*fd);
    *fd = -1;
  }
}
static inline void turbo_c_close_fds_(int *fds, size_t count) {
  for (size_t i = 0; i < count; ++i)
    turbo_c_close_fd_(&fds[i]);
}

#if defined(TURBO_C_NO_HOST) && defined(TURBO_C_WEB_TOOL_HOST)
/* JS-hosted tool seam: under TURBO_C_NO_HOST with TURBO_C_WEB_TOOL_HOST,
 * turbo_c_job_start_verb_ records a JSON request instead of spawning and
 * parks the job in TURBO_C_JOB_PENDING_HOST. The JS host polls the request
 * (turbo_c_tool_request in turbo_c_web.c), runs the tool, and delivers the
 * result with turbo_c_job_host_result_. Without TURBO_C_WEB_TOOL_HOST every
 * spawn keeps returning TURBO_C_UNSUPPORTED, untouched. */
static inline int turbo_c_json_append_(char *dst, size_t cap, size_t *used,
                                       const char *text) {
  int n;
  if (!dst || !used || !text || *used >= cap)
    return 0;
  n = snprintf(dst + *used, cap - *used, "%s", text);
  if (n < 0 || (size_t)n >= cap - *used)
    return 0;
  *used += (size_t)n;
  return 1;
}
static inline int turbo_c_json_escape_append_(char *dst, size_t cap,
                                              size_t *used, const char *text) {
  size_t i;
  if (!text)
    return 0;
  for (i = 0; text[i]; ++i) {
    unsigned char c = (unsigned char)text[i];
    char piece[8];
    const char *p = piece;
    int n;
    if (c == '"' || c == '\\') {
      piece[0] = '\\';
      piece[1] = (char)c;
      piece[2] = 0;
    } else if (c < 0x20u) {
      n = snprintf(piece, sizeof piece, "\\u%04x", (unsigned)c);
      if (n < 0 || (size_t)n >= sizeof piece)
        return 0;
    } else {
      piece[0] = (char)c;
      piece[1] = 0;
    }
    if (!dst || !used || *used >= cap)
      return 0;
    n = snprintf(dst + *used, cap - *used, "%s", p);
    if (n < 0 || (size_t)n >= cap - *used)
      return 0;
    *used += (size_t)n;
  }
  return 1;
}
static inline TurboCResult
turbo_c_host_start_ex_(TurboCJob *job, char *const argv[], const char *verb,
                       const char *source, const char *output,
                       TurboCJobOptions options, uint64_t now_ms,
                       const char *params_text) {
  static uint32_t next_host_id = 0;
  TurboCJob value = TURBO_C_JOB_INIT;
  char id_text[32];
  size_t used = 0, i;
  int n;
  if (!job || !argv || !argv[0] || !argv[0][0] || !source || !source[0] ||
      !options.timeout_ms || !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms ||
      now_ms + options.timeout_ms > UINT64_MAX - options.kill_grace_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE)
    return TURBO_C_BUSY;
  next_host_id = next_host_id == UINT32_MAX ? 1u : next_host_id + 1u;
  value.host_id = next_host_id;
  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  n = snprintf(id_text, sizeof id_text, "%lu", (unsigned long)value.host_id);
  if (n < 0 || (size_t)n >= sizeof id_text)
    return TURBO_C_LIMIT;
  if (!turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "{\"id\":") ||
      !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, id_text) ||
      !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, ",\"cli\":\"") ||
      !turbo_c_json_escape_append_(value.host_request,
                                   sizeof value.host_request, &used, argv[0]) ||
      !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "\",\"verb\":\"") ||
      !turbo_c_json_escape_append_(
          value.host_request, sizeof value.host_request, &used,
          verb && verb[0] ? verb : (output ? "compile" : "run")) ||
      !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "\",\"argv\":["))
    return TURBO_C_LIMIT;
  for (i = 0; argv[i]; ++i) {
    if ((i && !turbo_c_json_append_(value.host_request,
                                    sizeof value.host_request, &used, ",")) ||
        !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                              &used, "\"") ||
        !turbo_c_json_escape_append_(
            value.host_request, sizeof value.host_request, &used, argv[i]) ||
        !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                              &used, "\""))
      return TURBO_C_LIMIT;
  }
  if (!turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "],\"file\":\"") ||
      !turbo_c_json_escape_append_(value.host_request,
                                   sizeof value.host_request, &used, source) ||
      !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "\",\"out\":") ||
      (output
           ? (!turbo_c_json_append_(value.host_request,
                                    sizeof value.host_request, &used, "\"") ||
              !turbo_c_json_escape_append_(value.host_request,
                                           sizeof value.host_request, &used,
                                           output) ||
              !turbo_c_json_append_(value.host_request,
                                    sizeof value.host_request, &used, "\""))
           : !turbo_c_json_append_(value.host_request,
                                   sizeof value.host_request, &used, "null")))
    return TURBO_C_LIMIT;
  if (params_text) {
    const char *p = params_text;
    int first = 1;
    if (!turbo_c_json_append_(value.host_request, sizeof value.host_request,
                              &used, ",\"params\":{"))
      return TURBO_C_LIMIT;
    while (*p) {
      const char *nl = strchr(p, '\n'), *eq;
      size_t llen = nl ? (size_t)(nl - p) : strlen(p);
      char kbuf[64], vbuf[3072];
      if (llen && p[llen - 1u] == '\r')
        --llen;
      if (llen) {
        eq = memchr(p, '=', llen);
        if (!eq || (size_t)(eq - p) >= sizeof kbuf - 1u ||
            llen - (size_t)(eq - p) - 1u >= sizeof vbuf)
          return TURBO_C_LIMIT;
        memcpy(kbuf, p, (size_t)(eq - p));
        kbuf[(size_t)(eq - p)] = '\0';
        memcpy(vbuf, eq + 1, llen - (size_t)(eq - p) - 1u);
        vbuf[llen - (size_t)(eq - p) - 1u] = '\0';
        if ((!first &&
             !turbo_c_json_append_(value.host_request,
                                   sizeof value.host_request, &used, ",")) ||
            !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                                  &used, "\"") ||
            !turbo_c_json_escape_append_(
                value.host_request, sizeof value.host_request, &used, kbuf) ||
            !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                                  &used, "\":\"") ||
            !turbo_c_json_escape_append_(
                value.host_request, sizeof value.host_request, &used, vbuf) ||
            !turbo_c_json_append_(value.host_request, sizeof value.host_request,
                                  &used, "\""))
          return TURBO_C_LIMIT;
        first = 0;
      }
      if (!nl)
        break;
      p = nl + 1;
    }
    if (!turbo_c_json_append_(value.host_request, sizeof value.host_request,
                              &used, "}"))
      return TURBO_C_LIMIT;
  }
  if (!turbo_c_json_append_(value.host_request, sizeof value.host_request,
                            &used, "}"))
    return TURBO_C_LIMIT;
  value.host_request_len = used;
  value.state = TURBO_C_JOB_PENDING_HOST;
  *job = value;
  return TURBO_C_OK;
}
static inline TurboCResult
turbo_c_host_start_(TurboCJob *job, char *const argv[], const char *verb,
                    const char *source, const char *output,
                    TurboCJobOptions options, uint64_t now_ms) {
  return turbo_c_host_start_ex_(job, argv, verb, source, output, options,
                                now_ms, NULL);
}
/* Chain tool-host start: structured dialog params travel as a JSON
 * `params` object (built from bounded `key=value` lines) alongside the
 * verb/file. Values are JSON-escaped; overflow refuses at TURBO_C_LIMIT. */
static inline TurboCResult
turbo_c_job_start_chain_(TurboCJob *job, const char *verb, const char *file,
                         const char *params_text, TurboCJobOptions options,
                         uint64_t now_ms) {
  char *argv[4];
  if (!job || !verb || !verb[0] || !file || !file[0] || !params_text)
    return TURBO_C_INVALID_ARGUMENT;
  argv[0] = (char *)"turbo-chain";
  argv[1] = (char *)verb;
  argv[2] = (char *)file;
  argv[3] = NULL;
  return turbo_c_host_start_ex_(job, argv, verb, file, NULL, options, now_ms,
                                params_text);
}
/* Delivers a JS host result: stdout_text (may be NULL for empty output) is
 * capped at the job output limit with truncation flagged, never overflowed.
 * A stale id or a job that is not pending refuses without touching it. */
static inline TurboCResult turbo_c_job_host_result_(TurboCJob *job, uint32_t id,
                                                    int exit_code,
                                                    const char *stdout_text) {
  size_t limit, len;
  if (!job || job->state != TURBO_C_JOB_PENDING_HOST || job->host_id != id)
    return TURBO_C_INVALID_ARGUMENT;
  limit = job->options.output_limit;
  if (limit > TURBO_C_OUTPUT_BYTES)
    limit = TURBO_C_OUTPUT_BYTES;
  len = stdout_text ? strlen(stdout_text) : 0u;
  if (len > limit) {
    job->truncated = 1;
    job->discarded_bytes = len - limit;
    len = limit;
  }
  if (len && stdout_text)
    memcpy(job->output, stdout_text, len);
  job->output_len = len;
  job->output[len] = 0;
  job->exit_code = exit_code;
  job->term_signal = 0;
  job->outcome = TURBO_C_JOB_EXITED;
  job->state = TURBO_C_JOB_DONE;
  return TURBO_C_OK;
}
#endif

/* Shared nonblocking process-group spawner. Enforces IDLE ownership and full
 * deadline + kill_grace overflow bounds across all adapter entry points. */
static inline TurboCResult turbo_c_spawn_argv_(TurboCJob *job,
                                               char *const argv[],
                                               TurboCJobOptions options,
                                               uint64_t now_ms) {
#ifndef TURBO_C_NO_HOST
  TurboCJob value = TURBO_C_JOB_INIT;
  int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  sigset_t empty, defaults;
  extern char **environ;
  if (!job || !argv || !argv[0] || !argv[0][0] || !options.timeout_ms ||
      !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms ||
      now_ms + options.timeout_ms > UINT64_MAX - options.kill_grace_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE)
    return TURBO_C_BUSY;
  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
      turbo_c_pipe_fd_(&fds[1], 0) < 0) {
    error = errno;
    goto failed;
  }
  if ((error = posix_spawn_file_actions_init(&actions)) != 0)
    goto failed;
  actions_ready = 1;
  if ((error = posix_spawnattr_init(&attr)) != 0)
    goto failed;
  attr_ready = 1;
  if (sigemptyset(&empty) || sigemptyset(&defaults) ||
      sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
      sigaddset(&defaults, SIGPIPE)) {
    error = errno;
    goto failed;
  }
  if ((error = posix_spawnattr_setpgroup(&attr, 0)) != 0 ||
      (error = posix_spawnattr_setsigmask(&attr, &empty)) != 0 ||
      (error = posix_spawnattr_setsigdefault(&attr, &defaults)) != 0 ||
      (error = posix_spawnattr_setflags(
           &attr, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK |
                      POSIX_SPAWN_SETSIGDEF)) != 0 ||
      (error = posix_spawn_file_actions_addopen(
           &actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0)) != 0 ||
      (error = posix_spawn_file_actions_adddup2(&actions, fds[1],
                                                STDOUT_FILENO)) != 0 ||
      (error = posix_spawn_file_actions_adddup2(&actions, fds[1],
                                                STDERR_FILENO)) != 0 ||
      (error = posix_spawn_file_actions_addclose(&actions, fds[0])) != 0 ||
      (error = posix_spawn_file_actions_addclose(&actions, fds[1])) != 0 ||
      (error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv,
                            environ)) != 0)
    goto failed;
  (void)posix_spawn_file_actions_destroy(&actions);
  (void)posix_spawnattr_destroy(&attr);
  turbo_c_close_fd_(&fds[1]);
  value.pipe_fd = fds[0];
  value.state = TURBO_C_JOB_RUNNING;
  *job = value;
  return TURBO_C_OK;
failed:
  if (actions_ready)
    (void)posix_spawn_file_actions_destroy(&actions);
  if (attr_ready)
    (void)posix_spawnattr_destroy(&attr);
  turbo_c_close_fds_(fds, 2);
  value.error_number = error;
  value.pid = 0;
  value.state = TURBO_C_JOB_DONE;
  value.outcome = TURBO_C_JOB_IO_FAILED;
  *job = value;
  return TURBO_C_SPAWN_FAILED;
#else
  /* Keep argument and ownership errors useful to callers, but never create
   * pipes or mutate an idle job in a browser build. */
  (void)now_ms;
  if (!job || !argv || !argv[0] || !argv[0][0] || !options.timeout_ms ||
      !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms ||
      now_ms + options.timeout_ms > UINT64_MAX - options.kill_grace_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE)
    return TURBO_C_BUSY;
  return TURBO_C_UNSUPPORTED;
#endif
}

static inline TurboCResult
turbo_c_spawn_python_(TurboCJob *job, const char *script,
                      char *const *extra_argv, size_t extra_argc,
                      TurboCJobOptions options, uint64_t now_ms) {
  char *argv[TURBO_C_ARGC_MAX + 12u];
  size_t i;
  if (extra_argc > TURBO_C_ARGC_MAX + 8u)
    return TURBO_C_LIMIT;
  argv[0] = (char *)"python3";
  argv[1] = (char *)"-c";
  argv[2] = (char *)script;
  for (i = 0; i < extra_argc; ++i)
    argv[3u + i] = extra_argv[i];
  argv[3u + extra_argc] = NULL;
  return turbo_c_spawn_argv_(job, argv, options, now_ms);
}

/* Returns immediately after spawn; stdout/stderr share one captured stream.
 * No borrowed argument or filename is retained after this call. Argv shapes:
 * - verb + output (compile verbs): `<tool> <verb> [flags...] FILE -o OUT`
 *   (verb inserted right after the tool tokens' first word);
 * - verb without output (run verbs, e.g. `<cli> run FILE [flags...]` for
 *   all five CABOL-family CLIs): `<tool> <verb> FILE [flags...]` — FILE
 *   precedes flags uniformly (CABOL v0.4.0 accepts either order);
 * - verb NULL (legacy C): `<tool> [flags...] FILE -o OUT`, exact. */
static inline TurboCResult
turbo_c_job_start_verb_(TurboCJob *job, const char *cc, const char *flags,
                        const char *verb, const char *source,
                        const char *output, TurboCJobOptions options,
                        uint64_t now_ms) {
  TurboCCommand command;
  TurboCResult r;
  char *argv[TURBO_C_ARGC_MAX + 5u];
  char source_operand[TURBO_C_PATH_BYTES + 3u];
  char output_operand[TURBO_C_PATH_BYTES + 3u];
  size_t i = 0, j;
  bool run_verb = verb != NULL && output == NULL;
  if (!job || !turbo_c_path_valid_(source) ||
      (output && !turbo_c_path_valid_(output)) || (verb && !verb[0]))
    return TURBO_C_INVALID_ARGUMENT;
  r = turbo_c_command_parse(cc, NULL, &command);
  if (r != TURBO_C_OK)
    return r;
  r = turbo_c_tokens_(flags, &command);
  if (r != TURBO_C_OK)
    return r;
  if (command.argc + 3u > TURBO_C_ARGC_MAX + 4u)
    return TURBO_C_LIMIT;
  argv[i++] = command.bytes + command.offsets[0];
  if (verb)
    argv[i++] = (char *)verb;
  if (run_verb)
    argv[i++] = (char *)turbo_c_path_operand_(source, source_operand);
  for (j = 1; j < command.argc; ++j)
    argv[i++] = command.bytes + command.offsets[j];
  if (!run_verb)
    argv[i++] = (char *)turbo_c_path_operand_(source, source_operand);
  if (output) {
    argv[i++] = (char *)"-o";
    argv[i++] = (char *)turbo_c_path_operand_(output, output_operand);
  }
  argv[i] = NULL;
#if defined(TURBO_C_NO_HOST) && defined(TURBO_C_WEB_TOOL_HOST)
  return turbo_c_host_start_(job, argv, verb, source, output, options, now_ms);
#else
  return turbo_c_spawn_argv_(job, argv, options, now_ms);
#endif
}

static inline TurboCResult
turbo_c_job_start(TurboCJob *job, const char *cc, const char *flags,
                  const char *source, const char *output,
                  TurboCJobOptions options, uint64_t now_ms) {
  if (!output)
    return TURBO_C_INVALID_ARGUMENT;
  return turbo_c_job_start_verb_(job, cc, flags, NULL, source, output, options,
                                 now_ms);
}

/* Spawns OpenCode CLI without mutating the parent IDE environment or creating
 * predictable /tmp paths. When using default opencode, a child-scoped Python
 * wrapper creates an isolated TemporaryDirectory and child environment. */
static inline TurboCResult turbo_c_ed_job_start(TurboCJob *job, const char *bin,
                                                const char *model,
                                                const char *prompt,
                                                TurboCJobOptions options,
                                                uint64_t now_ms) {
  static const char py_ed_cli[] =
      "import os, sys, tempfile, subprocess\n"
      "bin_path, model, prompt = sys.argv[1:4]\n"
      "env = os.environ.copy()\n"
      "env['OPENCODE_CONFIG_CONTENT'] = "
      "'{\"snapshot\":false,\"lsp\":false,\"small_model\":\"opencode/"
      "deepseek-v4.1-flash-free\",\"agent\":{\"build\":{\"tools\":{\"bash\":"
      "false,\"edit\":false,\"write\":false,\"patch\":false,\"Read\":false,"
      "\"read\":false,\"glob\":false,\"grep\":false,\"list\":false,\"task\":"
      "false,\"todowrite\":false,\"webfetch\":false,\"websearch\":false,"
      "\"codesearch\":false,\"skill\":false}}}}'\n"
      "with tempfile.TemporaryDirectory(prefix='timui-ed-') as tmp:\n"
      "  ed = os.path.join(tmp, 'empty'); os.makedirs(ed, mode=0o700, "
      "exist_ok=True)\n"
      "  env['XDG_CONFIG_HOME'] = ed\n"
      "  sys.exit(subprocess.run([bin_path, 'run', '--pure', '--dir', ed, "
      "'--title', 'Ed', '-m', model, prompt], env=env).returncode)\n";
  int custom_bin = bin && bin[0] != '\0';
  const char *resolved_bin = custom_bin ? bin : "opencode";
  const char *resolved_model =
      model && model[0] ? model : "opencode/deepseek-v4.1-flash-free";
  if (!prompt || !prompt[0])
    return TURBO_C_INVALID_ARGUMENT;
  if (custom_bin) {
    char *argv[] = {(char *)resolved_bin, (char *)"run", (char *)"--title",
                    (char *)"Ed",         (char *)"-m",  (char *)resolved_model,
                    (char *)prompt,       NULL};
    return turbo_c_spawn_argv_(job, argv, options, now_ms);
  }
  char *py_args[] = {(char *)resolved_bin, (char *)resolved_model,
                     (char *)prompt};
  return turbo_c_spawn_python_(job, py_ed_cli, py_args, 3, options, now_ms);
}

/* Performs HTTP LLM queries via Python's stdlib urllib.request with strictly
 * positional sys.argv arguments. No sh -c, no eval. api_key_env is an
 * environment-variable NAME, strictly: argv carries that name and never a
 * resolved secret, and a configured value that does not currently name a set
 * variable refuses the query before any helper spawns. */
static inline TurboCResult
turbo_c_ed_http_start(TurboCJob *job, const char *provider,
                      const char *endpoint, const char *model,
                      const char *api_key_env, const char *prompt,
                      TurboCJobOptions options, uint64_t now_ms) {
  static const char py_ed_http[] =
      "import os, sys, json, shutil, subprocess, urllib.request, urllib.error\n"
      "mode, ep, mod, key_spec, prompt = sys.argv[1:6]\n"
      "sys_msg = ('You are Ed, a Socratic educational programming tutor inside "
      "a Borland-style retro terminal IDE (timui.h). Keep replies brief (1-3 "
      "short sentences) and follow the IDE facts in the user prompt.')\n"
      "if ep.startswith('simplex:') or mode == 'simplex':\n"
      "  room = (ep[8:] if ep.startswith('simplex:') else ep).lstrip('/') or "
      "'c11'; tag = room if room.startswith('#') else ('#' + room); sb = "
      "shutil.which('simplex-chat')\n"
      "  if not sb:\n"
      "    print(f\"SimpleX Chat client 'simplex-chat' is not installed or "
      "running locally. To connect to language chatroom '{tag}', install "
      "simplex-chat and start the daemon.\"); sys.exit(0)\n"
      "  try:\n"
      "    r = subprocess.run([sb, '-e', f'@{room} {prompt}'], "
      "capture_output=True, text=True, timeout=15)\n"
      "    print((r.stdout or r.stderr).strip() or f'Sent to {tag}.')\n"
      "  except Exception as e: print(f'SimpleX Chat error: {e}')\n"
      "  sys.exit(0)\n"
      "k = os.environ.get(key_spec, '') if key_spec else ''\n"
      "if mode == 'opencode-go' and not k:\n"
      "  try: k = json.load(open(os.path.expanduser("
      "'~/.local/share/opencode/auth.json'))).get('opencode', {}).get('key', "
      "'')\n"
      "  except Exception: pass\n"
      "headers = {'Content-Type': 'application/json', 'User-Agent': "
      "'opencode/1.19.0'}\n"
      "if mode == 'anthropic':\n"
      "  headers.update({'x-api-key': k, 'anthropic-version': '2023-06-01'}); "
      "body = {'model': mod, 'max_tokens': 4096, 'system': sys_msg, "
      "'messages': [{'role': 'user', 'content': prompt}]}\n"
      "else:\n"
      "  headers['Authorization'] = 'Bearer ' + k\n"
      "  if mode == 'opencode-go': headers.update({'x-opencode-session': "
      "'ses_timui_ed', 'x-opencode-client': 'cli'})\n"
      "  body = {'model': mod, 'messages': [{'role': 'system', 'content': "
      "sys_msg}, {'role': 'user', 'content': prompt}]}\n"
      "req = urllib.request.Request(ep, data=json.dumps(body).encode('utf-8'), "
      "headers=headers, method='POST')\n"
      "try:\n"
      "  with urllib.request.urlopen(req, timeout=45) as resp: raw = "
      "resp.read().decode('utf-8', errors='replace')\n"
      "except urllib.error.HTTPError as e: raw = e.read().decode('utf-8', "
      "errors='replace')\n"
      "except Exception as e: print(str(e)); sys.exit(1)\n"
      "try:\n"
      "  d = json.loads(raw)\n"
      "  if mode == 'anthropic' and isinstance(d.get('content'), list) and "
      "d['content']: print(d['content'][0].get('text', ''))\n"
      "  elif 'choices' in d and d['choices']: "
      "print(d['choices'][0].get('message', {}).get('content', ''))\n"
      "  else: err = d.get('error', {}); print(err.get('message', str(d)) if "
      "isinstance(err, dict) else str(err))\n"
      "except Exception: print(raw)\n";
  const char *bin = getenv("TIMUI_ED_BIN");
  const char *ep_in = endpoint && endpoint[0] ? endpoint : "";
  const char *env_prov = getenv("TIMUI_ED_PROVIDER");
  const char *resolved_prov =
      provider && provider[0]
          ? provider
          : (env_prov && env_prov[0] ? env_prov : "opencode");
  const char *cli_bin = (bin && bin[0]) ? bin : NULL;
  bool force_cli = cli_bin != NULL;

  if (!prompt || !prompt[0])
    return TURBO_C_INVALID_ARGUMENT;
  if (!force_cli && (!strncmp(ep_in, "cli:", 4) || !strcmp(ep_in, "cli") ||
                     !strcmp(ep_in, "opencode"))) {
    force_cli = true;
    cli_bin = !strncmp(ep_in, "cli:", 4) ? ep_in + 4 : NULL;
    while (cli_bin && *cli_bin == ' ')
      ++cli_bin;
  } else if (!force_cli && strstr(ep_in, "opencode.ai") != NULL &&
             (!model || !model[0] || strstr(model, "-free") != NULL ||
              strstr(model, "big-pickle") != NULL)) {
    /* OpenCode's free tier (e.g. opencode/deepseek-v4.1-flash-free) requires
     * the OpenCode CLI rather than direct HTTP calls to opencode.ai. */
    force_cli = true;
  }

  int is_simplex =
      !strncmp(ep_in, "simplex:", 8) || !strcmp(resolved_prov, "simplex");
  int is_http_ep =
      !strncmp(ep_in, "http://", 7) || !strncmp(ep_in, "https://", 8);
  int is_opencode_go = !strcmp(resolved_prov, "opencode-go") ||
                       (model && !strncmp(model, "opencode-go/", 12)) ||
                       (is_http_ep && strstr(ep_in, "opencode.ai") != NULL);
  int is_anthropic = !strcmp(resolved_prov, "anthropic") ||
                     (is_http_ep && strstr(ep_in, "/v1/messages") != NULL &&
                      strstr(ep_in, "/chat/completions") == NULL);

  if (!force_cli && (is_simplex || is_opencode_go || is_anthropic ||
                     is_http_ep || !strcmp(resolved_prov, "openai"))) {
    const char *mode_str = is_simplex       ? "simplex"
                           : is_opencode_go ? "opencode-go"
                           : is_anthropic   ? "anthropic"
                                            : "openai";
    const char *resolved_ep =
        is_simplex       ? (ep_in[0] ? ep_in : "simplex://c11")
        : is_http_ep     ? ep_in
        : is_opencode_go ? "https://opencode.ai/zen/go/v1/chat/completions"
        : is_anthropic   ? "https://api.anthropic.com/v1/messages"
                         : "https://api.openai.com/v1/chat/completions";
    const char *resolved_mod =
        is_simplex ? (model && model[0] ? model : "simplex")
        : is_opencode_go
            ? (model && !strncmp(model, "opencode-go/", 12) ? model + 12
               : model && !strncmp(model, "opencode/", 9)   ? model + 9
               : model && model[0]                          ? model
                                   : "deepseek-v4.1-flash-free")
        : model && model[0] ? model
        : is_anthropic      ? "claude-3-5-sonnet-20241022"
                            : "gpt-4o";
    const char *resolved_key = api_key_env && api_key_env[0] ? api_key_env
                               : is_simplex                  ? "SIMPLEX_TOKEN"
                               : is_opencode_go ? "OPENCODE_API_KEY"
                               : is_anthropic   ? "ANTHROPIC_API_KEY"
                                                : "OPENAI_API_KEY";
    /* The configured value is an environment-variable NAME, strictly. When it
     * does not currently name a set variable, refuse before any spawn so a
     * pasted literal key never travels in this child's argv. Browser stubs
     * never spawn and keep their unsupported outcome. */
#ifndef TURBO_C_NO_HOST
    if (api_key_env && api_key_env[0] && !getenv(api_key_env))
      return TURBO_C_INVALID_ARGUMENT;
#endif
    char *py_args[] = {(char *)mode_str, (char *)resolved_ep,
                       (char *)resolved_mod, (char *)resolved_key,
                       (char *)prompt};
    return turbo_c_spawn_python_(job, py_ed_http, py_args, 5, options, now_ms);
  }

  return turbo_c_ed_job_start(job, (cli_bin && cli_bin[0]) ? cli_bin : NULL,
                              model, prompt, options, now_ms);
}

/* Validates cc (or $CC if NULL) with turbo_c_command_parse (rejecting shell
 * metacharacters) and launches debugger_bin (default lldb) via python3 inside a
 * private TemporaryDirectory without a shell. Never executes the compiled
 * binary directly if the debugger is unavailable. */
static inline TurboCResult
turbo_c_debug_step_start_lang(TurboCJob *job, const char *cc,
                              const char *debugger_bin, const char *source_path,
                              size_t stop_line, int step_count, bool step_into,
                              TurboCJobOptions options, uint64_t now_ms) {
  static const char py_dbg[] =
      "import os, sys, re, shutil, tempfile, subprocess\n"
      "dbg_bin, src, line, steps, step_cmd = sys.argv[1:6]\n"
      "if not shutil.which(dbg_bin):\n"
      "  print(f'Debugger error: {dbg_bin} not found in PATH'); sys.exit(1)\n"
      "with tempfile.TemporaryDirectory(prefix='timui-dbg-') as tmp:\n"
      "  bp = os.path.join(tmp, 'a.out')\n"
      "  c = subprocess.run(sys.argv[6:] + [src, '-o', bp], "
      "stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)\n"
      "  if c.returncode != 0: sys.stdout.write(c.stdout); "
      "sys.exit(c.returncode)\n"
      "  cmd = [dbg_bin, '--batch', '-o', f'b {line}', '-o', 'r'] + "
      "['-o', step_cmd] * max(0, int(steps)) + ['-o', 'frame variable', '-o', "
      "'bt 3', bp]\n"
      "  r = subprocess.run(cmd, stdout=subprocess.PIPE, "
      "stderr=subprocess.STDOUT, text=True)\n"
      "  pat = re.compile(r'(frame #|stop reason|\\([a-zA-Z0-9_ *]+\\) "
      "[a-zA-Z0-9_]+ =|->|Process .* exited)')\n"
      "  for ln in [l for l in r.stdout.splitlines() if pat.search(l)][:12]: "
      "print(ln)\n";
  const char *dbg = debugger_bin && debugger_bin[0] ? debugger_bin : "lldb";
  TurboCCommand command;
  TurboCResult r;
  char line_arg[32], steps_arg[32];
  char source_operand[TURBO_C_PATH_BYTES + 3u];
  char *py_args[TURBO_C_ARGC_MAX + 6u];
  size_t i;

  if (!job || !turbo_c_path_valid_(source_path))
    return TURBO_C_INVALID_ARGUMENT;
  r = turbo_c_command_parse(cc, "-g -O0", &command);
  if (r != TURBO_C_OK)
    return r;

  (void)snprintf(line_arg, sizeof line_arg, "%zu",
                 stop_line > 0 ? stop_line : 1u);
  (void)snprintf(steps_arg, sizeof steps_arg, "%d",
                 step_count > 0 ? step_count : 0);
  char *base_args[] = {
      (char *)dbg, (char *)turbo_c_path_operand_(source_path, source_operand),
      line_arg, steps_arg,
      (char *)(step_into ? "thread step-in" : "thread step-over")};
  memcpy(py_args, base_args, sizeof base_args);
  for (i = 0; i < command.argc; ++i)
    py_args[5u + i] = command.bytes + command.offsets[i];
  return turbo_c_spawn_python_(job, py_dbg, py_args, 5u + command.argc, options,
                               now_ms);
}

static inline TurboCResult
turbo_c_debug_step_start(TurboCJob *job, const char *source_path,
                         size_t stop_line, int step_count, int step_into,
                         TurboCJobOptions options, uint64_t now_ms) {
  return turbo_c_debug_step_start_lang(job, NULL, "lldb", source_path,
                                       stop_line, step_count, step_into != 0,
                                       options, now_ms);
}

/* Queries LSP server via JSON-RPC over stdio using 0-based line and 0-based
 * UTF-16 character offset (`line0`, `utf16_col0`), matching the LSP 3.17
 * Position specification, or collects `textDocument/publishDiagnostics` when
 * `mode` is `"diag"`. Defaults to clangd and C language ID when null or empty.
 * Diag output drops diagnostics naming the empty-translation-unit rule: clangd
 * 21.x emits that warning content-independently for the sample headers. The
 * filter lives in this presentation layer because the adapter owns the server
 * invocation; a repo-level .clangd cannot be assumed on user machines and
 * would also mask genuine empty-TU diagnostics while editing. Both print
 * loops below apply the same predicate. Non-clangd servers (e.g. CABOL's
 * cabol-lsp, language id "cabol") are spawned bare with no C fallback flags
 * and no cc diagnostics: both C-only paths key strictly on the clangd
 * basename / "c" language id, so other servers never fall into them.
 */
static inline TurboCResult turbo_c_lsp_query_start_lang_buf_(
    TurboCJob *job, const char *lsp_bin, const char *lang_id, const char *mode,
    const char *source_path, size_t line0, size_t utf16_col0,
    const char *buf_text, TurboCJobOptions options, uint64_t now_ms) {
  static const char py_lsp_a[] =
      "import sys, os, json, select, subprocess, urllib.parse\n"
      "b_bin, lid, mode = sys.argv[1:4]; path, ln0, col0 = "
      "os.path.abspath(sys.argv[4]), int(sys.argv[5]), int(sys.argv[6])\n"
      "ov = sys.argv[7] if len(sys.argv) > 7 and sys.argv[7] else None\n"
      "uri = 'file://' + urllib.parse.quote(path); root = 'file://' + "
      "urllib.parse.quote(os.path.dirname(path))\n"
      "try: txt = ov if ov is not None else open(path, 'r', "
      "errors='replace').read()\n"
      "except Exception: txt = ov or ''\n"
      "def cc_diag():\n"
      "  if mode != 'diag' or lid != 'c': return\n"
      "  try:\n"
      "    r = subprocess.run([os.environ.get('CC','cc'), '-std=c11', '-Wall', "
      "'-Wextra', '-pedantic', '-fsyntax-only', '-x', 'c', '-'], "
      "input=txt.encode('utf-8'), stdout=subprocess.PIPE, "
      "stderr=subprocess.STDOUT, timeout=3)\n"
      "    for l in r.stdout.decode('utf-8', "
      "errors='replace').replace('<stdin>:', path + ':').splitlines():\n"
      "      if (': error:' in l or ': warning:' in l or ': fatal error:' in "
      "l) "
      "and 'empty translation unit' not in l and 'empty-translation-unit' not "
      "in l: print(l)\n"
      "  except Exception: pass\n"
      "try:\n"
      "  cmd = [b_bin, '--log=error', '--background-index=false'] if "
      "os.path.basename(b_bin) == 'clangd' else [b_bin]\n"
      "  p = subprocess.Popen(cmd, stdin=subprocess.PIPE, "
      "stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)\n"
      "except Exception: cc_diag(); sys.exit(0 if mode == 'diag' else 1)\n"
      "def send(m):\n"
      "  b = json.dumps({'jsonrpc':'2.0', **m}).encode()\n"
      "  p.stdin.write(f'Content-Length: {len(b)}\\r\\n\\r\\n'.encode('ascii') "
      "+ b); p.stdin.flush()\n"
      "def recv():\n"
      "  cl = 0\n"
      "  if not select.select([p.stdout], [], [], 0.8 if mode == 'diag' else "
      "2.0)[0]: return None\n"
      "  while True:\n"
      "    h = p.stdout.readline().decode('ascii', errors='replace').strip()\n"
      "    if not h: break\n"
      "    if h.lower().startswith('content-length:'): cl = "
      "int(h.split(':',1)[1].strip())\n"
      "  return json.loads(p.stdout.read(cl).decode('utf-8', "
      "errors='replace')) if cl > 0 else None\n";
  static const char py_lsp_b[] =
      "def u16b(s, l0, c0):\n"
      "  ls = s.splitlines(keepends=True); o = sum(len(l.encode('utf-8')) for "
      "l in ls[:l0])\n"
      "  if l0 < len(ls):\n"
      "    u = 0\n"
      "    for c in ls[l0]:\n"
      "      if u >= c0 or c in ('\\r', '\\n'): break\n"
      "      u += 2 if ord(c) > 0xFFFF else 1; o += len(c.encode('utf-8'))\n"
      "  return o\n"
      "iopt = {'fallbackFlags':['-std=c11','-Wall','-Wextra','-pedantic']} if "
      "lid == 'c' else {}\n"
      "send({'id':1,'method':'initialize','params':{'processId':None,'rootUri':"
      "root,'initializationOptions':iopt,'capabilities':{}}})\n"
      "recv(); send({'method':'initialized','params':{}})\n"
      "send({'method':'textDocument/didOpen','params':{'textDocument':{'uri':"
      "uri,'languageId':lid,'version':1,'text':txt}}})\n"
      "if mode not in ('diag', 'fix'):\n"
      "  m = 'textDocument/hover' if mode == 'hover' else "
      "'textDocument/definition'\n"
      "  send({'id':2,'method':m,'params':{'textDocument':{'uri':uri},"
      "'position':{'line':ln0,'character':col0}}})\n"
      "got = False\n"
      "for _ in range(20):\n"
      "  r = recv()\n"
      "  if not r: break\n"
      "  if mode in ('diag', 'fix') and r.get('method') == "
      "'textDocument/publishDiagnostics':\n"
      "    got = True; ds = r.get('params', {}).get('diagnostics', [])\n"
      "    if mode == 'diag':\n"
      "      for d in ds:\n"
      "        raw = d.get('message') or ''\n"
      "        if 'empty translation unit' in raw or 'empty-translation-unit' "
      "in raw: continue\n"
      "        st = d.get('range', {}).get('start', {}); sev = 'error' if "
      "d.get('severity', 1) == 1 else 'warning'\n"
      "        msg = raw.splitlines()[0].strip() if raw else 'issue'\n"
      "        print(f\"{path}:{st.get('line',0)+1}:{st.get('character',0)+1}: "
      "{sev}: {msg}\")\n"
      "      break\n"
      "    rd = [d for d in ds if "
      "abs(d.get('range',{}).get('start',{}).get('line',-99) - ln0) <= 1] or "
      "ds\n"
      "    rg = rd[0]['range'] if rd else "
      "{'start':{'line':ln0,'character':col0},'end':{'line':ln0,'character':"
      "col0}}\n"
      "    send({'id':2,'method':'textDocument/codeAction','params':{"
      "'textDocument':{'uri':uri},'range':rg,'context':{'diagnostics':rd}}})\n"
      "  if mode != 'diag' and r.get('id') == 2:\n"
      "    res = r.get('result')\n"
      "    if mode == 'fix' and isinstance(res, list):\n"
      "      for a in res:\n"
      "        t = (a.get('title') or 'Quick fix').splitlines()[0].strip()\n"
      "        we = a.get('edit') or (a.get('arguments',[{}])[0] if "
      "a.get('arguments') else {})\n"
      "        ch = we.get('changes',{}) if isinstance(we, dict) else {}\n"
      "        es = ch.get(uri) or (next(iter(ch.values())) if ch else [])\n"
      "        if es:\n"
      "          e = es[0]; rg = e['range']; sb = u16b(txt, "
      "rg['start']['line'], rg['start']['character']); eb = u16b(txt, "
      "rg['end']['line'], rg['end']['character'])\n"
      "          "
      "sys.stdout.write(f\"FIX:{sb}:{eb}:{t}\\n{e.get('newText','')}\"); "
      "sys.stdout.flush(); break\n"
      "    elif mode == 'hover' and isinstance(res, dict):\n"
      "      c = res.get('contents', {}); v = c.get('value', '') if "
      "isinstance(c, dict) else str(c)\n"
      "      ls = [l.strip() for l in v.splitlines() if l.strip() and not "
      "l.strip().startswith(('```','---'))]\n"
      "      if ls: print(' | '.join(ls[:3]))\n"
      "    elif mode == 'def' and res:\n"
      "      loc = res[0] if isinstance(res, list) else res; u = "
      "loc.get('uri', ''); ln = loc.get('range', {}).get('start', "
      "{}).get('line', 0)\n"
      "      print(f\"DEF:{urllib.parse.unquote(u[7:]) if "
      "u.startswith('file://') else path}:{ln+1}\")\n"
      "    break\n"
      "try: p.kill()\n"
      "except Exception: pass\n"
      "if mode == 'diag' and not got: cc_diag()\n";
  const char *bin = (lsp_bin && lsp_bin[0]) ? lsp_bin : "clangd";
  const char *lang = (lang_id && lang_id[0]) ? lang_id : "c";
  if (!mode || !mode[0] || !turbo_c_path_valid_(source_path))
    return TURBO_C_INVALID_ARGUMENT;

  char py_lsp[sizeof py_lsp_a + sizeof py_lsp_b];
  memcpy(py_lsp, py_lsp_a, sizeof py_lsp_a - 1u);
  memcpy(py_lsp + sizeof py_lsp_a - 1u, py_lsp_b, sizeof py_lsp_b);
  char line_arg[32], col_arg[32];
  (void)snprintf(line_arg, sizeof line_arg, "%zu", line0);
  (void)snprintf(col_arg, sizeof col_arg, "%zu", utf16_col0);
  char *py_args[] = {(char *)bin,
                     (char *)lang,
                     (char *)mode,
                     (char *)source_path,
                     line_arg,
                     col_arg,
                     (char *)(buf_text ? buf_text : "")};
  return turbo_c_spawn_python_(job, py_lsp, py_args, 7, options, now_ms);
}

static inline TurboCResult turbo_c_lsp_query_start_lang(
    TurboCJob *job, const char *lsp_bin, const char *lang_id, const char *mode,
    const char *source_path, size_t line0, size_t utf16_col0,
    TurboCJobOptions options, uint64_t now_ms) {
  return turbo_c_lsp_query_start_lang_buf_(job, lsp_bin, lang_id, mode,
                                           source_path, line0, utf16_col0, NULL,
                                           options, now_ms);
}

static inline uint64_t turbo_c_add_ms_(uint64_t now, uint64_t delta) {
  return now > UINT64_MAX - delta ? UINT64_MAX : now + delta;
}
static inline void turbo_c_stop_(TurboCJob *job, TurboCJobOutcome outcome,
                                 uint64_t now) {
#ifdef TURBO_C_NO_HOST
  /* A web session cannot own a process. Do not turn stale bookkeeping into
   * a fabricated child lifecycle or issue process-group signals. */
  (void)job;
  (void)outcome;
  (void)now;
#else
  job->state = TURBO_C_JOB_STOPPING;
  job->outcome = outcome;
  job->kill_deadline_ms = turbo_c_add_ms_(now, job->options.kill_grace_ms);
  job->drain_deadline_ms =
      turbo_c_add_ms_(job->kill_deadline_ms, job->options.kill_grace_ms);
  if (kill(-job->pid, SIGTERM) < 0 && errno != ESRCH && !job->error_number)
    job->error_number = errno;
#endif
}
static inline TurboCResult turbo_c_job_cancel(TurboCJob *job, uint64_t now_ms) {
  if (!job || job->state == TURBO_C_JOB_IDLE || now_ms < job->last_now_ms)
    return TURBO_C_INVALID_ARGUMENT;
  job->last_now_ms = now_ms;
  if (job->state == TURBO_C_JOB_RUNNING)
    turbo_c_stop_(job, TURBO_C_JOB_CANCELLED, now_ms);
#ifdef TURBO_C_NO_HOST
  if (job->state == TURBO_C_JOB_PENDING_HOST) {
    job->state = TURBO_C_JOB_DONE;
    job->outcome = TURBO_C_JOB_CANCELLED;
  }
#endif
  return TURBO_C_OK;
}
static inline void turbo_c_drain_(TurboCJob *job) {
#ifndef TURBO_C_NO_HOST
  char bytes[4096];
  size_t budget = TURBO_C_DRAIN_BYTES;
  while (job->pipe_fd >= 0 && budget) {
    ssize_t n = read(job->pipe_fd, bytes,
                     budget < sizeof bytes ? budget : sizeof bytes);
    if (n > 0) {
      size_t count = (size_t)n,
             available = job->options.output_limit - job->output_len;
      size_t keep = count < available ? count : available;
      memcpy(job->output + job->output_len, bytes, keep);
      job->output_len += keep;
      job->output[job->output_len] = 0;
      budget -= count;
      if (keep < count) {
        size_t dropped = count - keep;
        job->truncated = 1;
        job->discarded_bytes = dropped > SIZE_MAX - job->discarded_bytes
                                   ? SIZE_MAX
                                   : job->discarded_bytes + dropped;
      }
    } else if (!n) {
      turbo_c_close_fd_(&job->pipe_fd);
      job->pipe_eof = 1;
    } else {
      if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        job->error_number = errno;
        turbo_c_close_fd_(&job->pipe_fd);
      }
      break;
    }
  }
#else
  (void)job;
#endif
}
/* Each call has a fixed read budget and only nonblocking child observation.
 * WNOWAIT holds the leader's PID until group cleanup: no reused-PGID signal.
 * Ordinary completion also cleans remaining compiler helpers before reaping.
 * SIGKILL may not complete promptly for an OS-stalled child; BUSY ownership
 * remains explicit instead of discarding its PID or blocking the UI. */
static inline TurboCResult turbo_c_job_poll(TurboCJob *job, uint64_t now_ms) {
#ifdef TURBO_C_NO_HOST
  if (!job || job->state == TURBO_C_JOB_IDLE || now_ms < job->last_now_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state == TURBO_C_JOB_DONE)
    return TURBO_C_OK;
#ifdef TURBO_C_WEB_TOOL_HOST
  if (job->state == TURBO_C_JOB_PENDING_HOST) {
    job->last_now_ms = now_ms;
    if (now_ms >= job->deadline_ms) {
      job->state = TURBO_C_JOB_DONE;
      job->outcome = TURBO_C_JOB_TIMED_OUT;
    }
    return TURBO_C_OK;
  }
#endif
  return TURBO_C_UNSUPPORTED;
#else
  siginfo_t info;
  int status;
  pid_t waited;
  if (!job || job->state == TURBO_C_JOB_IDLE || now_ms < job->last_now_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state == TURBO_C_JOB_DONE)
    return TURBO_C_OK;
  job->last_now_ms = now_ms;
  turbo_c_drain_(job);
  memset(&info, 0, sizeof info);
  if (waitid(P_PID, (id_t)job->pid, &info, WEXITED | WNOHANG | WNOWAIT) < 0) {
    if (errno == EINTR)
      return TURBO_C_OK;
    job->error_number = errno;
    /* External reaping breaches sole ownership. Stop using the unpinned PID. */
    if (errno == ECHILD) {
      turbo_c_close_fd_(&job->pipe_fd);
      job->pid = 0;
      job->state = TURBO_C_JOB_DONE;
      job->outcome = TURBO_C_JOB_IO_FAILED;
      job->truncated = 1;
      return TURBO_C_IO_ERROR;
    }
  } else if (info.si_pid == job->pid) {
    job->leader_exited = 1;
    if (info.si_code == CLD_EXITED)
      job->exit_code = info.si_status;
    else
      job->term_signal = info.si_status;
  }
  if (job->state == TURBO_C_JOB_RUNNING) {
    if (job->error_number)
      turbo_c_stop_(job, TURBO_C_JOB_IO_FAILED, now_ms);
    else if (job->leader_exited)
      turbo_c_stop_(job, TURBO_C_JOB_EXITED, now_ms);
    else if (now_ms >= job->deadline_ms)
      turbo_c_stop_(job, TURBO_C_JOB_TIMED_OUT, now_ms);
  }
  if (job->state == TURBO_C_JOB_STOPPING && now_ms >= job->kill_deadline_ms &&
      !job->kill_sent) {
    if (kill(-job->pid, SIGKILL) < 0 && errno != ESRCH && !job->error_number)
      job->error_number = errno;
    job->kill_sent = 1;
  }
  if (job->kill_sent && now_ms >= job->drain_deadline_ms && job->pipe_fd >= 0) {
    turbo_c_close_fd_(&job->pipe_fd);
    job->truncated = 1;
  }
  if (job->kill_sent && job->leader_exited && job->pipe_fd < 0) {
    waited = waitpid(job->pid, &status, WNOHANG);
    if (waited == job->pid) {
      if (WIFEXITED(status))
        job->exit_code = WEXITSTATUS(status);
      if (WIFSIGNALED(status))
        job->term_signal = WTERMSIG(status);
      job->pid = 0;
      job->state = TURBO_C_JOB_DONE;
    } else if (waited < 0 && errno != EINTR) {
      job->error_number = errno;
      job->outcome = TURBO_C_JOB_IO_FAILED;
      job->pid = 0;
      job->state = TURBO_C_JOB_DONE;
      return TURBO_C_IO_ERROR;
    }
  }
  return TURBO_C_OK;
#endif
}
/* Return the next scheduling deadline; keep normal live jobs polling for
 * output as well. Do not busy-loop once a deadline has already been handled. */
static inline uint64_t turbo_c_job_deadline(const TurboCJob *job) {
  uint64_t poll, boundary = UINT64_MAX;
  if (!job || job->state == TURBO_C_JOB_IDLE || job->state == TURBO_C_JOB_DONE)
    return UINT64_MAX;
  poll = turbo_c_add_ms_(job->last_now_ms, 16);
  if (job->state == TURBO_C_JOB_RUNNING)
    boundary = job->deadline_ms;
  else if (!job->kill_sent)
    boundary = job->kill_deadline_ms;
  else if (job->pipe_fd >= 0)
    boundary = job->drain_deadline_ms;
  return boundary < poll ? boundary : poll;
}
static inline TurboCResult turbo_c_job_release(TurboCJob *job) {
  if (!job)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state == TURBO_C_JOB_RUNNING || job->state == TURBO_C_JOB_STOPPING ||
      job->pid > 0)
    return TURBO_C_BUSY;
#ifdef TURBO_C_NO_HOST
  /* Web jobs never own descriptors; discard only the inert bookkeeping. */
  *job = TURBO_C_JOB_INIT;
#else
  turbo_c_close_fd_(&job->pipe_fd);
  *job = TURBO_C_JOB_INIT;
#endif
  return TURBO_C_OK;
}

static inline void turbo_c_job_reset(TurboCJob *job, uint64_t now_ms) {
  if (!job)
    return;
  if (job->state != TURBO_C_JOB_IDLE)
    (void)turbo_c_job_cancel(job, now_ms);
  if (job->state == TURBO_C_JOB_DONE)
    (void)turbo_c_job_release(job);
}

#ifndef TURBO_C_SAVE_WRITE
#define TURBO_C_SAVE_WRITE write
#endif
#ifndef TURBO_C_SAVE_CLOSE
#define TURBO_C_SAVE_CLOSE close
#endif
#ifndef TURBO_C_SAVE_RENAME
#define TURBO_C_SAVE_RENAME rename
#endif
/* Snapshot bytes borrow only during this synchronous sample effect. Success
 * identifies exactly what was renamed; the app validates identity before
 * marking saved. Refusal preserves the receipt and never marks a document.
 * Existing regular files preserve ordinary mode bits; new files use 0600.
 * Symlinks/other target types refuse. Path resolution is not a concurrent
 * filesystem compare-and-swap; this sample makes no crash-durability promise.
 * On the supported POSIX hosts, close errors refuse the save. Do not retry:
 * POSIX.1-2017 leaves descriptor state unspecified for EINTR/EIO, and a retry
 * could close a reused descriptor. Unlink the temp path without publishing it.
 */
static inline TurboCResult
turbo_c_save_snapshot(const char *path, const TurboCSaveSnapshot *snapshot,
                      TurboCSaveReceipt *receipt) {
  char temporary[TURBO_C_PATH_BYTES + 32u];
  const unsigned char *bytes;
  struct stat info;
  mode_t mode = 0600;
  int fd = -1, old = -1, n, saved_errno;
  size_t done = 0;
  if (!turbo_c_path_valid_(path) || !snapshot || !receipt ||
      (!snapshot->bytes && snapshot->len))
    return TURBO_C_INVALID_ARGUMENT;
  if (lstat(path, &info) == 0) {
    if (!S_ISREG(info.st_mode))
      return TURBO_C_UNSUPPORTED;
    /* NONBLOCK prevents a raced FIFO from blocking before the second type
     * check (borland_sample_file.h:39-56); regular files ignore the flag. */
    old = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (old < 0)
      return TURBO_C_IO_ERROR;
    if (fstat(old, &info) < 0) {
      turbo_c_close_fd_(&old);
      return TURBO_C_IO_ERROR;
    }
    if (!S_ISREG(info.st_mode)) {
      /* The lstat→open race swapped in a special file: refuse it as
       * unsupported rather than parking the frame on a FIFO read. */
      turbo_c_close_fd_(&old);
      return TURBO_C_UNSUPPORTED;
    }
    mode = info.st_mode & 0777;
    if (close(old) < 0)
      return TURBO_C_IO_ERROR;
  } else if (errno != ENOENT)
    return TURBO_C_IO_ERROR;
  n = snprintf(temporary, sizeof temporary, "%s.timui-XXXXXX", path);
  if (n < 0 || (size_t)n >= sizeof temporary)
    return TURBO_C_LIMIT;
  fd = mkstemp(temporary);
  if (fd < 0)
    return TURBO_C_IO_ERROR;
  if (fchmod(fd, mode) < 0)
    goto failed;
  bytes = (const unsigned char *)snapshot->bytes;
  while (done < snapshot->len) {
    size_t remaining = snapshot->len - done;
    ssize_t written = TURBO_C_SAVE_WRITE(fd, bytes + done,
                                         remaining < 4096 ? remaining : 4096);
    if (written < 0) {
      if (errno == EINTR)
        continue;
      goto failed;
    }
    if (!written) {
      errno = EIO;
      goto failed;
    }
    done += (size_t)written;
  }
  if (TURBO_C_SAVE_CLOSE(fd) < 0) {
    fd = -1;
    goto failed;
  }
  fd = -1;
  if (TURBO_C_SAVE_RENAME(temporary, path) < 0)
    goto failed;
  *receipt = (TurboCSaveReceipt){snapshot->document_id, snapshot->generation,
                                 snapshot->revision, snapshot->request_id};
  return TURBO_C_OK;
failed:
  saved_errno = errno;
  turbo_c_close_fd_(&fd);
  (void)unlink(temporary);
  errno = saved_errno;
  return TURBO_C_IO_ERROR;
}
static inline void turbo_c_remove_tree_(const char *path, unsigned depth) {
  struct stat info;
  DIR *dir;
  struct dirent *entry;
  if (!path || !path[0] || depth > 8u || lstat(path, &info) != 0)
    return;
  if (!S_ISDIR(info.st_mode)) {
    (void)unlink(path);
    return;
  }
  dir = opendir(path);
  if (dir) {
    while ((entry = readdir(dir)) != NULL) {
      char child[TURBO_C_PATH_BYTES];
      int n;
      if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
        continue;
      n = snprintf(child, sizeof child, "%s/%s", path, entry->d_name);
      if (n > 0 && (size_t)n < sizeof child)
        turbo_c_remove_tree_(child, depth + 1u);
    }
    (void)closedir(dir);
  }
  (void)rmdir(path);
}

#ifndef TURBO_C_NO_HOST
/* Clipboard helpers run synchronously inside the frame loop, so every read,
 * write and wait shares one monotonic deadline. An overrun applies the job
 * kill discipline (SIGTERM, bounded grace, SIGKILL, reap) and yields the
 * distinct TIMED_OUT outcome; the public wrappers surface it like any other
 * clipboard failure, and no child is left unreaped. */
#define TURBO_C_CLIPBOARD_TIMEOUT_MS 2000u
#define TURBO_C_CLIPBOARD_KILL_GRACE_MS 250u
typedef enum {
  TURBO_C_CLIPBOARD_OK,
  TURBO_C_CLIPBOARD_FAILED,
  TURBO_C_CLIPBOARD_TIMED_OUT
} TurboCClipboardResult;
static inline uint64_t turbo_c_clipboard_now_ms_(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
    return UINT64_MAX; /* every deadline is already due: fail bounded */
  return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}
static inline pid_t turbo_c_clipboard_spawn_(int pfd[2], bool write_mode) {
  pid_t pid;
  if (pipe(pfd) < 0)
    return -1;
  pid = fork();
  if (pid < 0) {
    turbo_c_close_fds_(pfd, 2);
    return -1;
  }
  if (pid == 0) {
    int null_fd;
    (void)setpgid(0, 0);
    null_fd = open("/dev/null", write_mode ? O_WRONLY : O_RDWR);
    (void)close(pfd[write_mode ? 1 : 0]);
    (void)dup2(pfd[write_mode ? 0 : 1],
               write_mode ? STDIN_FILENO : STDOUT_FILENO);
    if (null_fd >= 0) {
      (void)dup2(null_fd, write_mode ? STDOUT_FILENO : STDIN_FILENO);
      (void)dup2(null_fd, STDERR_FILENO);
      if (null_fd > STDERR_FILENO)
        (void)close(null_fd);
    }
    (void)close(pfd[write_mode ? 0 : 1]);
    char *const cmds[4][5] = {{(char *)(write_mode ? "pbcopy" : "pbpaste")},
                              {(char *)(write_mode ? "wl-copy" : "wl-paste"),
                               (char *)(write_mode ? NULL : "--no-newline")},
                              {(char *)"xclip", (char *)"-selection",
                               (char *)"clipboard",
                               (char *)(write_mode ? "-in" : "-out")},
                              {(char *)"xsel", (char *)"--clipboard",
                               (char *)(write_mode ? "--input" : "--output")}};
    for (size_t i = 0; i < 4; ++i)
      (void)execvp(cmds[i][0], cmds[i]);
    _exit(127);
  }
  /* Both sides race for the group handoff; EACCES here means the child's own
   * call already won before its exec. The group signal is what lets the kill
   * discipline reach exec'ed helpers and their children. */
  (void)setpgid(pid, pid);
  (void)close(pfd[write_mode ? 0 : 1]);
  return pid;
}

/* Stop a helper with the adapter's kill discipline: SIGTERM to the process
 * group and the pid, one bounded grace, then SIGKILL and a blocking reap.
 * The direct pid signal covers a helper whose group handoff lost the fork
 * race. After SIGKILL the blocking wait returns promptly, so this never
 * leaves the child unreaped. */
static inline void turbo_c_clipboard_reap_(pid_t pid) {
  uint64_t now = turbo_c_clipboard_now_ms_();
  uint64_t kill_deadline =
      turbo_c_add_ms_(now, TURBO_C_CLIPBOARD_KILL_GRACE_MS);
  int status = 0;
  (void)kill(-pid, SIGTERM);
  (void)kill(pid, SIGTERM);
  while (now < kill_deadline) {
    pid_t waited = waitpid(pid, &status, WNOHANG);
    uint64_t remaining;
    if (waited == pid)
      return;
    if (waited < 0 && errno != EINTR)
      return;
    remaining = kill_deadline - now;
    (void)poll(NULL, 0, remaining > 16u ? 16 : (int)remaining);
    now = turbo_c_clipboard_now_ms_();
  }
  (void)kill(-pid, SIGKILL);
  (void)kill(pid, SIGKILL);
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
}

/* Observe the helper without ever blocking past deadline_ms; a helper still
 * alive at the deadline goes through the kill discipline and reports the
 * distinct TIMED_OUT outcome. */
static inline TurboCClipboardResult
turbo_c_clipboard_wait_(pid_t pid, uint64_t deadline_ms) {
  for (;;) {
    int status = 0;
    pid_t waited = waitpid(pid, &status, WNOHANG);
    uint64_t now, remaining;
    if (waited == pid)
      return WIFEXITED(status) && WEXITSTATUS(status) == 0
                 ? TURBO_C_CLIPBOARD_OK
                 : TURBO_C_CLIPBOARD_FAILED;
    if (waited < 0 && errno != EINTR)
      return TURBO_C_CLIPBOARD_FAILED; /* nothing left to own */
    now = turbo_c_clipboard_now_ms_();
    if (now >= deadline_ms) {
      turbo_c_clipboard_reap_(pid);
      return TURBO_C_CLIPBOARD_TIMED_OUT;
    }
    remaining = deadline_ms - now;
    (void)poll(NULL, 0, remaining > 16u ? 16 : (int)remaining);
  }
}

static inline bool turbo_c_clipboard_copy(const char *src, size_t len) {
  TurboCClipboardResult result = TURBO_C_CLIPBOARD_OK;
  uint64_t start = turbo_c_clipboard_now_ms_(), deadline_ms;
  int pfd[2] = {-1, -1};
  pid_t pid;
  size_t off = 0;
  if (!src || len == 0)
    return false;
  if (start == UINT64_MAX)
    return false; /* a dead monotonic clock fails closed, never unbounded */
  deadline_ms = turbo_c_add_ms_(start, TURBO_C_CLIPBOARD_TIMEOUT_MS);
  pid = turbo_c_clipboard_spawn_(pfd, true);
  if (pid < 0)
    return false;
  if (turbo_c_pipe_fd_(&pfd[1], 1) < 0)
    result = TURBO_C_CLIPBOARD_FAILED;
  while (result == TURBO_C_CLIPBOARD_OK && off < len) {
    struct pollfd out = {pfd[1], POLLOUT, 0};
    uint64_t now = turbo_c_clipboard_now_ms_(), remaining;
    int timeout_ms;
    ssize_t written;
    if (now >= deadline_ms) {
      result = TURBO_C_CLIPBOARD_TIMED_OUT;
      break;
    }
    remaining = deadline_ms - now;
    timeout_ms = remaining > 1000u ? 1000 : (int)remaining;
    if (poll(&out, 1, timeout_ms) < 0) {
      if (errno != EINTR) {
        result = TURBO_C_CLIPBOARD_FAILED;
        break;
      }
      continue;
    }
    if (!out.revents)
      continue; /* poll slice elapsed; the loop head re-checks the deadline */
    written = write(pfd[1], src + off, len - off);
    if (written < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        continue;
      result = TURBO_C_CLIPBOARD_FAILED;
      break;
    }
    if (!written) {
      result = TURBO_C_CLIPBOARD_FAILED;
      break;
    }
    off += (size_t)written;
  }
  turbo_c_close_fd_(&pfd[1]);
  if (result == TURBO_C_CLIPBOARD_OK)
    result = turbo_c_clipboard_wait_(pid, deadline_ms);
  else
    turbo_c_clipboard_reap_(pid);
  return result == TURBO_C_CLIPBOARD_OK;
}

static inline size_t turbo_c_clipboard_paste(char *dst, size_t cap) {
  const char *env_clip = getenv("TIMUI_CLIPBOARD_TEXT");
  TurboCClipboardResult result = TURBO_C_CLIPBOARD_OK;
  uint64_t start = turbo_c_clipboard_now_ms_(), deadline_ms;
  int pfd[2] = {-1, -1};
  pid_t pid;
  size_t total = 0;
  if (!dst || cap < 2)
    return 0;
  dst[0] = '\0';
  if (env_clip && env_clip[0]) {
    size_t elen = strlen(env_clip);
    if (elen >= cap)
      elen = cap - 1u;
    memcpy(dst, env_clip, elen);
    dst[elen] = '\0';
    return elen;
  }
  if (start == UINT64_MAX)
    return 0; /* a dead monotonic clock fails closed, never unbounded */
  deadline_ms = turbo_c_add_ms_(start, TURBO_C_CLIPBOARD_TIMEOUT_MS);
  pid = turbo_c_clipboard_spawn_(pfd, false);
  if (pid < 0)
    return 0;
  if (turbo_c_pipe_fd_(&pfd[0], 1) < 0)
    result = TURBO_C_CLIPBOARD_FAILED;
  while (result == TURBO_C_CLIPBOARD_OK && total + 1u < cap) {
    struct pollfd in = {pfd[0], POLLIN, 0};
    uint64_t now = turbo_c_clipboard_now_ms_(), remaining;
    int timeout_ms;
    ssize_t received;
    if (now >= deadline_ms) {
      result = TURBO_C_CLIPBOARD_TIMED_OUT;
      break;
    }
    remaining = deadline_ms - now;
    timeout_ms = remaining > 1000u ? 1000 : (int)remaining;
    if (poll(&in, 1, timeout_ms) < 0) {
      if (errno != EINTR) {
        result = TURBO_C_CLIPBOARD_FAILED;
        break;
      }
      continue;
    }
    if (!in.revents)
      continue; /* poll slice elapsed; the loop head re-checks the deadline */
    received = read(pfd[0], dst + total, (cap - 1u) - total);
    if (received < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        continue;
      result = TURBO_C_CLIPBOARD_FAILED;
      break;
    }
    if (!received)
      break; /* EOF: the bounded wait decides the outcome */
    total += (size_t)received;
  }
  turbo_c_close_fd_(&pfd[0]);
  if (result == TURBO_C_CLIPBOARD_OK)
    result = turbo_c_clipboard_wait_(pid, deadline_ms);
  else
    turbo_c_clipboard_reap_(pid);
  if (result != TURBO_C_CLIPBOARD_OK) {
    dst[0] = '\0';
    return 0;
  }
  dst[total] = '\0';
  return total;
}
#else
static inline bool turbo_c_clipboard_copy(const char *src, size_t len) {
  (void)src;
  (void)len;
  return false;
}
static inline size_t turbo_c_clipboard_paste(char *dst, size_t cap) {
  if (dst && cap)
    dst[0] = '\0';
  return 0;
}
#endif
#endif
