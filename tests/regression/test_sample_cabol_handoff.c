/* WASM -> native handoff regression (TURBO_UI_ADAPTATIONS §7): --import
 * ZIP/JSON parsing, basename rules, non-overwrite naming, https bundle
 * URLs, turbo://open parsing, Downloads lookup, confirmation, and the
 * loopback bridge parser/CORS/limits/socket round trip.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#include "../../borland_sample_policy.h"
#include "../../borland_sample_handoff.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "handoff:%d: %s\n", __LINE__, #cond);                    \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static uint32_t test_crc32_(const unsigned char *data, size_t len) {
  uint32_t crc = 0xffffffffu;
  size_t i;
  int k;
  for (i = 0; i < len; ++i) {
    crc ^= data[i];
    for (k = 0; k < 8; ++k)
      crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int)(crc & 1u));
  }
  return crc ^ 0xffffffffu;
}
static void put16_(unsigned char *p, uint16_t v) {
  p[0] = (unsigned char)v;
  p[1] = (unsigned char)(v >> 8);
}
static void put32_(unsigned char *p, uint32_t v) {
  p[0] = (unsigned char)v;
  p[1] = (unsigned char)(v >> 8);
  p[2] = (unsigned char)(v >> 16);
  p[3] = (unsigned char)(v >> 24);
}
typedef struct {
  const char *name;
  const char *data;
  uint16_t method;
} TestZipEntry;
/* Builds a store-only ZIP in the same shape web/cabol_bundle.js writes. */
static size_t build_zip_(unsigned char *out, size_t cap,
                         const TestZipEntry *entries, size_t count,
                         int central_method_override) {
  size_t off = 0, cd_off, i;
  if (cap < 4096u)
    return 0;
  for (i = 0; i < count; ++i) {
    size_t nlen = strlen(entries[i].name), dlen = strlen(entries[i].data);
    uint32_t crc = test_crc32_((const unsigned char *)entries[i].data, dlen);
    unsigned char *lh = out + off;
    memset(lh, 0, 30);
    put32_(lh, 0x04034b50u);
    put16_(lh + 4, 20);
    put16_(lh + 6, 0x0800);
    put16_(lh + 8, entries[i].method);
    put32_(lh + 14, crc);
    put32_(lh + 18, (uint32_t)dlen);
    put32_(lh + 22, (uint32_t)dlen);
    put16_(lh + 26, (uint16_t)nlen);
    memcpy(lh + 30, entries[i].name, nlen);
    memcpy(lh + 30 + nlen, entries[i].data, dlen);
    off += 30 + nlen + dlen;
  }
  cd_off = off;
  for (i = 0; i < count; ++i) {
    size_t nlen = strlen(entries[i].name), dlen = strlen(entries[i].data);
    uint32_t crc = test_crc32_((const unsigned char *)entries[i].data, dlen);
    unsigned char *ch = out + off;
    size_t local_off = 0, j;
    for (j = 0; j < i; ++j)
      local_off += 30 + strlen(entries[j].name) + strlen(entries[j].data);
    memset(ch, 0, 46);
    put32_(ch, 0x02014b50u);
    put16_(ch + 4, 0x0314);
    put16_(ch + 6, 20);
    put16_(ch + 8, 0x0800);
    put16_(ch + 10, central_method_override >= 0
                        ? (uint16_t)central_method_override
                        : entries[i].method);
    put32_(ch + 16, crc);
    put32_(ch + 20, (uint32_t)dlen);
    put32_(ch + 24, (uint32_t)dlen);
    put16_(ch + 28, (uint16_t)nlen);
    put32_(ch + 38, 0x81a40000u);
    put32_(ch + 42, (uint32_t)local_off);
    memcpy(ch + 46, entries[i].name, nlen);
    off += 46 + nlen;
  }
  {
    unsigned char *eo = out + off;
    memset(eo, 0, 22);
    put32_(eo, 0x06054b50u);
    put16_(eo + 8, (uint16_t)count);
    put16_(eo + 10, (uint16_t)count);
    put32_(eo + 12, (uint32_t)(off - cd_off));
    put32_(eo + 16, (uint32_t)cd_off);
    off += 22;
  }
  return off;
}
static const char test_source_[] = "validator: PlutusV3.export[`validator];\n";
static const char test_manifest_[] =
    "{\"format\":\"cabol-artifact-bundle/1\","
    "\"contract\":{\"slug\":\"escrow\",\"file\":\"escrow.karda\","
    "\"language\":\"karda\"},"
    "\"compiler\":{\"checkMode\":\"unchecked\"},"
    "\"handoff\":{\"format\":\"turbo-bundle/1\","
    "\"id\":\"0123456789abcdef\",\"lang\":\"karda\","
    "\"file\":\"escrow.karda\",\"cursor\":{\"line\":4,\"col\":9},"
    "\"breakpoints\":[3,7],\"flags\":[\"-O3\"]}}";
static const char test_bundle_json_[] =
    "{\"format\":\"turbo-bundle/1\",\"lang\":\"karda\","
    "\"file\":\"escrow.karda\",\"id\":\"0123456789abcdef\","
    "\"source\":\"validator: PlutusV3.export[`validator];\\n\","
    "\"cursor\":{\"line\":2,\"col\":5},\"breakpoints\":[11],"
    "\"checkMode\":\"checked\"}";
static int write_text_file_(const char *path, const char *text) {
  FILE *f = fopen(path, "wb");
  if (!f)
    return 0;
  if (fwrite(text, 1, strlen(text), f) != strlen(text)) {
    (void)fclose(f);
    return 0;
  }
  return fclose(f) == 0;
}
static int file_equals_(const char *path, const char *want) {
  char buf[512];
  size_t n;
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  n = fread(buf, 1, sizeof buf - 1u, f);
  (void)fclose(f);
  buf[n] = 0;
  return !strcmp(buf, want);
}
static void check_basenames_(void) {
  char long_name[80];
  const char with_nul[] = "escrow\0x.karda";
  CHECK(sample_handoff_basename_valid_("escrow.karda"));
  CHECK(sample_handoff_basename_valid_("vesting.upc"));
  CHECK(sample_handoff_basename_valid_("vesting.upql"));
  CHECK(sample_handoff_basename_valid_("a.cabol"));
  CHECK(!sample_handoff_basename_valid_("../escrow.karda"));
  CHECK(!sample_handoff_basename_valid_("a/b.karda"));
  CHECK(!sample_handoff_basename_valid_("a\\b.karda"));
  CHECK(!sample_handoff_basename_valid_("escrow..karda"));
  CHECK(!sample_handoff_basename_valid_("escrow.txt"));
  CHECK(!sample_handoff_basename_valid_(".karda"));
  CHECK(!sample_handoff_basename_valid_(""));
  CHECK(!sample_handoff_basename_valid_(NULL));
  CHECK(!sample_handoff_basename_valid_n_(with_nul, sizeof with_nul - 1u));
  memset(long_name, 'a', 60);
  strcpy(long_name + 60, ".karda");
  CHECK(!sample_handoff_basename_valid_(long_name)); /* 66 chars. */
  memset(long_name, 'a', 58);
  strcpy(long_name + 58, ".karda");
  CHECK(sample_handoff_basename_valid_(long_name)); /* exactly 64. */
}
static void check_json_zip_(void) {
  SampleHandoff meta;
  char source[4096];
  size_t slen = 0;
  unsigned char zip[8192];
  size_t zlen;
  const TestZipEntry entries[] = {{"escrow.karda", test_source_, 0},
                                  {"escrow.uplc", "(program 1.1.0 ())\n", 0},
                                  {"escrow.uplc.map", "{\"version\":3}", 0},
                                  {"manifest.json", test_manifest_, 0}};
  const TestZipEntry compressed[] = {{"escrow.karda", test_source_, 8},
                                     {"manifest.json", test_manifest_, 0}};
  const TestZipEntry bad_manifest[] = {
      {"escrow.karda", test_source_, 0},
      {"manifest.json", "{\"format\":\"other/1\"}", 0}};
  CHECK(sample_handoff_parse_json_(test_bundle_json_, strlen(test_bundle_json_),
                                   &meta, source, sizeof source, &slen));
  CHECK(!strcmp(meta.lang, "karda") && !strcmp(meta.file, "escrow.karda"));
  CHECK(meta.has_cursor && meta.cursor_line == 2u && meta.cursor_col == 5u);
  CHECK(meta.breakpoint_count == 1u && meta.breakpoints[0] == 11u);
  CHECK(meta.has_check_mode && meta.check_mode == 0);
  CHECK(!strcmp(source, test_source_));
  CHECK(!sample_handoff_parse_json_(test_bundle_json_,
                                    strlen(test_bundle_json_), &meta, source,
                                    16u, &slen)); /* source cap exceeded. */
  CHECK(!sample_handoff_parse_json_("{\"format\":\"nope/1\"}", 18u, &meta,
                                    source, sizeof source, &slen));
  zlen = build_zip_(zip, sizeof zip, entries, 4u, -1);
  CHECK(zlen > 0u);
  CHECK(sample_handoff_parse_zip_(zip, zlen, &meta, source, sizeof source,
                                  &slen));
  CHECK(!strcmp(meta.file, "escrow.karda") && !strcmp(meta.lang, "karda"));
  CHECK(meta.has_cursor && meta.cursor_line == 4u && meta.cursor_col == 9u);
  CHECK(meta.breakpoint_count == 2u && meta.breakpoints[1] == 7u);
  CHECK(meta.has_check_mode && meta.check_mode == 1);
  CHECK(!strncmp(meta.id, "0123456789", 10u));
  CHECK(!strcmp(source, test_source_));
  zlen = build_zip_(zip, sizeof zip, compressed, 2u, -1);
  CHECK(!sample_handoff_parse_zip_(zip, zlen, &meta, source, sizeof source,
                                   &slen));
  zlen = build_zip_(zip, sizeof zip, bad_manifest, 2u, -1);
  CHECK(!sample_handoff_parse_zip_(zip, zlen, &meta, source, sizeof source,
                                   &slen));
}
static void check_import_files_(void) {
  char dir[] = "/tmp/turbo-handoff-test-XXXXXX";
  char cwd[TURBO_C_PATH_BYTES];
  SampleHandoff meta;
  char out_name[96];
  char *source;
  size_t slen = 0;
  unsigned char zip[8192];
  size_t zlen;
  const TestZipEntry entries[] = {{"escrow.karda", test_source_, 0},
                                  {"manifest.json", test_manifest_, 0}};
  const char evil_json[] = "{\"format\":\"turbo-bundle/1\",\"lang\":\"karda\","
                           "\"file\":\"../evil.karda\",\"source\":\"x\"}";
  CHECK(mkdtemp(dir) != NULL);
  CHECK(getcwd(cwd, sizeof cwd) != NULL);
  CHECK(chdir(dir) == 0);
  source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
  CHECK(source != NULL);
  CHECK(write_text_file_("escrow.cabol.turbo.json", test_bundle_json_));
  CHECK(sample_handoff_import_file_("escrow.cabol.turbo.json", 0, &meta,
                                    out_name, sizeof out_name, source,
                                    SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen));
  CHECK(!strcmp(out_name, "escrow.karda"));
  CHECK(file_equals_("escrow.karda", test_source_));
  /* Non-overwrite: second import lands on <stem>-imported<ext>. */
  CHECK(sample_handoff_import_file_("escrow.cabol.turbo.json", 0, &meta,
                                    out_name, sizeof out_name, source,
                                    SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen));
  CHECK(!strcmp(out_name, "escrow-imported.karda"));
  CHECK(file_equals_("escrow-imported.karda", test_source_));
  /* --force overwrites the original name. */
  CHECK(write_text_file_("escrow.karda", "stale\n"));
  CHECK(sample_handoff_import_file_("escrow.cabol.turbo.json", 1, &meta,
                                    out_name, sizeof out_name, source,
                                    SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen));
  CHECK(!strcmp(out_name, "escrow.karda"));
  CHECK(file_equals_("escrow.karda", test_source_));
  /* ZIP import by -bundle.zip suffix. */
  zlen = build_zip_(zip, sizeof zip, entries, 2u, -1);
  {
    FILE *f = fopen("escrow-karda-bundle.zip", "wb");
    CHECK(f != NULL);
    if (f) {
      CHECK(fwrite(zip, 1, zlen, f) == zlen);
      CHECK(fclose(f) == 0);
    }
  }
  CHECK(sample_handoff_import_file_("escrow-karda-bundle.zip", 1, &meta,
                                    out_name, sizeof out_name, source,
                                    SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen));
  CHECK(!strcmp(out_name, "escrow.karda"));
  /* Traversal in the bundle file field refuses and writes nothing. */
  CHECK(write_text_file_("evil.turbo.json", evil_json));
  CHECK(!sample_handoff_import_file_("evil.turbo.json", 1, &meta, out_name,
                                     sizeof out_name, source,
                                     SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen));
  CHECK(access("evil.karda", F_OK) != 0);
  free(source);
  CHECK(chdir(cwd) == 0);
}
static void check_urls_(void) {
  char id10[16], cmd[512];
  SampleOpenUrl url;
  CHECK(sample_handoff_is_bundle_url_("https://turbo.cabol.dev/b/0123456789",
                                      id10, sizeof id10));
  CHECK(!strcmp(id10, "0123456789"));
  CHECK(!sample_handoff_is_bundle_url_("https://turbo.cabol.dev/b/short", id10,
                                       sizeof id10));
  CHECK(!sample_handoff_is_bundle_url_("https://evil.dev/b/0123456789", id10,
                                       sizeof id10));
  CHECK(!sample_handoff_is_bundle_url_("http://turbo.cabol.dev/b/0123456789",
                                       id10, sizeof id10));
  CHECK(sample_handoff_https_command_("https://turbo.cabol.dev/b/0123456789",
                                      cmd, sizeof cmd));
  CHECK(!strcmp(cmd, "curl -fsSL https://turbo.cabol.dev/b/0123456789 -o "
                     "bundle.turbo.json && turbo --import=bundle.turbo.json"));
  CHECK(sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=escrow.karda&bundle=0123456789"
      "&line=4&col=9&mode=unchecked&bp=3,7",
      &url));
  CHECK(!strcmp(url.lang, "karda") && !strcmp(url.file, "escrow.karda"));
  CHECK(url.line == 4u && url.col == 9u && url.has_mode && url.mode == 1);
  CHECK(url.breakpoint_count == 2u && url.breakpoints[1] == 7u);
  CHECK(sample_handoff_parse_open_url_(
      "turbo://open?lang=uplc&file=vesting.upc&bundle=0123456789", &url));
  CHECK(!strcmp(url.lang, "uplc") && !strcmp(url.file, "vesting.upc"));
  CHECK(sample_handoff_parse_open_url_(
      "turbo://open?lang=cardaql&file=vesting.upql&bundle=0123456789", &url));
  CHECK(!strcmp(url.lang, "cardaql") && !strcmp(url.file, "vesting.upql"));
  CHECK(!sample_handoff_parse_open_url_(
      "https://open?lang=karda&file=escrow.karda&bundle=0123456789", &url));
  CHECK(!sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=escrow.karda", &url));
  CHECK(!sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=escrow.karda&bundle=0123456789"
      "&mode=wild",
      &url));
  CHECK(!sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=escrow.karda&bundle=0123456789&line=abc",
      &url));
  CHECK(!sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=..%2Fevil.karda&bundle=0123456789", &url));
  CHECK(!sample_handoff_parse_open_url_("turbo://open?", &url));
}
static void check_downloads_confirm_(void) {
  char dir[] = "/tmp/turbo-handoff-home-XXXXXX";
  char path[TURBO_C_PATH_BYTES];
  SampleOpenUrl url;
  char input_y[] = "y\n", input_n[] = "n\n";
  FILE *in;
  CHECK(mkdtemp(dir) != NULL);
  CHECK(sample_handoff_parse_open_url_(
      "turbo://open?lang=karda&file=escrow.karda&bundle=0123456789", &url));
  CHECK(!sample_handoff_find_download_(dir, &url, path, sizeof path));
  {
    int n = snprintf(path, sizeof path, "%s/Downloads", dir);
    CHECK(n > 0 && (size_t)n < sizeof path);
    CHECK(mkdir(path, 0755) == 0);
    n = snprintf(path, sizeof path, "%s/Downloads/escrow.karda.turbo.json",
                 dir);
    CHECK(n > 0 && (size_t)n < sizeof path);
    CHECK(write_text_file_(path, test_bundle_json_));
  }
  CHECK(sample_handoff_find_download_(dir, &url, path, sizeof path));
  CHECK(strstr(path, "Downloads/escrow.karda.turbo.json") != NULL);
  {
    SampleOpenUrl other;
    CHECK(sample_handoff_parse_open_url_(
        "turbo://open?lang=karda&file=escrow.karda&bundle=ffffffffff", &other));
    CHECK(!sample_handoff_find_download_(dir, &other, path, sizeof path));
  }
  in = fmemopen(input_y, sizeof input_y - 1u, "r");
  CHECK(in != NULL && sample_handoff_confirm_("escrow.karda", in, stdout));
  if (in)
    fclose(in);
  in = fmemopen(input_n, sizeof input_n - 1u, "r");
  CHECK(in != NULL && !sample_handoff_confirm_("escrow.karda", in, stdout));
  if (in)
    fclose(in);
  in = tmpfile(); /* empty stream: immediate EOF (fmemopen size 0 is
                     non-portable). */
  CHECK(in != NULL && !sample_handoff_confirm_("escrow.karda", in, stdout));
  if (in)
    fclose(in);
}
static void check_args_(void) {
  const char *ok_args[] = {
      "turbo",      "--import=bundle.turbo.json", "--force",     "--bridge",
      "--open-url", "turbo://open?lang=karda",    "--lang=karda"};
  const char *bad_import[] = {"turbo", "--import"};
  const char *bad_url[] = {"turbo", "--open-url=", NULL};
  BorlandSampleArgs parsed;
  CHECK(borland_sample_parse_args(7, ok_args, "new.c", &parsed) == TURBO_C_OK);
  CHECK(parsed.import_path && !strcmp(parsed.import_path, "bundle.turbo.json"));
  CHECK(parsed.force && parsed.bridge);
  CHECK(parsed.open_url && !strcmp(parsed.open_url, "turbo://open?lang=karda"));
  CHECK(borland_sample_parse_args(2, bad_import, "new.c", &parsed) ==
        TURBO_C_INVALID_ARGUMENT);
  CHECK(borland_sample_parse_args(2, bad_url, "new.c", &parsed) ==
        TURBO_C_INVALID_ARGUMENT);
}
static int bridge_exchange_(const char *req, char *resp, size_t cap,
                            SampleHandoff *meta, char *source,
                            size_t source_cap, size_t *slen, int *queued) {
  SampleBridgeRequest parsed;
  if (!sample_bridge_parse_request_(req, strlen(req), &parsed))
    return -1;
  return sample_bridge_handle_(&parsed, resp, cap, meta, source, source_cap,
                               slen, queued);
}
static void check_bridge_(void) {
  char resp[8192];
  char *source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
  SampleHandoff meta;
  size_t slen = 0;
  int queued = 0, status;
  char post_req[8192];
  int n;
  CHECK(source != NULL);
  status = bridge_exchange_(
      "GET /v1/health HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n", resp, sizeof resp,
      &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen, &queued);
  CHECK(status == 200);
  CHECK(strstr(resp, "\"ok\":true") != NULL);
  CHECK(strstr(resp, "\"TurboKarda\"") != NULL);
  CHECK(strstr(resp, "\"TurboUplC\"") != NULL);
  CHECK(strstr(resp, "\"TurboCardaQL\"") != NULL);
  CHECK(strstr(resp, "\"TurboSPADA\"") != NULL);
  CHECK(strstr(resp, "\"TurboForthano\"") != NULL);
  CHECK(strstr(resp, "\"TurboLamAda\"") != NULL);
  CHECK(strstr(resp, "\"TurboLinAda\"") != NULL);
  CHECK(strstr(resp, "\"TurboAdaTalk\"") != NULL);
  CHECK(strstr(resp, "\"TurboObjUplC\"") != NULL);
  CHECK(!queued);
  status = bridge_exchange_(
      "OPTIONS /v1/open HTTP/1.1\r\nOrigin: https://turbo.cabol.dev\r\n"
      "Access-Control-Request-Method: POST\r\n\r\n",
      resp, sizeof resp, &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen,
      &queued);
  CHECK(status == 200);
  CHECK(strstr(resp, "Access-Control-Allow-Origin: https://turbo.cabol.dev") !=
        NULL);
  CHECK(strstr(resp, "Access-Control-Allow-Methods: GET, POST") != NULL);
  CHECK(strstr(resp, "Access-Control-Allow-Headers: content-type") != NULL);
  CHECK(strstr(resp, "Access-Control-Allow-Private-Network: true") != NULL);
  status = bridge_exchange_(
      "OPTIONS /v1/open HTTP/1.1\r\nOrigin: https://evil.example\r\n\r\n", resp,
      sizeof resp, &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen,
      &queued);
  CHECK(status == 403);
  CHECK(strstr(resp, "Access-Control-Allow-Origin") == NULL);
  status = bridge_exchange_(
      "GET /v1/health HTTP/1.1\r\nOrigin: https://evil.example\r\n\r\n", resp,
      sizeof resp, &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen,
      &queued);
  CHECK(status == 403);
  n = snprintf(post_req, sizeof post_req,
               "POST /v1/open HTTP/1.1\r\nHost: 127.0.0.1\r\n"
               "Origin: https://turbo.cabol.dev\r\n"
               "Content-Type: application/json\r\n"
               "Content-Length: %zu\r\n\r\n%s",
               strlen(test_bundle_json_), test_bundle_json_);
  CHECK(n > 0 && (size_t)n < sizeof post_req);
  status = bridge_exchange_(post_req, resp, sizeof resp, &meta, source,
                            SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen, &queued);
  CHECK(status == 202);
  CHECK(queued);
  CHECK(strstr(resp, "\"queued\":\"0123456789\"") != NULL);
  CHECK(!strcmp(meta.file, "escrow.karda"));
  CHECK(!strcmp(source, test_source_));
  status = bridge_exchange_(
      "POST /v1/open HTTP/1.1\r\nContent-Length: 1048577\r\n\r\n{}", resp,
      sizeof resp, &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen,
      &queued);
  CHECK(status == 413);
  status =
      bridge_exchange_("POST /v1/open HTTP/1.1\r\nContent-Length: 2\r\n\r\n{}",
                       resp, sizeof resp, &meta, source,
                       SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen, &queued);
  CHECK(status == 400);
  status = bridge_exchange_("GET /v1/nope HTTP/1.1\r\n\r\n", resp, sizeof resp,
                            &meta, source, SAMPLE_HANDOFF_MAX_SOURCE + 1u,
                            &slen, &queued);
  CHECK(status == 404);
  status = bridge_exchange_("DELETE /v1/health HTTP/1.1\r\n\r\n", resp,
                            sizeof resp, &meta, source,
                            SAMPLE_HANDOFF_MAX_SOURCE + 1u, &slen, &queued);
  CHECK(status == 405);
  free(source);
}
static int send_all_(int fd, const char *text) {
  size_t len = strlen(text), off = 0;
  while (off < len) {
    ssize_t n = write(fd, text + off, len - off);
    if (n <= 0)
      return 0;
    off += (size_t)n;
  }
  return 1;
}
static void check_bridge_socket_(void) {
  static SampleBridge bridge;
  int port, fd;
  struct sockaddr_in addr;
  char req[8192], resp[8192];
  size_t used = 0;
  int n;
  char *taken_source;
  SampleHandoff taken_meta;
  size_t taken_len = 0;
  bridge.fd = -1;
  bridge.has_pending = 0;
  for (port = 47101; port < 47110; ++port) {
    if (sample_bridge_open_(&bridge, port))
      break;
  }
  CHECK(port < 47110);
  if (port >= 47110)
    return;
  CHECK(bridge.fd >= 0);
  fd = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(fd >= 0);
  memset(&addr, 0, sizeof addr);
  addr.sin_family = AF_INET;
  addr.sin_port = htons((uint16_t)port);
  addr.sin_addr.s_addr = htonl(0x7f000001u);
  CHECK(connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0);
  CHECK(send_all_(fd, "GET /v1/health HTTP/1.1\r\nHost: x\r\n\r\n"));
  CHECK(sample_bridge_poll_(&bridge) == 1);
  {
    struct pollfd pfd;
    ssize_t r;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    CHECK(poll(&pfd, 1, 1000) > 0);
    r = read(fd, resp, sizeof resp - 1u);
    CHECK(r > 0);
    if (r > 0)
      resp[r] = 0;
    else
      resp[0] = 0;
    used = r > 0 ? (size_t)r : 0;
  }
  CHECK(strstr(resp, "200") != NULL);
  CHECK(strstr(resp, "\"ok\":true") != NULL);
  (void)used;
  (void)close(fd);
  /* POST queues a pending import the TUI can take exactly once. */
  fd = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(fd >= 0);
  CHECK(connect(fd, (struct sockaddr *)&addr, sizeof addr) == 0);
  n = snprintf(req, sizeof req,
               "POST /v1/open HTTP/1.1\r\nContent-Length: %zu\r\n\r\n%s",
               strlen(test_bundle_json_), test_bundle_json_);
  CHECK(n > 0 && (size_t)n < sizeof req);
  CHECK(send_all_(fd, req));
  CHECK(sample_bridge_poll_(&bridge) == 1);
  CHECK(bridge.has_pending);
  taken_source = (char *)malloc(SAMPLE_HANDOFF_MAX_SOURCE + 1u);
  CHECK(taken_source != NULL);
  CHECK(sample_bridge_take_pending_(&bridge, &taken_meta, taken_source,
                                    SAMPLE_HANDOFF_MAX_SOURCE + 1u,
                                    &taken_len));
  CHECK(!strcmp(taken_meta.file, "escrow.karda"));
  CHECK(!strcmp(taken_source, test_source_));
  CHECK(!bridge.has_pending);
  CHECK(!sample_bridge_take_pending_(&bridge, &taken_meta, taken_source,
                                     SAMPLE_HANDOFF_MAX_SOURCE + 1u,
                                     &taken_len));
  free(taken_source);
  (void)close(fd);
  sample_bridge_close_(&bridge);
  CHECK(bridge.fd == -1);
}
int main(void) {
  check_basenames_();
  check_json_zip_();
  check_import_files_();
  check_urls_();
  check_downloads_confirm_();
  check_args_();
  check_bridge_();
  check_bridge_socket_();
  if (failures) {
    fprintf(stderr, "sample cabol handoff: %d failure(s)\n", failures);
    return 1;
  }
  printf("sample cabol handoff: import/url/bridge PASS\n");
  return 0;
}
