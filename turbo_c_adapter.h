/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TURBO_C_ADAPTER_H
#define TIMUI_TURBO_C_ADAPTER_H
/* Sample-only POSIX adapters, independent of the library. Primary contracts:
 * https://pubs.opengroup.org/onlinepubs/9799919799/functions/posix_spawn.html
 * https://pubs.opengroup.org/onlinepubs/9699919799/functions/V2_chap02.html
 * https://pubs.opengroup.org/onlinepubs/9799919799/functions/rename.html
 *
 * CC is an argv expression, never a shell program. Argument safety is not a
 * sandbox: the selected compiler runs with the application's permissions.
 * The UI must keep polling at the returned deadline and drain/cancel on exit.
 * It owns the PID until release succeeds; no other code may reap this child.
 * A process deliberately leaving its group is outside this sample's scope.
 * Captured output is untrusted text: paint controls as printable text through
 * the UI, never write these bytes directly to the terminal.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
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
  TURBO_C_JOB_DONE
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
/* NULL selects $CC, defaulting to cc when unset/empty. Flags are explicit,
 * not read from an ambient shell. Quotes/backslashes only group literal
 * bytes; operators, substitutions, newlines and incomplete syntax refuse. */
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
/* Returns immediately after spawn; stdout/stderr share one captured stream.
 * No borrowed argument or filename is retained after this call. */
static inline TurboCResult
turbo_c_job_start(TurboCJob *job, const char *cc, const char *flags,
                  const char *source, const char *output,
                  TurboCJobOptions options, uint64_t now_ms) {
  TurboCCommand command;
  TurboCJob value = TURBO_C_JOB_INIT;
  TurboCResult r;
  char *argv[TURBO_C_ARGC_MAX + 4u];
  char source_operand[TURBO_C_PATH_BYTES + 3u];
  char output_operand[TURBO_C_PATH_BYTES + 3u];
  int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  sigset_t empty, defaults;
  size_t i;
  extern char **environ;
  if (!job || !turbo_c_path_valid_(source) || !turbo_c_path_valid_(output) ||
      !options.timeout_ms || !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms ||
      now_ms + options.timeout_ms > UINT64_MAX - options.kill_grace_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE)
    return TURBO_C_BUSY;
  r = turbo_c_command_parse(cc, flags, &command);
  if (r != TURBO_C_OK)
    return r;
  for (i = 0; i < command.argc; ++i)
    argv[i] = command.bytes + command.offsets[i];
  argv[i++] = (char *)turbo_c_path_operand_(source, source_operand);
  argv[i++] = (char *)"-o";
  argv[i++] = (char *)turbo_c_path_operand_(output, output_operand);
  argv[i] = NULL;
  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
      turbo_c_pipe_fd_(&fds[1], 0) < 0) {
    error = errno;
    goto failed;
  }
  error = posix_spawn_file_actions_init(&actions);
  if (error)
    goto failed;
  actions_ready = 1;
  error = posix_spawnattr_init(&attr);
  if (error)
    goto failed;
  attr_ready = 1;
  if (sigemptyset(&empty) || sigemptyset(&defaults) ||
      sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
      sigaddset(&defaults, SIGPIPE)) {
    error = errno;
    goto failed;
  }
  error = posix_spawnattr_setpgroup(&attr, 0);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigmask(&attr, &empty);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigdefault(&attr, &defaults);
  if (error)
    goto failed;
  error = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP |
                                              POSIX_SPAWN_SETSIGMASK |
                                              POSIX_SPAWN_SETSIGDEF);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                           O_RDONLY, 0);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[0]);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[1]);
  if (error)
    goto failed;
  error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv, environ);
  if (error)
    goto failed;
  (void)posix_spawn_file_actions_destroy(&actions);
  (void)posix_spawnattr_destroy(&attr);
  (void)close(fds[1]);
  value.pipe_fd = fds[0];
  value.state = TURBO_C_JOB_RUNNING;
  *job = value;
  return TURBO_C_OK;
failed:
  if (actions_ready)
    (void)posix_spawn_file_actions_destroy(&actions);
  if (attr_ready)
    (void)posix_spawnattr_destroy(&attr);
  if (fds[0] >= 0)
    (void)close(fds[0]);
  if (fds[1] >= 0)
    (void)close(fds[1]);
  value.error_number = error;
  value.pid = 0;
  value.state = TURBO_C_JOB_DONE;
  value.outcome = TURBO_C_JOB_IO_FAILED;
  *job = value;
  return TURBO_C_SPAWN_FAILED;
}
static inline TurboCResult turbo_c_ed_job_start(TurboCJob *job, const char *bin,
                                                const char *model,
                                                const char *prompt,
                                                TurboCJobOptions options,
                                                uint64_t now_ms) {
  char *argv[12];
  int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  sigset_t empty, defaults;
  TurboCJob value = TURBO_C_JOB_INIT;
  extern char **environ;
  int custom_bin = bin && bin[0] != '\0';
  const char *resolved_bin = custom_bin ? bin : "opencode";
  const char *resolved_model =
      model && model[0] ? model : "opencode/deepseek-v4.1-flash-free";
  if (!job || !prompt || !prompt[0] || !options.timeout_ms ||
      !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE && job->state != TURBO_C_JOB_DONE)
    return TURBO_C_BUSY;
  (void)setenv(
      "OPENCODE_CONFIG_CONTENT",
      "{\"snapshot\":false,\"lsp\":false,\"small_model\":\"opencode/"
      "deepseek-v4.1-flash-free\",\"agent\":{\"build\":{\"tools\":{\"bash\":"
      "false,\"edit\":false,\"write\":false,\"patch\":false,\"Read\":false,"
      "\"read\":false,\"glob\":false,\"grep\":false,\"list\":false,\"task\":"
      "false,\"todowrite\":false,\"webfetch\":false,\"websearch\":false,"
      "\"codesearch\":false,\"skill\":false}}}}",
      1);
  if (!custom_bin) {
    const char *home = getenv("HOME");
    (void)mkdir("/tmp/timui-ed-empty", 0700);
    (void)mkdir("/tmp/timui-ed-data", 0700);
    (void)mkdir("/tmp/timui-ed-data/opencode", 0700);
    if (home && home[0]) {
      char src[512];
      (void)snprintf(src, sizeof src, "%s/.local/share/opencode/auth.json",
                     home);
      (void)symlink(src, "/tmp/timui-ed-data/opencode/auth.json");
      (void)snprintf(src, sizeof src, "%s/.local/share/opencode/account.json",
                     home);
      (void)symlink(src, "/tmp/timui-ed-data/opencode/account.json");
    }
    (void)setenv("XDG_DATA_HOME", "/tmp/timui-ed-data", 1);
    (void)setenv("XDG_CONFIG_HOME", "/tmp/timui-ed-empty", 1);
    argv[0] = (char *)resolved_bin;
    argv[1] = (char *)"run";
    argv[2] = (char *)"--pure";
    argv[3] = (char *)"--dir";
    argv[4] = (char *)"/tmp/timui-ed-empty";
    argv[5] = (char *)"--title";
    argv[6] = (char *)"Ed";
    argv[7] = (char *)"-m";
    argv[8] = (char *)resolved_model;
    argv[9] = (char *)prompt;
    argv[10] = NULL;
  } else {
    argv[0] = (char *)resolved_bin;
    argv[1] = (char *)"run";
    argv[2] = (char *)"--title";
    argv[3] = (char *)"Ed";
    argv[4] = (char *)"-m";
    argv[5] = (char *)resolved_model;
    argv[6] = (char *)prompt;
    argv[7] = NULL;
  }
  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
      turbo_c_pipe_fd_(&fds[1], 0) < 0) {
    error = errno;
    goto failed;
  }
  error = posix_spawn_file_actions_init(&actions);
  if (error)
    goto failed;
  actions_ready = 1;
  error = posix_spawnattr_init(&attr);
  if (error)
    goto failed;
  attr_ready = 1;
  if (sigemptyset(&empty) || sigemptyset(&defaults) ||
      sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
      sigaddset(&defaults, SIGPIPE)) {
    error = errno;
    goto failed;
  }
  error = posix_spawnattr_setpgroup(&attr, 0);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigmask(&attr, &empty);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigdefault(&attr, &defaults);
  if (error)
    goto failed;
  error = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP |
                                              POSIX_SPAWN_SETSIGMASK |
                                              POSIX_SPAWN_SETSIGDEF);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                           O_RDONLY, 0);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[0]);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[1]);
  if (error)
    goto failed;
  error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv, environ);
  if (error)
    goto failed;
  (void)posix_spawn_file_actions_destroy(&actions);
  (void)posix_spawnattr_destroy(&attr);
  (void)close(fds[1]);
  value.pipe_fd = fds[0];
  value.state = TURBO_C_JOB_RUNNING;
  *job = value;
  return TURBO_C_OK;
failed:
  if (actions_ready)
    (void)posix_spawn_file_actions_destroy(&actions);
  if (attr_ready)
    (void)posix_spawnattr_destroy(&attr);
  if (fds[0] >= 0)
    (void)close(fds[0]);
  if (fds[1] >= 0)
    (void)close(fds[1]);
  value.error_number = error;
  value.pid = 0;
  value.state = TURBO_C_JOB_DONE;
  value.outcome = TURBO_C_JOB_IO_FAILED;
  *job = value;
  return TURBO_C_SPAWN_FAILED;
}
static inline TurboCResult
turbo_c_ed_http_start(TurboCJob *job, const char *provider,
                      const char *endpoint, const char *model,
                      const char *api_key_env, const char *prompt,
                      TurboCJobOptions options, uint64_t now_ms) {
  const char *bin = getenv("TIMUI_ED_BIN");
  if (bin && bin[0])
    return turbo_c_ed_job_start(job, bin, model, prompt, options, now_ms);

  const char *ep_in = endpoint && endpoint[0] ? endpoint : "";
  if (!strncmp(ep_in, "cli:", 4) || !strcmp(ep_in, "cli") ||
      !strcmp(ep_in, "opencode")) {
    const char *cli_bin = !strncmp(ep_in, "cli:", 4) ? ep_in + 4 : NULL;
    while (cli_bin && *cli_bin == ' ')
      ++cli_bin;
    return turbo_c_ed_job_start(job, (cli_bin && cli_bin[0]) ? cli_bin : NULL,
                                model, prompt, options, now_ms);
  }

  const char *resolved_prov = provider && provider[0] ? provider : "opencode";
  int is_http_ep =
      !strncmp(ep_in, "http://", 7) || !strncmp(ep_in, "https://", 8);
  int is_opencode_go = !strcmp(resolved_prov, "opencode-go") ||
                       (model && !strncmp(model, "opencode-go/", 12)) ||
                       (is_http_ep && strstr(ep_in, "opencode.ai") != NULL);
  int is_anthropic = !strcmp(resolved_prov, "anthropic") ||
                     (is_http_ep && strstr(ep_in, "/v1/messages") != NULL &&
                      strstr(ep_in, "/chat/completions") == NULL);

  if (is_opencode_go || is_anthropic || is_http_ep ||
      !strcmp(resolved_prov, "openai")) {
    char script[2048];
    const char *resolved_ep =
        is_http_ep       ? ep_in
        : is_opencode_go ? "https://opencode.ai/zen/go/v1/chat/completions"
        : is_anthropic   ? "https://api.anthropic.com/v1/messages"
                         : "https://api.openai.com/v1/chat/completions";
    const char *resolved_mod =
        is_opencode_go
            ? (model && !strncmp(model, "opencode-go/", 12) ? model + 12
               : model && !strncmp(model, "opencode/", 9)   ? model + 9
               : model && model[0]                          ? model
                                   : "deepseek-v4.1-flash")
        : model && model[0] ? model
        : is_anthropic      ? "claude-3-5-sonnet-20241022"
                            : "gpt-4o";
    const char *resolved_key = api_key_env && api_key_env[0] ? api_key_env
                               : is_opencode_go ? "OPENCODE_API_KEY"
                               : is_anthropic   ? "ANTHROPIC_API_KEY"
                                                : "OPENAI_API_KEY";

    if (is_opencode_go) {
      (void)snprintf(
          script, sizeof script,
          "K=\"$(eval \"echo \\${%s:-}\")\"\n"
          "if [ -z \"$K\" ]; then K=\"%s\"; fi\n"
          "if [ \"$K\" = \"OPENCODE_API_KEY\" ] || [ \"$K\" = "
          "\"OPENAI_API_KEY\" ] || [ -z \"$K\" ]; then\n"
          "  if [ -f \"$HOME/.local/share/opencode/auth.json\" ]; then\n"
          "    K=$(python3 -c 'import json,os; "
          "d=json.load(open(os.path.expanduser(\"~/.local/share/opencode/"
          "auth.json\"))); print(d.get(\"opencode\",{}).get(\"key\",\"\"))' "
          "2>/dev/null)\n"
          "  fi\n"
          "fi\n"
          "B=$(python3 -c 'import sys, json; print(json.dumps({\"model\": "
          "sys.argv[1], \"messages\": [{\"role\": \"user\", \"content\": "
          "sys.argv[2]}]}))' \"%s\" \"$1\" 2>/dev/null)\n"
          "curl -sS --max-time 45 -H \"Content-Type: application/json\" -H "
          "\"Authorization: Bearer $K\" -H \"x-opencode-session: "
          "ses_timui_ed\" \"%s\" -d \"$B\" | "
          "python3 -c 'import sys, json; d=json.load(sys.stdin); "
          "print(d[\"choices\"][0][\"message\"][\"content\"]) if \"choices\" "
          "in d else print(d.get(\"error\", {}).get(\"message\", str(d)))' "
          "2>/dev/null",
          resolved_key, resolved_key, resolved_mod, resolved_ep);
    } else if (is_anthropic) {
      (void)snprintf(
          script, sizeof script,
          "K=\"$(eval \"echo \\${%s:-}\")\"\n"
          "if [ -z \"$K\" ] && [ \"%s\" != \"ANTHROPIC_API_KEY\" ]; then "
          "K=\"%s\"; fi\n"
          "B=$(python3 -c 'import sys, json; print(json.dumps({\"model\": "
          "sys.argv[1], \"max_tokens\": 4096, \"messages\": [{\"role\": "
          "\"user\", \"content\": sys.argv[2]}]}))' \"%s\" \"$1\" "
          "2>/dev/null)\n"
          "curl -sS --max-time 45 -H \"Content-Type: application/json\" -H "
          "\"x-api-key: $K\" -H \"anthropic-version: 2023-06-01\" \"%s\" -d "
          "\"$B\" | "
          "python3 -c 'import sys, json; d=json.load(sys.stdin); "
          "print(d[\"content\"][0][\"text\"]) if \"content\" in d and "
          "isinstance(d[\"content\"], list) and len(d[\"content\"]) > 0 else "
          "print(d.get(\"error\", {}).get(\"message\", str(d)))' 2>/dev/null",
          resolved_key, resolved_key, resolved_key, resolved_mod, resolved_ep);
    } else {
      (void)snprintf(
          script, sizeof script,
          "K=\"$(eval \"echo \\${%s:-}\")\"\n"
          "if [ -z \"$K\" ] && [ \"%s\" != \"OPENAI_API_KEY\" ] && [ \"%s\" != "
          "\"OPENCODE_API_KEY\" ]; then K=\"%s\"; fi\n"
          "B=$(python3 -c 'import sys, json; print(json.dumps({\"model\": "
          "sys.argv[1], \"messages\": [{\"role\": \"user\", \"content\": "
          "sys.argv[2]}]}))' \"%s\" \"$1\" 2>/dev/null)\n"
          "curl -sS --max-time 45 -H \"Content-Type: application/json\" -H "
          "\"Authorization: Bearer $K\" \"%s\" -d \"$B\" | "
          "python3 -c 'import sys, json; d=json.load(sys.stdin); "
          "print(d[\"choices\"][0][\"message\"][\"content\"]) if \"choices\" "
          "in d else print(d.get(\"error\", {}).get(\"message\", str(d)))' "
          "2>/dev/null",
          resolved_key, resolved_key, resolved_key, resolved_key, resolved_mod,
          resolved_ep);
    }

    char *argv[6];
    int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    sigset_t empty, defaults;
    TurboCJob value = TURBO_C_JOB_INIT;
    extern char **environ;

    if (!job || !prompt || !prompt[0] || !options.timeout_ms ||
        !options.kill_grace_ms || !options.output_limit ||
        options.output_limit > TURBO_C_OUTPUT_BYTES ||
        now_ms > UINT64_MAX - options.timeout_ms)
      return TURBO_C_INVALID_ARGUMENT;
    if (job->state != TURBO_C_JOB_IDLE && job->state != TURBO_C_JOB_DONE)
      return TURBO_C_BUSY;

    argv[0] = (char *)"sh";
    argv[1] = (char *)"-c";
    argv[2] = script;
    argv[3] = (char *)"sh";
    argv[4] = (char *)prompt;
    argv[5] = NULL;

    value.options = options;
    value.deadline_ms = now_ms + options.timeout_ms;
    value.last_now_ms = now_ms;
    if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
        turbo_c_pipe_fd_(&fds[1], 0) < 0) {
      error = errno;
      goto failed;
    }
    error = posix_spawn_file_actions_init(&actions);
    if (error)
      goto failed;
    actions_ready = 1;
    error = posix_spawnattr_init(&attr);
    if (error)
      goto failed;
    attr_ready = 1;
    if (sigemptyset(&empty) || sigemptyset(&defaults) ||
        sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
        sigaddset(&defaults, SIGPIPE)) {
      error = errno;
      goto failed;
    }
    error = posix_spawnattr_setpgroup(&attr, 0);
    if (error)
      goto failed;
    error = posix_spawnattr_setsigmask(&attr, &empty);
    if (error)
      goto failed;
    error = posix_spawnattr_setsigdefault(&attr, &defaults);
    if (error)
      goto failed;
    error = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP |
                                                POSIX_SPAWN_SETSIGMASK |
                                                POSIX_SPAWN_SETSIGDEF);
    if (error)
      goto failed;
    error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO,
                                             "/dev/null", O_RDONLY, 0);
    if (error)
      goto failed;
    error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    if (error)
      goto failed;
    error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
    if (error)
      goto failed;
    error = posix_spawn_file_actions_addclose(&actions, fds[0]);
    if (error)
      goto failed;
    error = posix_spawn_file_actions_addclose(&actions, fds[1]);
    if (error)
      goto failed;
    error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv, environ);
    if (error)
      goto failed;
    (void)posix_spawn_file_actions_destroy(&actions);
    (void)posix_spawnattr_destroy(&attr);
    (void)close(fds[1]);
    value.pipe_fd = fds[0];
    value.state = TURBO_C_JOB_RUNNING;
    *job = value;
    return TURBO_C_OK;
  failed:
    if (actions_ready)
      (void)posix_spawn_file_actions_destroy(&actions);
    if (attr_ready)
      (void)posix_spawnattr_destroy(&attr);
    if (fds[0] >= 0)
      (void)close(fds[0]);
    if (fds[1] >= 0)
      (void)close(fds[1]);
    value.error_number = error;
    value.pid = 0;
    value.state = TURBO_C_JOB_DONE;
    value.outcome = TURBO_C_JOB_IO_FAILED;
    *job = value;
    return TURBO_C_SPAWN_FAILED;
  }

  const char *resolved_mod =
      model && model[0] ? model : "opencode/deepseek-v4.1-flash-free";
  return turbo_c_ed_job_start(job, bin, resolved_mod, prompt, options, now_ms);
}

static inline TurboCResult
turbo_c_debug_step_start(TurboCJob *job, const char *source_path,
                         size_t stop_line, int step_count, int step_into,
                         TurboCJobOptions options, uint64_t now_ms) {
  char script[2048];
  char line_arg[32], steps_arg[32];
  char *argv[8];
  int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  sigset_t empty, defaults;
  TurboCJob value = TURBO_C_JOB_INIT;
  extern char **environ;

  if (!job || !source_path || !source_path[0] || !options.timeout_ms ||
      !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE && job->state != TURBO_C_JOB_DONE)
    return TURBO_C_BUSY;

  (void)snprintf(line_arg, sizeof line_arg, "%zu",
                 stop_line > 0 ? stop_line : 1u);
  (void)snprintf(steps_arg, sizeof steps_arg, "%d",
                 step_count > 0 ? step_count : 0);
  (void)snprintf(
      script, sizeof script,
      "SRC=\"$1\"; LINE=\"$2\"; STEPS=\"$3\"; BIN=\"/tmp/timui-dbg-$$\"\n"
      "trap 'rm -rf \"$BIN\" \"$BIN.dSYM\"' EXIT\n"
      "${CC:-cc} -g -O0 \"$SRC\" -o \"$BIN\" 2>&1 || exit 1\n"
      "if command -v lldb >/dev/null 2>&1; then\n"
      "  STEP_ARGS=\"\"\n"
      "  i=0\n"
      "  while [ \"$i\" -lt \"$STEPS\" ]; do\n"
      "    STEP_ARGS=\"$STEP_ARGS -o '%s'\"\n"
      "    i=$((i + 1))\n"
      "  done\n"
      "  eval \"lldb --batch -o 'b $LINE' -o 'r' $STEP_ARGS -o 'frame "
      "variable' "
      "-o 'bt 3' \\\"$BIN\\\"\" 2>&1 | "
      "grep -E '(frame #|stop reason|\\([a-zA-Z0-9_ *]+\\) [a-zA-Z0-9_]+ =|->|"
      "Process .* exited)' | head -n 12\n"
      "else\n"
      "  \"$BIN\" 2>&1 | head -n 10\n"
      "fi\n",
      step_into ? "thread step-in" : "thread step-over");

  argv[0] = (char *)"sh";
  argv[1] = (char *)"-c";
  argv[2] = script;
  argv[3] = (char *)"sh";
  argv[4] = (char *)source_path;
  argv[5] = line_arg;
  argv[6] = steps_arg;
  argv[7] = NULL;

  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
      turbo_c_pipe_fd_(&fds[1], 0) < 0) {
    error = errno;
    goto failed;
  }
  error = posix_spawn_file_actions_init(&actions);
  if (error)
    goto failed;
  actions_ready = 1;
  error = posix_spawnattr_init(&attr);
  if (error)
    goto failed;
  attr_ready = 1;
  if (sigemptyset(&empty) || sigemptyset(&defaults) ||
      sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
      sigaddset(&defaults, SIGPIPE)) {
    error = errno;
    goto failed;
  }
  error = posix_spawnattr_setpgroup(&attr, 0);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigmask(&attr, &empty);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigdefault(&attr, &defaults);
  if (error)
    goto failed;
  error = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP |
                                              POSIX_SPAWN_SETSIGMASK |
                                              POSIX_SPAWN_SETSIGDEF);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                           O_RDONLY, 0);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[0]);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[1]);
  if (error)
    goto failed;
  error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv, environ);
  if (error)
    goto failed;
  (void)posix_spawn_file_actions_destroy(&actions);
  (void)posix_spawnattr_destroy(&attr);
  (void)close(fds[1]);
  value.pipe_fd = fds[0];
  value.state = TURBO_C_JOB_RUNNING;
  *job = value;
  return TURBO_C_OK;
failed:
  if (actions_ready)
    (void)posix_spawn_file_actions_destroy(&actions);
  if (attr_ready)
    (void)posix_spawnattr_destroy(&attr);
  if (fds[0] >= 0)
    (void)close(fds[0]);
  if (fds[1] >= 0)
    (void)close(fds[1]);
  value.error_number = error;
  value.pid = 0;
  value.state = TURBO_C_JOB_DONE;
  value.outcome = TURBO_C_JOB_IO_FAILED;
  *job = value;
  return TURBO_C_SPAWN_FAILED;
}

static inline TurboCResult
turbo_c_lsp_query_start(TurboCJob *job, const char *mode,
                        const char *source_path, size_t line, size_t col,
                        TurboCJobOptions options, uint64_t now_ms) {
  static const char py_lsp[] =
      "import sys, os, json, subprocess, urllib.parse\n"
      "mode, path, line, col = sys.argv[1], os.path.abspath(sys.argv[2]), "
      "int(sys.argv[3]), int(sys.argv[4])\n"
      "uri = 'file://' + urllib.parse.quote(path)\n"
      "root = 'file://' + urllib.parse.quote(os.path.dirname(path))\n"
      "try:\n"
      "  text = open(path, 'r', errors='replace').read()\n"
      "  p = subprocess.Popen(['clangd', '--log=error', "
      "'--background-index=false'], stdin=subprocess.PIPE, "
      "stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)\n"
      "except Exception:\n"
      "  sys.exit(1)\n"
      "def send(msg):\n"
      "  b = json.dumps(msg).encode('utf-8')\n"
      "  p.stdin.write(f'Content-Length: {len(b)}\\r\\n\\r\\n'.encode('ascii') "
      "+ b)\n"
      "  p.stdin.flush()\n"
      "def recv():\n"
      "  cl = 0\n"
      "  while True:\n"
      "    h = p.stdout.readline().decode('ascii', errors='replace').strip()\n"
      "    if not h: break\n"
      "    if h.lower().startswith('content-length:'): cl = "
      "int(h.split(':',1)[1].strip())\n"
      "  if cl <= 0: return None\n"
      "  return json.loads(p.stdout.read(cl).decode('utf-8', "
      "errors='replace'))\n"
      "send({'jsonrpc':'2.0','id':1,'method':'initialize','params':{'processId'"
      ":None,'rootUri':root,'capabilities':{}}})\n"
      "recv()\n"
      "send({'jsonrpc':'2.0','method':'initialized','params':{}})\n"
      "send({'jsonrpc':'2.0','method':'textDocument/didOpen','params':{"
      "'textDocument':{'uri':uri,'languageId':'c','version':1,'text':text}}})\n"
      "m = 'textDocument/hover' if mode == 'hover' else "
      "'textDocument/definition'\n"
      "send({'jsonrpc':'2.0','id':2,'method':m,'params':{'textDocument':{'uri':"
      "uri},'position':{'line':line,'character':col}}})\n"
      "for _ in range(20):\n"
      "  r = recv()\n"
      "  if not r: break\n"
      "  if r.get('id') == 2:\n"
      "    res = r.get('result')\n"
      "    if mode == 'hover' and isinstance(res, dict):\n"
      "      c = res.get('contents', {})\n"
      "      v = c.get('value', '') if isinstance(c, dict) else str(c)\n"
      "      lines = [l.strip() for l in v.splitlines() if l.strip() and not "
      "l.strip().startswith('```') and not l.strip().startswith('---')]\n"
      "      if lines: print(' | '.join(lines[:3]))\n"
      "    elif mode == 'def' and res:\n"
      "      loc = res[0] if isinstance(res, list) else res\n"
      "      u = loc.get('uri', '')\n"
      "      ln = loc.get('range', {}).get('start', {}).get('line', 0)\n"
      "      print(f'DEF:{urllib.parse.unquote(u[7:]) if "
      "u.startswith(\"file://\") else path}:{ln+1}')\n"
      "    break\n"
      "p.kill()\n";
  char line_arg[32], col_arg[32];
  char *argv[9];
  int fds[2] = {-1, -1}, error = 0, actions_ready = 0, attr_ready = 0;
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  sigset_t empty, defaults;
  TurboCJob value = TURBO_C_JOB_INIT;
  extern char **environ;

  if (!job || !mode || !source_path || !source_path[0] || !options.timeout_ms ||
      !options.kill_grace_ms || !options.output_limit ||
      options.output_limit > TURBO_C_OUTPUT_BYTES ||
      now_ms > UINT64_MAX - options.timeout_ms)
    return TURBO_C_INVALID_ARGUMENT;
  if (job->state != TURBO_C_JOB_IDLE && job->state != TURBO_C_JOB_DONE)
    return TURBO_C_BUSY;

  (void)snprintf(line_arg, sizeof line_arg, "%zu", line);
  (void)snprintf(col_arg, sizeof col_arg, "%zu", col);
  argv[0] = (char *)"python3";
  argv[1] = (char *)"-c";
  argv[2] = (char *)py_lsp;
  argv[3] = (char *)mode;
  argv[4] = (char *)source_path;
  argv[5] = line_arg;
  argv[6] = col_arg;
  argv[7] = NULL;

  value.options = options;
  value.deadline_ms = now_ms + options.timeout_ms;
  value.last_now_ms = now_ms;
  if (pipe(fds) < 0 || turbo_c_pipe_fd_(&fds[0], 1) < 0 ||
      turbo_c_pipe_fd_(&fds[1], 0) < 0) {
    error = errno;
    goto failed;
  }
  error = posix_spawn_file_actions_init(&actions);
  if (error)
    goto failed;
  actions_ready = 1;
  error = posix_spawnattr_init(&attr);
  if (error)
    goto failed;
  attr_ready = 1;
  if (sigemptyset(&empty) || sigemptyset(&defaults) ||
      sigaddset(&defaults, SIGTERM) || sigaddset(&defaults, SIGINT) ||
      sigaddset(&defaults, SIGPIPE)) {
    error = errno;
    goto failed;
  }
  error = posix_spawnattr_setpgroup(&attr, 0);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigmask(&attr, &empty);
  if (error)
    goto failed;
  error = posix_spawnattr_setsigdefault(&attr, &defaults);
  if (error)
    goto failed;
  error = posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP |
                                              POSIX_SPAWN_SETSIGMASK |
                                              POSIX_SPAWN_SETSIGDEF);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null",
                                           O_RDONLY, 0);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[0]);
  if (error)
    goto failed;
  error = posix_spawn_file_actions_addclose(&actions, fds[1]);
  if (error)
    goto failed;
  error = posix_spawnp(&value.pid, argv[0], &actions, &attr, argv, environ);
  if (error)
    goto failed;
  (void)posix_spawn_file_actions_destroy(&actions);
  (void)posix_spawnattr_destroy(&attr);
  (void)close(fds[1]);
  value.pipe_fd = fds[0];
  value.state = TURBO_C_JOB_RUNNING;
  *job = value;
  return TURBO_C_OK;
failed:
  if (actions_ready)
    (void)posix_spawn_file_actions_destroy(&actions);
  if (attr_ready)
    (void)posix_spawnattr_destroy(&attr);
  if (fds[0] >= 0)
    (void)close(fds[0]);
  if (fds[1] >= 0)
    (void)close(fds[1]);
  value.error_number = error;
  value.pid = 0;
  value.state = TURBO_C_JOB_DONE;
  value.outcome = TURBO_C_JOB_IO_FAILED;
  *job = value;
  return TURBO_C_SPAWN_FAILED;
}
static inline uint64_t turbo_c_add_ms_(uint64_t now, uint64_t delta) {
  return now > UINT64_MAX - delta ? UINT64_MAX : now + delta;
}
static inline void turbo_c_stop_(TurboCJob *job, TurboCJobOutcome outcome,
                                 uint64_t now) {
  job->state = TURBO_C_JOB_STOPPING;
  job->outcome = outcome;
  job->kill_deadline_ms = turbo_c_add_ms_(now, job->options.kill_grace_ms);
  job->drain_deadline_ms =
      turbo_c_add_ms_(job->kill_deadline_ms, job->options.kill_grace_ms);
  if (kill(-job->pid, SIGTERM) < 0 && errno != ESRCH && !job->error_number)
    job->error_number = errno;
}
static inline TurboCResult turbo_c_job_cancel(TurboCJob *job, uint64_t now_ms) {
  if (!job || job->state == TURBO_C_JOB_IDLE || now_ms < job->last_now_ms)
    return TURBO_C_INVALID_ARGUMENT;
  job->last_now_ms = now_ms;
  if (job->state == TURBO_C_JOB_RUNNING)
    turbo_c_stop_(job, TURBO_C_JOB_CANCELLED, now_ms);
  return TURBO_C_OK;
}
static inline void turbo_c_drain_(TurboCJob *job) {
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
      (void)close(job->pipe_fd);
      job->pipe_fd = -1;
      job->pipe_eof = 1;
    } else {
      if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        job->error_number = errno;
        (void)close(job->pipe_fd);
        job->pipe_fd = -1;
      }
      break;
    }
  }
}
/* Each call has a fixed read budget and only nonblocking child observation.
 * WNOWAIT holds the leader's PID until group cleanup: no reused-PGID signal.
 * Ordinary completion also cleans remaining compiler helpers before reaping.
 * SIGKILL may not complete promptly for an OS-stalled child; BUSY ownership
 * remains explicit instead of discarding its PID or blocking the UI. */
static inline TurboCResult turbo_c_job_poll(TurboCJob *job, uint64_t now_ms) {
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
      if (job->pipe_fd >= 0)
        (void)close(job->pipe_fd);
      job->pipe_fd = -1;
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
    (void)close(job->pipe_fd);
    job->pipe_fd = -1;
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
  if (job->pipe_fd >= 0)
    (void)close(job->pipe_fd);
  *job = TURBO_C_JOB_INIT;
  return TURBO_C_OK;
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
 * https://pubs.opengroup.org/onlinepubs/9699919799/functions/close.html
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
  TurboCSaveReceipt value;
  if (!turbo_c_path_valid_(path) || !snapshot || !receipt ||
      (!snapshot->bytes && snapshot->len))
    return TURBO_C_INVALID_ARGUMENT;
  if (lstat(path, &info) == 0) {
    if (!S_ISREG(info.st_mode))
      return TURBO_C_UNSUPPORTED;
    old = open(path, O_RDONLY | O_NOFOLLOW);
    if (old < 0)
      return TURBO_C_IO_ERROR;
    if (fstat(old, &info) < 0 || !S_ISREG(info.st_mode)) {
      (void)close(old);
      return TURBO_C_IO_ERROR;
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
  value.document_id = snapshot->document_id;
  value.generation = snapshot->generation;
  value.revision = snapshot->revision;
  value.request_id = snapshot->request_id;
  *receipt = value;
  return TURBO_C_OK;
failed:
  saved_errno = errno;
  if (fd >= 0)
    (void)close(fd);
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
#endif
