/* Sample-only foreground terminal runner. Call only after TimUI has closed.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_TURBO_C_RUN_ADAPTER_H
#define TIMUI_TURBO_C_RUN_ADAPTER_H
#include "turbo_c_adapter.h"
#include <termios.h>

typedef struct {
  TurboCJob job;
  int terminal_fd, exec_fd, exec_error, restored;
  unsigned char exec_bytes[sizeof(int)];
  size_t exec_used;
  pid_t foreground;
  struct termios attributes;
  char prompt[384];
  size_t prompt_len, prompt_used;
} TurboCRun;
#define TURBO_C_RUN_INIT                                                       \
  ((TurboCRun){.job = TURBO_C_JOB_INIT, .terminal_fd = -1, .exec_fd = -1})

/* The parent is in the background while the program owns the terminal. POSIX
 * permits foreground handback/termios restoration with SIGTTOU blocked. */
#ifndef TURBO_C_NO_HOST
static inline int turbo_c_run_foreground_(int fd, pid_t group) {
  sigset_t blocked, previous;
  int result, error;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGTTOU);
  if (sigprocmask(SIG_BLOCK, &blocked, &previous) < 0)
    return -1;
  result = tcsetpgrp(fd, group);
  error = errno;
  if (sigprocmask(SIG_SETMASK, &previous, NULL) < 0)
    return -1;
  errno = error;
  return result;
}
#endif
static inline TurboCResult turbo_c_run_restore_(TurboCRun *run) {
#ifdef TURBO_C_NO_HOST
  if (!run)
    return TURBO_C_INVALID_ARGUMENT;
  return run->terminal_fd < 0 ? TURBO_C_OK : TURBO_C_UNSUPPORTED;
#else
  sigset_t blocked, previous;
  int error = 0;
  if (run->restored || run->terminal_fd < 0)
    return TURBO_C_OK;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGTTOU);
  if (sigprocmask(SIG_BLOCK, &blocked, &previous) < 0)
    return TURBO_C_IO_ERROR;
  if (tcsetpgrp(run->terminal_fd, run->foreground) < 0)
    error = errno ? errno : EIO;
  if (tcsetattr(run->terminal_fd, TCSANOW, &run->attributes) < 0 && !error)
    error = errno ? errno : EIO;
  if (tcflush(run->terminal_fd, TCIFLUSH) < 0 && !error)
    error = errno ? errno : EIO;
  if (sigprocmask(SIG_SETMASK, &previous, NULL) < 0)
    error = errno ? errno : EIO;
  if (error) {
    if (!run->job.error_number)
      run->job.error_number = error;
    return TURBO_C_IO_ERROR;
  }
  run->restored = 1;
  return TURBO_C_OK;
#endif
}
/* The single-threaded sample normally ignores SIGPIPE already. Keep the gate
 * safe for independent callers too, and restore their exact disposition. */
#ifndef TURBO_C_NO_HOST
static inline int turbo_c_run_gate_(int fd) {
  struct sigaction ignored, previous;
  ssize_t count;
  int error;
  memset(&ignored, 0, sizeof ignored);
  ignored.sa_handler = SIG_IGN;
  sigemptyset(&ignored.sa_mask);
  if (sigaction(SIGPIPE, &ignored, &previous) < 0)
    return -1;
  do {
    count = write(fd, "R", 1);
  } while (count < 0 && errno == EINTR);
  error = count == 1 ? 0 : errno;
  if (sigaction(SIGPIPE, &previous, NULL) < 0)
    return -1;
  errno = error;
  return count == 1 ? 0 : -1;
}
static inline void turbo_c_run_child_error_(int fd, int error) {
  ssize_t count;
  do {
    count = write(fd, &error, sizeof error);
  } while (count < 0 && errno == EINTR);
  _exit(127);
}
#endif

/* The child cannot exec/read the terminal until the parent owns its group and
 * assigns foreground access. Exact execv has no PATH or shell fallback. */
static inline TurboCResult
turbo_c_run_start(TurboCRun *run, const char *executable, uint64_t now_ms) {
#ifdef TURBO_C_NO_HOST
  if (!run || !turbo_c_path_valid_(executable))
    return TURBO_C_INVALID_ARGUMENT;
  if (run->job.state != TURBO_C_JOB_IDLE || run->terminal_fd >= 0)
    return TURBO_C_BUSY;
  (void)now_ms;
  return TURBO_C_UNSUPPORTED;
#else
  TurboCRun value = TURBO_C_RUN_INIT;
  int gate[2] = {-1, -1}, errors[2] = {-1, -1}, error = 0;
  pid_t child;
  sigset_t blocked, previous;
  struct termios canonical;
  int masked = 0;
  if (!run || !turbo_c_path_valid_(executable))
    return TURBO_C_INVALID_ARGUMENT;
  if (run->job.state != TURBO_C_JOB_IDLE || run->terminal_fd >= 0)
    return TURBO_C_BUSY;
  value.terminal_fd = open("/dev/tty", O_RDWR | O_NOCTTY);
  if (value.terminal_fd < 0)
    return TURBO_C_UNSUPPORTED;
  value.foreground = tcgetpgrp(value.terminal_fd);
  if (value.foreground < 0 || value.foreground != getpgrp() ||
      tcgetattr(value.terminal_fd, &value.attributes) < 0 ||
      turbo_c_pipe_fd_(&value.terminal_fd, 0) < 0) {
    (void)close(value.terminal_fd);
    return TURBO_C_UNSUPPORTED;
  }
  canonical = value.attributes;
  canonical.c_lflag |= ICANON | ECHO | ISIG;
  canonical.c_iflag |= ICRNL;
  canonical.c_oflag |= OPOST;
  if (pipe(gate) < 0 || pipe(errors) < 0 || turbo_c_pipe_fd_(&gate[0], 0) < 0 ||
      turbo_c_pipe_fd_(&gate[1], 0) < 0 ||
      turbo_c_pipe_fd_(&errors[0], 1) < 0 ||
      turbo_c_pipe_fd_(&errors[1], 0) < 0 ||
      tcsetattr(value.terminal_fd, TCSANOW, &canonical) < 0 ||
      tcflush(value.terminal_fd, TCIFLUSH) < 0) {
    error = errno;
    goto failed;
  }
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGINT);
  sigaddset(&blocked, SIGTERM);
  sigaddset(&blocked, SIGHUP);
  sigaddset(&blocked, SIGQUIT);
  if (sigprocmask(SIG_BLOCK, &blocked, &previous) < 0) {
    error = errno;
    goto failed;
  }
  masked = 1;
  child = fork();
  if (child < 0) {
    error = errno;
    goto failed;
  }
  if (!child) {
    static const int defaults[] = {SIGINT,  SIGTERM, SIGHUP,  SIGQUIT, SIGPIPE,
                                   SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD};
    struct sigaction action;
    sigset_t empty;
    char permission, *argv[2] = {(char *)executable, NULL};
    ssize_t count;
    size_t i;
    (void)close(gate[1]);
    (void)close(errors[0]);
    memset(&action, 0, sizeof action);
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    for (i = 0; i < sizeof defaults / sizeof defaults[0]; ++i)
      if (sigaction(defaults[i], &action, NULL) < 0)
        turbo_c_run_child_error_(errors[1], errno);
    if (setpgid(0, 0) < 0)
      turbo_c_run_child_error_(errors[1], errno);
    for (i = 0; i < 3; ++i)
      if (dup2(value.terminal_fd, (int)i) < 0)
        turbo_c_run_child_error_(errors[1], errno);
    (void)close(value.terminal_fd);
    do {
      count = read(gate[0], &permission, 1);
    } while (count < 0 && errno == EINTR);
    if (count != 1 || permission != 'R')
      turbo_c_run_child_error_(errors[1], ECANCELED);
    (void)close(gate[0]);
    sigemptyset(&empty);
    if (sigprocmask(SIG_SETMASK, &empty, NULL) < 0)
      turbo_c_run_child_error_(errors[1], errno);
    execv(executable, argv);
    turbo_c_run_child_error_(errors[1], errno);
  }
  turbo_c_close_fd_(&gate[0]);
  turbo_c_close_fd_(&errors[1]);
  value.exec_fd = errors[0];
  errors[0] = -1;
  value.job.pid = child;
  value.job.state = TURBO_C_JOB_RUNNING;
  value.job.options = (TurboCJobOptions){UINT64_MAX, 80, TURBO_C_OUTPUT_BYTES};
  value.job.deadline_ms = UINT64_MAX;
  value.job.last_now_ms = now_ms;
  if (setpgid(child, child) < 0 ||
      turbo_c_run_foreground_(value.terminal_fd, child) < 0 ||
      turbo_c_run_gate_(gate[1]) < 0) {
    error = errno;
    value.exec_error = value.job.error_number = error;
    turbo_c_stop_(&value.job, TURBO_C_JOB_IO_FAILED, now_ms);
  }
  turbo_c_close_fd_(&gate[1]);
  *run = value;
  if (sigprocmask(SIG_SETMASK, &previous, NULL) < 0) {
    run->exec_error = run->job.error_number = errno;
    turbo_c_stop_(&run->job, TURBO_C_JOB_IO_FAILED, now_ms);
    return TURBO_C_IO_ERROR;
  }
  return error ? TURBO_C_SPAWN_FAILED : TURBO_C_OK;
failed:
  if (masked)
    (void)sigprocmask(SIG_SETMASK, &previous, NULL);
  turbo_c_close_fds_(gate, 2);
  turbo_c_close_fds_(errors, 2);
  (void)turbo_c_run_restore_(&value);
  turbo_c_close_fd_(&value.terminal_fd);
  errno = error;
  return TURBO_C_IO_ERROR;
#endif
}
/* Retain ordinary program output until acknowledgement. Prompt ticks never
 * block: /dev/tty has its own nonblocking open description, and only bounded
 * input is read. ISIG is off here so Ctrl-C returns to the IDE, not its signal
 * shutdown path. The saved terminal state is restored before reopening. */
static inline TurboCResult turbo_c_run_prompt_begin(TurboCRun *run,
                                                    const char *status) {
#ifdef TURBO_C_NO_HOST
  if (!run || !status || run->job.state != TURBO_C_JOB_DONE ||
      run->terminal_fd < 0 || !run->restored)
    return TURBO_C_INVALID_ARGUMENT;
  return TURBO_C_UNSUPPORTED;
#else
  struct termios prompt;
  int flags, length;
  if (!run || !status || run->job.state != TURBO_C_JOB_DONE ||
      run->terminal_fd < 0 || !run->restored)
    return TURBO_C_INVALID_ARGUMENT;
  length = snprintf(run->prompt, sizeof run->prompt,
                    "\r\n%s; press Enter to return to the IDE\r\n", status);
  if (length < 0 || (size_t)length >= sizeof run->prompt)
    return TURBO_C_LIMIT;
  run->prompt_len = (size_t)length;
  run->prompt_used = 0;
  prompt = run->attributes;
  prompt.c_lflag &= (tcflag_t) ~(ICANON | ECHO | ISIG);
  prompt.c_cc[VMIN] = 1;
  prompt.c_cc[VTIME] = 0;
  run->restored = 0;
  flags = fcntl(run->terminal_fd, F_GETFL, 0);
  if (flags < 0 || fcntl(run->terminal_fd, F_SETFL, flags | O_NONBLOCK) < 0 ||
      tcsetattr(run->terminal_fd, TCSANOW, &prompt) < 0)
    return TURBO_C_IO_ERROR;
  return TURBO_C_OK;
#endif
}
static inline TurboCResult turbo_c_run_prompt_poll(TurboCRun *run,
                                                   int *acknowledged) {
#ifdef TURBO_C_NO_HOST
  if (!run || !acknowledged || run->terminal_fd < 0 || !run->prompt_len)
    return TURBO_C_INVALID_ARGUMENT;
  *acknowledged = 0;
  return TURBO_C_UNSUPPORTED;
#else
  unsigned char bytes[64];
  ssize_t count;
  size_t i;
  if (!run || !acknowledged || run->terminal_fd < 0 || !run->prompt_len)
    return TURBO_C_INVALID_ARGUMENT;
  *acknowledged = 0;
  if (run->prompt_used < run->prompt_len) {
    count = write(run->terminal_fd, run->prompt + run->prompt_used,
                  run->prompt_len - run->prompt_used);
    if (count > 0)
      run->prompt_used += (size_t)count;
    else if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK &&
             errno != EINTR)
      return TURBO_C_IO_ERROR;
    if (run->prompt_used < run->prompt_len)
      return TURBO_C_OK;
  }
  count = read(run->terminal_fd, bytes, sizeof bytes);
  if (!count ||
      (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
    return TURBO_C_IO_ERROR;
  for (i = 0; count > 0 && i < (size_t)count; ++i)
    if (bytes[i] == '\r' || bytes[i] == '\n' || bytes[i] == 27 || bytes[i] == 3)
      *acknowledged = 1;
  return TURBO_C_OK;
#endif
}
static inline TurboCResult turbo_c_run_poll(TurboCRun *run, uint64_t now_ms) {
#ifdef TURBO_C_NO_HOST
  (void)now_ms;
  if (!run || run->job.state == TURBO_C_JOB_IDLE)
    return TURBO_C_INVALID_ARGUMENT;
  if (run->job.state == TURBO_C_JOB_DONE)
    return TURBO_C_OK;
  return TURBO_C_UNSUPPORTED;
#else
  siginfo_t info;
  if (!run || run->job.state == TURBO_C_JOB_IDLE)
    return TURBO_C_INVALID_ARGUMENT;
  if (run->exec_fd >= 0) {
    ssize_t count = read(run->exec_fd, run->exec_bytes + run->exec_used,
                         sizeof(int) - run->exec_used);
    if (count > 0) {
      run->exec_used += (size_t)count;
      if (run->exec_used == sizeof(int)) {
        memcpy(&run->exec_error, run->exec_bytes, sizeof(int));
        run->job.error_number = run->exec_error;
        turbo_c_close_fd_(&run->exec_fd);
      }
    } else if (!count ||
               (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
      if (count < 0 || run->exec_used)
        run->exec_error = run->job.error_number = count < 0 ? errno : EIO;
      turbo_c_close_fd_(&run->exec_fd);
    }
  }
  memset(&info, 0, sizeof info);
  if (run->job.state == TURBO_C_JOB_RUNNING &&
      waitid(P_PID, (id_t)run->job.pid, &info, WSTOPPED | WNOHANG | WNOWAIT) ==
          0 &&
      info.si_pid == run->job.pid)
    (void)turbo_c_job_cancel(&run->job, now_ms);
  (void)turbo_c_job_poll(&run->job, now_ms);
  return run->job.state == TURBO_C_JOB_DONE ? turbo_c_run_restore_(run)
                                            : TURBO_C_OK;
#endif
}
/* Never discard a live PID. A post-reap restoration error is explicit; close
 * the terminal reference only after the caller has decided to stop the app. */
static inline TurboCResult turbo_c_run_release(TurboCRun *run) {
#ifdef TURBO_C_NO_HOST
  if (!run)
    return TURBO_C_INVALID_ARGUMENT;
  if (run->job.pid > 0 || run->job.state == TURBO_C_JOB_RUNNING ||
      run->job.state == TURBO_C_JOB_STOPPING)
    return TURBO_C_BUSY;
  *run = TURBO_C_RUN_INIT;
  return TURBO_C_OK;
#else
  TurboCResult restored;
  if (!run)
    return TURBO_C_INVALID_ARGUMENT;
  if (run->job.pid > 0 || run->job.state == TURBO_C_JOB_RUNNING ||
      run->job.state == TURBO_C_JOB_STOPPING)
    return TURBO_C_BUSY;
  restored = turbo_c_run_restore_(run);
  turbo_c_close_fd_(&run->exec_fd);
  turbo_c_close_fd_(&run->terminal_fd);
  *run = TURBO_C_RUN_INIT;
  return restored;
#endif
}
#endif
