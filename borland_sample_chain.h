/* Cardano Chain helpers: network/endpoint validation, .skey TextEnvelope
 * validation (key material is never copied out or logged), cardano-cli
 * argv construction (zero shell), and bounded argv execution.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TIMUI_BORLAND_SAMPLE_CHAIN_H
#define TIMUI_BORLAND_SAMPLE_CHAIN_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef __EMSCRIPTEN__
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#endif

#if defined(__clang__) || defined(__GNUC__)
#define SAMPLE_CHAIN_UNUSED_ __attribute__((unused))
#else
#define SAMPLE_CHAIN_UNUSED_
#endif

#define SAMPLE_CHAIN_PATH_BYTES 512u
#define SAMPLE_CHAIN_NETWORK_BYTES 16u
#define SAMPLE_CHAIN_URL_BYTES 256u
#define SAMPLE_CHAIN_KEY_BYTES 8192u

typedef struct {
  const char *name;
  int network_id;
  unsigned long network_magic;
} SampleChainNetwork;

static const SampleChainNetwork sample_chain_networks_[] = {
    {"preprod", 0, 1ul},
    {"preview", 0, 2ul},
    {"musashi", 0, 164ul},
    {"mainnet", 1, 764824073ul}};

static SAMPLE_CHAIN_UNUSED_ const SampleChainNetwork *
sample_chain_network_(const char *name) {
  size_t i;
  if (!name || !name[0])
    return NULL;
  for (i = 0;
       i < sizeof sample_chain_networks_ / sizeof sample_chain_networks_[0];
       ++i) {
    const char *a = name, *b = sample_chain_networks_[i].name;
    bool eq = true;
    while (*a && *b) {
      char x = *a, y = *b;
      if (x >= 'A' && x <= 'Z')
        x = (char)(x - 'A' + 'a');
      if (x != y) {
        eq = false;
        break;
      }
      ++a;
      ++b;
    }
    if (eq && !*a && !*b)
      return &sample_chain_networks_[i];
  }
  return NULL;
}

static SAMPLE_CHAIN_UNUSED_ int sample_chain_copy_(char *dst, size_t cap,
                                                   const char *src) {
  size_t n;
  if (!dst || !cap || !src)
    return 0;
  n = strlen(src);
  if (n >= cap)
    return 0;
  memcpy(dst, src, n + 1u);
  return 1;
}

/* Default submit endpoint for a validated network name. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_submit_url_(const char *network, char *dst, size_t cap) {
  const SampleChainNetwork *net = sample_chain_network_(network);
  int n;
  if (!net || !dst || !cap)
    return 0;
  n = snprintf(dst, cap, "https://%s.kalxas.rest/api/v0/tx/submit", net->name);
  return n > 0 && (size_t)n < cap;
}

/* Strict endpoint check mirroring web/kalxas_submit.js: https, kalxas.rest
 * host for exactly this network, default port, no credentials/query/
 * fragment, exact path. Empty url resolves to the network default. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_validate_submit_url_(const char *network, const char *url,
                                  char *dst, size_t cap) {
  const SampleChainNetwork *net;
  char host[SAMPLE_CHAIN_URL_BYTES];
  const char *p, *slash, *path;
  size_t host_len, i;
  if (!url || !url[0])
    return sample_chain_submit_url_(network, dst, cap);
  net = sample_chain_network_(network);
  if (!net || strncmp(url, "https://", 8u) != 0)
    return 0;
  p = url + 8;
  if (!*p || strchr(p, '@') || strchr(p, '?') || strchr(p, '#'))
    return 0;
  slash = strchr(p, '/');
  if (!slash)
    return 0;
  host_len = (size_t)(slash - p);
  if (host_len >= sizeof host)
    return 0;
  /* Strip an explicit default :443 port; any other port rejects. */
  if (host_len > 4u && memcmp(p + host_len - 4u, ":443", 4u) == 0)
    host_len -= 4u;
  else {
    for (i = 0; i < host_len; ++i)
      if (p[i] == ':')
        return 0;
  }
  memcpy(host, p, host_len);
  host[host_len] = '\0';
  for (i = 0; host[i]; ++i)
    if (host[i] >= 'A' && host[i] <= 'Z')
      host[i] = (char)(host[i] - 'A' + 'a');
  {
    char want[SAMPLE_CHAIN_URL_BYTES];
    int n = snprintf(want, sizeof want, "%s.kalxas.rest", net->name);
    if (n <= 0 || strcmp(host, want) != 0)
      return 0;
  }
  path = slash;
  if (strcmp(path, "/api/v0/tx/submit") != 0)
    return 0;
  return sample_chain_copy_(dst, cap, url);
}

static SAMPLE_CHAIN_UNUSED_ int sample_chain_is_hex_(const char *s,
                                                     size_t len) {
  size_t i;
  if (!s || !len || (len & 1u))
    return 0;
  for (i = 0; i < len; ++i) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
          (c >= 'A' && c <= 'F')))
      return 0;
  }
  return 1;
}

/* Find `"key"` then ':' then the opening quote of its string value.
 * Returns a pointer just past the opening quote, or NULL. */
static SAMPLE_CHAIN_UNUSED_ const char *
sample_chain_json_string_(const char *text, size_t len, const char *key) {
  size_t klen = strlen(key), i;
  const char *end = text + len;
  for (i = 0; i + klen + 2u <= len; ++i) {
    const char *p;
    if (text[i] != '"' || memcmp(text + i + 1, key, klen) != 0 ||
        text[i + 1u + klen] != '"')
      continue;
    p = text + i + 1u + klen + 1u;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
      ++p;
    if (p >= end || *p != ':')
      continue;
    ++p;
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
      ++p;
    if (p >= end || *p != '"')
      return NULL;
    return p + 1;
  }
  return NULL;
}

/* Validate a Cardano signing-key TextEnvelope in memory. On success copies
 * ONLY the envelope type (e.g. PaymentSigningKeyShelley_ed25519) into
 * type_out; the cborHex key material is validated as even-length hex in
 * place and is never copied to any output buffer. */
static SAMPLE_CHAIN_UNUSED_ int sample_chain_parse_skey_text_(const char *text,
                                                              size_t len,
                                                              char *type_out,
                                                              size_t type_cap) {
  static const char *const kTypes[] = {
      "PaymentSigningKeyShelley_ed25519",
      "PaymentExtendedSigningKeyShelley_ed25519_bip32",
      "PaymentSigningKeyShelley_ed25519_bip32"};
  const char *type, *hex;
  size_t tlen = 0, hlen = 0, i;
  int known = 0;
  if (!text || !len || !type_out || !type_cap)
    return 0;
  type = sample_chain_json_string_(text, len, "type");
  hex = sample_chain_json_string_(text, len, "cborHex");
  if (!type || !hex)
    return 0;
  while (type + tlen < text + len && type[tlen] != '"') {
    if (type[tlen] == '\\')
      return 0;
    ++tlen;
  }
  if (!tlen || tlen >= type_cap)
    return 0;
  for (i = 0; i < sizeof kTypes / sizeof kTypes[0]; ++i)
    if (strlen(kTypes[i]) == tlen && memcmp(type, kTypes[i], tlen) == 0)
      known = 1;
  if (!known)
    return 0;
  while (hex + hlen < text + len && hex[hlen] != '"')
    ++hlen;
  /* ed25519: 64-byte key = 128 hex; extended bip32: 128-byte = 256 hex. */
  if ((hlen != 128u && hlen != 256u) || !sample_chain_is_hex_(hex, hlen))
    return 0;
  memcpy(type_out, type, tlen);
  type_out[tlen] = '\0';
  return 1;
}

#ifndef __EMSCRIPTEN__
/* Expand a leading ~/ against HOME into dst. Returns 1 on success. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_expand_path_(const char *src, char *dst, size_t cap) {
  const char *home;
  int n;
  if (!src || !dst || !cap)
    return 0;
  if (src[0] == '~' && (src[1] == '/' || src[1] == '\0')) {
    home = getenv("HOME");
    if (!home || !home[0])
      return sample_chain_copy_(dst, cap, src);
    n = snprintf(dst, cap, "%s%s", home, src + 1);
    return n > 0 && (size_t)n < cap;
  }
  return sample_chain_copy_(dst, cap, src);
}

/* Validate a .skey file on disk: readable regular file, bounded size,
 * valid TextEnvelope. Sets *world_readable when mode & 0077 (caller warns
 * once, generically). Key bytes never leave the validation function. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_validate_skey_file_(const char *path, char *type_out,
                                 size_t type_cap, int *world_readable) {
  struct stat st;
  FILE *fp;
  char buf[SAMPLE_CHAIN_KEY_BYTES + 1u];
  size_t got;
  if (world_readable)
    *world_readable = 0;
  if (!path || !path[0] || stat(path, &st) != 0 || !S_ISREG(st.st_mode))
    return 0;
  if (world_readable && (st.st_mode & 0077) != 0)
    *world_readable = 1;
  if (st.st_size <= 0 || st.st_size > (off_t)SAMPLE_CHAIN_KEY_BYTES)
    return 0;
  fp = fopen(path, "rb");
  if (!fp)
    return 0;
  got = fread(buf, 1u, SAMPLE_CHAIN_KEY_BYTES, fp);
  fclose(fp);
  buf[got] = '\0';
  return sample_chain_parse_skey_text_(buf, got, type_out, type_cap);
}

/* Extract the cborHex value of a signed-tx TextEnvelope into hex_out.
 * Internal-only: hex_out holds signed transaction bytes (public), never
 * key material; callers must not log it. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_extract_cbor_hex_(const char *path, char *hex_out, size_t cap) {
  FILE *fp = path ? fopen(path, "rb") : NULL;
  static char buf[1024u * 1024u];
  size_t got, hlen = 0;
  const char *hex;
  if (!fp)
    return 0;
  got = fread(buf, 1u, sizeof buf - 1u, fp);
  fclose(fp);
  buf[got] = '\0';
  hex = sample_chain_json_string_(buf, got, "cborHex");
  if (!hex)
    return 0;
  while (hex + hlen < buf + got && hex[hlen] != '"')
    ++hlen;
  if (!hlen || hlen + 1u > cap || !sample_chain_is_hex_(hex, hlen))
    return 0;
  memcpy(hex_out, hex, hlen);
  hex_out[hlen] = '\0';
  return 1;
}

static SAMPLE_CHAIN_UNUSED_ int
sample_chain_hex_write_file_(const char *hex, char *path_out, size_t cap) {
  char tmpl[] = "/tmp/turbo-chain-XXXXXX";
  int fd = mkstemp(tmpl);
  size_t len, i;
  unsigned char byte;
  if (fd < 0 || !hex)
    return 0;
  len = strlen(hex);
  if ((len & 1u) || !sample_chain_copy_(path_out, cap, tmpl)) {
    close(fd);
    unlink(tmpl);
    return 0;
  }
  for (i = 0; i + 1u < len; i += 2u) {
    char pair[3] = {hex[i], hex[i + 1u], '\0'};
    char *end = NULL;
    long v = strtol(pair, &end, 16);
    if (!end || *end != '\0') {
      close(fd);
      unlink(tmpl);
      return 0;
    }
    byte = (unsigned char)v;
    if (write(fd, &byte, 1u) != 1) {
      close(fd);
      unlink(tmpl);
      return 0;
    }
  }
  return close(fd) == 0;
}

/* Build `cardano-cli conway transaction sign` argv (no shell tokenisation).
 * argv entries point at the caller's buffers / literals; magic_out holds
 * the decimal network magic for testnet-family networks. Returns argc. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_build_sign_argv_(const char *tx_path, const char *skey_path,
                              const char *out_path, const char *network,
                              char *magic_out, size_t magic_cap, char **argv,
                              int argv_cap) {
  const SampleChainNetwork *net = sample_chain_network_(network);
  int i = 0, n;
  if (!net || !tx_path || !skey_path || !out_path || !argv || argv_cap < 12)
    return 0;
  n = snprintf(magic_out, magic_cap, "%lu", net->network_magic);
  if (n <= 0 || (size_t)n >= magic_cap)
    return 0;
  argv[i++] = (char *)"cardano-cli";
  argv[i++] = (char *)"conway";
  argv[i++] = (char *)"transaction";
  argv[i++] = (char *)"sign";
  argv[i++] = (char *)"--tx-body-file";
  argv[i++] = (char *)tx_path;
  argv[i++] = (char *)"--signing-key-file";
  argv[i++] = (char *)skey_path;
  argv[i++] = (char *)"--out-file";
  argv[i++] = (char *)out_path;
  if (net->network_id == 1) {
    argv[i++] = (char *)"--mainnet";
  } else {
    argv[i++] = (char *)"--testnet-magic";
    argv[i++] = (char *)magic_out;
  }
  argv[i] = NULL;
  return i;
}

/* Build `curl -fsS -X POST --data-binary @<cbor_file> <url>` argv. */
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_build_curl_argv_(const char *cbor_path, const char *url,
                              char **argv, int argv_cap) {
  int i = 0;
  if (!cbor_path || !url || !argv || argv_cap < 9)
    return 0;
  argv[i++] = (char *)"curl";
  argv[i++] = (char *)"-fsS";
  argv[i++] = (char *)"-X";
  argv[i++] = (char *)"POST";
  argv[i++] = (char *)"-H";
  argv[i++] = (char *)"content-type: application/cbor";
  argv[i++] = (char *)"--data-binary";
  {
    static char at_path[SAMPLE_CHAIN_PATH_BYTES + 2u];
    int n = snprintf(at_path, sizeof at_path, "@%s", cbor_path);
    if (n <= 0 || (size_t)n >= sizeof at_path)
      return 0;
    argv[i++] = at_path;
  }
  argv[i++] = (char *)url;
  argv[i] = NULL;
  return i;
}

/* Run argv bounded by timeout_ms (poll loop, SIGKILL past deadline).
 * Merged stdout+stderr is captured into out (NUL-terminated, truncated at
 * cap-1). Returns the child exit status (127 when exec fails), or -1 on
 * setup/timeout failure. No shell is ever involved. */
static SAMPLE_CHAIN_UNUSED_ int sample_chain_run_argv_(char *const argv[],
                                                       unsigned timeout_ms,
                                                       char *out, size_t cap) {
  int pipefd[2], status = 0, flags;
  pid_t pid;
  size_t used = 0;
  uint64_t deadline;
  int exited = 0;
  if (!argv || !argv[0] || !out || !cap)
    return -1;
  out[0] = '\0';
  if (pipe(pipefd) != 0)
    return -1;
  pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    return -1;
  }
  if (pid == 0) {
    close(pipefd[0]);
    (void)dup2(pipefd[1], STDOUT_FILENO);
    (void)dup2(pipefd[1], STDERR_FILENO);
    close(pipefd[1]);
    execvp(argv[0], argv);
    _exit(127);
  }
  close(pipefd[1]);
  flags = fcntl(pipefd[0], F_GETFL, 0);
  if (flags >= 0)
    (void)fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
  deadline = (uint64_t)time(NULL) * 1000ull + (uint64_t)timeout_ms;
  for (;;) {
    char chunk[512];
    ssize_t r = read(pipefd[0], chunk, sizeof chunk);
    pid_t w;
    if (r > 0) {
      size_t room = cap - 1u - used;
      size_t take = (size_t)r < room ? (size_t)r : room;
      memcpy(out + used, chunk, take);
      used += take;
      out[used] = '\0';
    }
    w = waitpid(pid, &status, WNOHANG);
    if (w == pid) {
      /* Drain whatever remains after exit. */
      struct pollfd pfd;
      pfd.fd = pipefd[0];
      pfd.events = POLLIN;
      while (poll(&pfd, 1u, 50) > 0 && (pfd.revents & POLLIN)) {
        r = read(pipefd[0], chunk, sizeof chunk);
        if (r <= 0)
          break;
        {
          size_t room = cap - 1u - used;
          size_t take = (size_t)r < room ? (size_t)r : room;
          memcpy(out + used, chunk, take);
          used += take;
          out[used] = '\0';
        }
      }
      exited = 1;
      break;
    }
    if ((uint64_t)time(NULL) * 1000ull > deadline) {
      (void)kill(pid, SIGKILL);
      (void)waitpid(pid, &status, 0);
      close(pipefd[0]);
      return -1;
    }
    {
      struct pollfd pfd;
      pfd.fd = pipefd[0];
      pfd.events = POLLIN;
      (void)poll(&pfd, 1u, 25);
    }
  }
  close(pipefd[0]);
  if (!exited)
    return -1;
  if (WIFEXITED(status))
    return WEXITSTATUS(status);
  if (WIFSIGNALED(status))
    return 128 + WTERMSIG(status);
  return -1;
}

/* Scan captured output for a bare 64-hex tx id (first occurrence). */
static SAMPLE_CHAIN_UNUSED_ int sample_chain_find_txid_(const char *text,
                                                        char *dst, size_t cap) {
  size_t i;
  if (!text || !dst || cap < 65u)
    return 0;
  for (i = 0; text[i]; ++i) {
    if (sample_chain_is_hex_(text + i, 64u)) {
      char before = i ? text[i - 1u] : ' ', after = text[i + 64u];
      int hb = (before >= '0' && before <= '9') ||
               (before >= 'a' && before <= 'f') ||
               (before >= 'A' && before <= 'F');
      int ha = (after >= '0' && after <= '9') ||
               (after >= 'a' && after <= 'f') || (after >= 'A' && after <= 'F');
      if (!hb && !ha) {
        memcpy(dst, text + i, 64u);
        dst[64] = '\0';
        return 1;
      }
    }
  }
  return 0;
}
#endif /* !__EMSCRIPTEN__ */

/* --- Deploy / Interact Conway builders (argv only, zero shell) -------------
 * Native parity for the web Chain dialog: the web side builds complete
 * Conway transactions in pure JS (web/cardano_contract.js); natively the
 * Borland dialogs collect the same validated inputs and shell out to
 * cardano-cli conway with explicit argv (never string interpolation).
 * Paths/addresses are rejected when empty or containing whitespace or a
 * leading '-' (option injection), control chars, or shell metacharacters.
 * Key material is never involved here: signing reuses the .skey sign argv. */
static SAMPLE_CHAIN_UNUSED_ int sample_chain_arg_token_ok_(const char *s) {
  size_t i;
  if (!s || !s[0] || s[0] == '-')
    return 0;
  for (i = 0; s[i]; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c <= 0x20u || c == 0x7fu || c == '"' || c == '\'' || c == '`' ||
        c == '$' || c == ';' || c == '|' || c == '&' || c == '<' || c == '>' ||
        c == '(' || c == ')' || c == '\\' || c == '\n')
      return 0;
  }
  return 1;
}
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_build_deploy_argv_(const char *plutus_path,
                                const char *change_address,
                                const char *out_path, const char *network,
                                char *magic_out, size_t magic_cap, char **argv,
                                int argv_cap) {
  const SampleChainNetwork *net = sample_chain_network_(network);
  int i = 0, n;
  if (!net || !sample_chain_arg_token_ok_(plutus_path) ||
      !sample_chain_arg_token_ok_(change_address) ||
      !sample_chain_arg_token_ok_(out_path) || !argv || argv_cap < 16)
    return 0;
  n = snprintf(magic_out, magic_cap, "%lu", net->network_magic);
  if (n <= 0 || (size_t)n >= magic_cap)
    return 0;
  argv[i++] = (char *)"cardano-cli";
  argv[i++] = (char *)"conway";
  argv[i++] = (char *)"transaction";
  argv[i++] = (char *)"build";
  argv[i++] = (char *)"--tx-out-reference-script-file";
  argv[i++] = (char *)plutus_path;
  argv[i++] = (char *)"--tx-out";
  argv[i++] = (char *)change_address;
  argv[i++] = (char *)"--change-address";
  argv[i++] = (char *)change_address;
  argv[i++] = (char *)"--out-file";
  argv[i++] = (char *)out_path;
  if (net->network_id == 1) {
    argv[i++] = (char *)"--mainnet";
  } else {
    argv[i++] = (char *)"--testnet-magic";
    argv[i++] = (char *)magic_out;
  }
  argv[i] = NULL;
  return i;
}
static SAMPLE_CHAIN_UNUSED_ int
sample_chain_build_spend_argv_(const char *script_tx_in,
                               const char *plutus_path,
                               const char *redeemer_file,
                               const char *datum_file,
                               const char *destination, const char *out_path,
                               const char *network, char *magic_out,
                               size_t magic_cap, char **argv, int argv_cap) {
  const SampleChainNetwork *net = sample_chain_network_(network);
  int i = 0, n;
  if (!net || !sample_chain_arg_token_ok_(script_tx_in) ||
      !sample_chain_arg_token_ok_(plutus_path) ||
      !sample_chain_arg_token_ok_(redeemer_file) ||
      !sample_chain_arg_token_ok_(datum_file) ||
      !sample_chain_arg_token_ok_(destination) ||
      !sample_chain_arg_token_ok_(out_path) || !argv || argv_cap < 24)
    return 0;
  n = snprintf(magic_out, magic_cap, "%lu", net->network_magic);
  if (n <= 0 || (size_t)n >= magic_cap)
    return 0;
  argv[i++] = (char *)"cardano-cli";
  argv[i++] = (char *)"conway";
  argv[i++] = (char *)"transaction";
  argv[i++] = (char *)"build";
  argv[i++] = (char *)"--tx-in";
  argv[i++] = (char *)script_tx_in;
  argv[i++] = (char *)"--spend-script-file";
  argv[i++] = (char *)plutus_path;
  argv[i++] = (char *)"--tx-in-redeemer-file";
  argv[i++] = (char *)redeemer_file;
  argv[i++] = (char *)"--tx-in-datum-file";
  argv[i++] = (char *)datum_file;
  argv[i++] = (char *)"--tx-out";
  argv[i++] = (char *)destination;
  argv[i++] = (char *)"--change-address";
  argv[i++] = (char *)destination;
  argv[i++] = (char *)"--out-file";
  argv[i++] = (char *)out_path;
  if (net->network_id == 1) {
    argv[i++] = (char *)"--mainnet";
  } else {
    argv[i++] = (char *)"--testnet-magic";
    argv[i++] = (char *)magic_out;
  }
  argv[i] = NULL;
  return i;
}
#endif
