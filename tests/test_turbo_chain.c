/* Chain menu regression: menu presence/dispatch (native), .skey
 * TextEnvelope validation (never copying key material), endpoint
 * allowlist, and cardano-cli/curl argv construction.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../borland_sample.h"
#include "sample_native_fixture.h"

static const char kSkeyHex[] =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static const char kSkeyJson[] =
    "{\"type\":\"PaymentSigningKeyShelley_ed25519\",\"description\":\"\","
    "\"cborHex\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789"
    "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";

static void write_file_(const char *path, const char *text, mode_t mode) {
  FILE *fp = fopen(path, "wb");
  assert(fp);
  assert(fwrite(text, 1u, strlen(text), fp) == strlen(text));
  assert(fclose(fp) == 0);
  assert(chmod(path, mode) == 0);
}

static void pure_helpers_(void) {
  char type[64], url[256];
  char *argv[16];
  char magic[32];
  int argc;
  /* Valid .skey TextEnvelope: type copied, key bytes never copied out. */
  assert(sample_chain_parse_skey_text_(kSkeyJson, strlen(kSkeyJson), type,
                                       sizeof type));
  assert(!strcmp(type, "PaymentSigningKeyShelley_ed25519"));
  assert(strstr(type, kSkeyHex) == NULL && strlen(type) < strlen(kSkeyHex));
  /* Wrong envelope type, malformed JSON, short/non-hex cborHex reject. */
  {
    const char *wrong =
        "{\"type\":\"StakeSigningKeyShelley_ed25519\",\"cborHex\":\""
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
    const char *shorty =
        "{\"type\":\"PaymentSigningKeyShelley_ed25519\",\"cborHex\":\"abcd\"}";
    char badhex[512];
    int n = snprintf(badhex, sizeof badhex,
                     "{\"type\":\"PaymentSigningKeyShelley_ed25519\","
                     "\"cborHex\":\"%s\"}",
                     "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"
                     "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz"
                     "zzzzzzzzzzzz");
    assert(n > 0 && (size_t)n < sizeof badhex);
    assert(!sample_chain_parse_skey_text_(wrong, strlen(wrong), type,
                                          sizeof type));
    assert(!sample_chain_parse_skey_text_(shorty, strlen(shorty), type,
                                          sizeof type));
    assert(!sample_chain_parse_skey_text_(badhex, strlen(badhex), type,
                                          sizeof type));
    assert(!sample_chain_parse_skey_text_("{not json", 9u, type, sizeof type));
    assert(!sample_chain_parse_skey_text_(NULL, 0u, type, sizeof type));
  }
  /* Extended bip32 key (256 hex) accepted. */
  {
    char ext[800];
    int n = snprintf(ext, sizeof ext,
                     "{\"type\":\"PaymentExtendedSigningKeyShelley_"
                     "ed25519_bip32\",\"cborHex\":\"%s%s\"}",
                     kSkeyHex, kSkeyHex);
    assert(n > 0 && (size_t)n < sizeof ext);
    assert(sample_chain_parse_skey_text_(ext, strlen(ext), type, sizeof type));
    assert(!strcmp(type, "PaymentExtendedSigningKeyShelley_ed25519_bip32"));
  }
  /* Endpoint allowlist: default derivation + exact-host enforcement. */
  assert(sample_chain_validate_submit_url_("musashi", "", url, sizeof url));
  assert(!strcmp(url, "https://musashi.kalxas.rest/api/v0/tx/submit"));
  assert(sample_chain_validate_submit_url_(
      "preprod", "https://preprod.kalxas.rest:443/api/v0/tx/submit", url,
      sizeof url));
  assert(!sample_chain_validate_submit_url_(
      "preprod", "https://musashi.kalxas.rest/api/v0/tx/submit", url,
      sizeof url));
  assert(!sample_chain_validate_submit_url_(
      "preprod", "http://preprod.kalxas.rest/api/v0/tx/submit", url,
      sizeof url));
  assert(!sample_chain_validate_submit_url_(
      "preprod", "https://preprod.kalxas.rest/api/v0/tx/submit?x=1", url,
      sizeof url));
  assert(!sample_chain_validate_submit_url_(
      "preprod", "https://preprod.kalxas.rest.evil.example/api/v0/tx/submit",
      url, sizeof url));
  assert(!sample_chain_validate_submit_url_("bogusnet", "", url, sizeof url));
  /* Sign argv: conway form, musashi magic 164, mainnet flag, no shell. */
  argc =
      sample_chain_build_sign_argv_("tx.raw", "wallet.skey", "tx.signed.json",
                                    "musashi", magic, sizeof magic, argv, 16);
  assert(argc == 12);
  assert(!strcmp(argv[0], "cardano-cli") && !strcmp(argv[1], "conway") &&
         !strcmp(argv[2], "transaction") && !strcmp(argv[3], "sign"));
  assert(!strcmp(argv[10], "--testnet-magic") && !strcmp(argv[11], "164") &&
         argv[12] == NULL);
  argc =
      sample_chain_build_sign_argv_("tx.raw", "wallet.skey", "tx.signed.json",
                                    "mainnet", magic, sizeof magic, argv, 16);
  assert(argc == 11 && !strcmp(argv[10], "--mainnet") && argv[11] == NULL);
  assert(!sample_chain_build_sign_argv_("tx.raw", "k.skey", "o.json", "bogus",
                                        magic, sizeof magic, argv, 16));
  /* Curl argv: POST CBOR file to the validated endpoint. */
  argc = sample_chain_build_curl_argv_(
      "/tmp/tx.cbor", "https://preprod.kalxas.rest/api/v0/tx/submit", argv, 16);
  assert(argc == 9 && !strcmp(argv[0], "curl") &&
         !strcmp(argv[6], "--data-binary") &&
         !strcmp(argv[7], "@/tmp/tx.cbor") && argv[9] == NULL);
  /* Deploy argv: conway build with CIP-33 ref script, magic handling. */
  {
    char *dargv[20];
    int dargc = sample_chain_build_deploy_argv_(
        "contract.plutus", "addr_test1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq",
        "deploy.raw.json", "preprod", magic, sizeof magic, dargv, 20);
    assert(dargc == 14);
    assert(!strcmp(dargv[3], "build") &&
           !strcmp(dargv[4], "--tx-out-reference-script-file") &&
           !strcmp(dargv[5], "contract.plutus") && !strcmp(dargv[6], "--tx-out"));
    assert(!strcmp(dargv[12], "--testnet-magic") && !strcmp(dargv[13], "1") &&
           dargv[14] == NULL);
    dargc = sample_chain_build_deploy_argv_(
        "contract.plutus", "addr1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq",
        "deploy.raw.json", "mainnet", magic, sizeof magic, dargv, 20);
    assert(dargc == 13 && !strcmp(dargv[12], "--mainnet"));
    /* Option injection / shell metacharacters / spaces reject. */
    assert(!sample_chain_build_deploy_argv_(
        "-rf", "addr_test1x", "o.json", "preprod", magic, sizeof magic, dargv, 20));
    assert(!sample_chain_build_deploy_argv_(
        "a.plutus;rm", "addr_test1x", "o.json", "preprod", magic, sizeof magic,
        dargv, 20));
    assert(!sample_chain_build_deploy_argv_(
        "a.plutus", "addr test", "o.json", "preprod", magic, sizeof magic,
        dargv, 20));
    assert(!sample_chain_build_deploy_argv_(
        "a.plutus", "addr_test1x", "o.json", "bogus", magic, sizeof magic,
        dargv, 20));
  }
  /* Spend argv: script utxo + plutus + redeemer + datum files. */
  {
    char *sargv[24];
    int sargc = sample_chain_build_spend_argv_(
        "deadbeef#0", "contract.plutus", "redeemer.json", "datum.json",
        "addr_test1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq", "spend.raw.json",
        "musashi", magic, sizeof magic, sargv, 24);
    assert(sargc == 20);
    assert(!strcmp(sargv[4], "--tx-in") && !strcmp(sargv[5], "deadbeef#0"));
    assert(!strcmp(sargv[6], "--spend-script-file") &&
           !strcmp(sargv[8], "--tx-in-redeemer-file") &&
           !strcmp(sargv[10], "--tx-in-datum-file"));
    assert(!strcmp(sargv[18], "--testnet-magic") &&
           !strcmp(sargv[19], "164") && sargv[20] == NULL);
    assert(!sample_chain_build_spend_argv_(
        "deadbeef#0", "contract.plutus", "$(rm)", "datum.json", "addr1x",
        "o.json", "preprod", magic, sizeof magic, sargv, 24));
  }
  /* txid scan + bounded argv execution (echo through execvp, no shell). */
  {
    char txid[65];
    char out[256];
    char *echo_argv[] = {(char *)"echo", (char *)"hello-chain", NULL};
    char want[65];
    memset(want, 'e', 64);
    want[64] = '\0';
    assert(sample_chain_find_txid_(want, txid, sizeof txid));
    assert(!strcmp(txid, want));
    assert(sample_chain_run_argv_(echo_argv, 5000u, out, sizeof out) == 0);
    assert(strstr(out, "hello-chain") != NULL);
  }
}

static void skey_file_checks_(void) {
  char path[] = "/tmp/turbo-skey-XXXXXX";
  char type[64];
  int fd = mkstemp(path), world = -1;
  assert(fd >= 0 && close(fd) == 0);
  write_file_(path, kSkeyJson, 0600);
  assert(sample_chain_validate_skey_file_(path, type, sizeof type, &world));
  assert(world == 0);
  assert(!strcmp(type, "PaymentSigningKeyShelley_ed25519"));
  assert(chmod(path, 0644) == 0);
  assert(sample_chain_validate_skey_file_(path, type, sizeof type, &world));
  assert(world == 1);
  write_file_(path, "{\"type\":\"PaymentSigningKeyShelley_ed25519\"}", 0600);
  assert(!sample_chain_validate_skey_file_(path, type, sizeof type, &world));
  assert(!sample_chain_validate_skey_file_("/tmp/turbo-skey-does-not-exist-zzz",
                                           type, sizeof type, &world));
  assert(unlink(path) == 0);
}

static const TimuiBorlandMenuDefinition *find_menu_(SampleApp *app,
                                                    uint64_t id) {
  size_t i;
  for (i = 0; i < app->editor_config.menu_count; ++i)
    if (app->editor_config.menus[i].id == id)
      return &app->editor_config.menus[i];
  return NULL;
}

static void menu_drive_(SampleApp *app, size_t downs) {
  char keys[128] = "\033[21~\033[A";
  size_t at = strlen(keys), i;
  keys[at++] = 'n';
  for (i = 0; i < downs; ++i) {
    memcpy(keys + at, "\033[B", 3u);
    at += 3u;
  }
  keys[at++] = '\r';
  keys[at] = '\0';
  assert(sample_native_keys_(app, keys));
}

static void menu_and_dialogs_(void) {
  char path[] = "/tmp/turbo-chain-src-XXXXXX";
  char skey_path[] = "/tmp/turbo-chain-key-XXXXXX";
  int file = mkstemp(path), kfd = mkstemp(skey_path), sink;
  SampleApp *app;
  const TimuiBorlandMenuDefinition *root, *chain;
  const char *labels[] = {"File",  "Edit",    "Search", "Compile",
                          "Chain", "Options", "Window", "Help"};
  size_t i;
  sink = open("/dev/null", O_WRONLY);
  assert(file >= 0 && kfd >= 0 && sink >= 0);
  assert(write(file, "alpha", 5u) == 5 && close(file) == 0);
  assert(close(kfd) == 0);
  write_file_(skey_path, kSkeyJson, 0600);
  app = sample_native_open_(path, sink, NULL);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK &&
         sample_native_step_(app));
  /* Menu table: 11 definitions; indices 5 (Help) / 6 (Compile) intact,
   * Options stays at menus[10], Chain appended at menus[11-1] with id 11. */
  assert(app->editor_config.menu_count == 11);
  assert(app->editor_config.menus[5].id == 6);
  assert(app->editor_config.menus[6].id == 7);
  assert(app->editor_config.menus[10].id == 11);
  root = find_menu_(app, app->editor_config.menu_root_id);
  assert(root && root->entry_count == 8);
  for (i = 0; i < 8; ++i) {
    TimuiBorlandSpan label = root->entries[i].label;
    assert(label.len == strlen(labels[i]) &&
           !memcmp(label.ptr, labels[i], label.len));
  }
  assert(root->entries[4].submenu_id == 11 && root->entries[4].mnemonic == 'n');
  chain = find_menu_(app, 11);
  assert(chain && chain->entry_count == 7);
  assert(chain->entries[0].command_id == SAMPLE_CHAIN_CONNECT);
  assert(chain->entries[1].command_id == SAMPLE_CHAIN_DEPLOY);
  assert(chain->entries[2].command_id == SAMPLE_CHAIN_INTERACT);
  assert(chain->entries[3].command_id == SAMPLE_CHAIN_SUBMIT);
  assert(chain->entries[5].command_id == SAMPLE_CHAIN_STATUS);
  assert(chain->entries[6].command_id == SAMPLE_CHAIN_DISCONNECT);
  /* Wallet Status with nothing configured: clean guidance, no modal.
   * (Menu Down navigation skips the separator entry.) */
  app->chain.skey_path[0] = '\0';
  menu_drive_(app, 4u);
  assert(!app->modal);
  assert(strstr(app->status, "Chain: no wallet connected") != NULL ||
         strstr(app->messages_text, "Chain: no wallet connected") != NULL);
  /* Submit with nothing configured: directed to Connect, no dialog. */
  menu_drive_(app, 3u);
  assert(!app->modal && !app->chain.dialog_visible);
  assert(strstr(app->status, "no .skey configured") != NULL);
  /* Connect dialog opens as a Borland modal card. */
  menu_drive_(app, 0u);
  assert(app->modal && app->chain.dialog_visible &&
         app->chain.dialog_kind == SAMPLE_CHAIN_DIALOG_CONNECT);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
  /* Re-open, clear the prefilled field, type the .skey path, Enter. */
  menu_drive_(app, 0u);
  assert(app->modal && app->chain.dialog_visible);
  {
    char keys[1024];
    size_t at = 0, j;
    for (j = 0; j < 40; ++j)
      keys[at++] = '\177';
    for (j = 0; skey_path[j]; ++j)
      keys[at++] = skey_path[j];
    keys[at++] = '\r';
    keys[at] = '\0';
    assert(sample_native_keys_(app, keys));
  }
  assert(!app->modal);
  assert(!strcmp(app->chain.skey_path, skey_path));
  assert(!strcmp(app->chain.key_type, "PaymentSigningKeyShelley_ed25519"));
  assert(strstr(app->status, "PaymentSigningKeyShelley_ed25519") != NULL);
  /* Key material never reaches status or the Messages dock. */
  assert(strstr(app->status, kSkeyHex) == NULL);
  assert(strstr(app->messages_text, kSkeyHex) == NULL);
  /* Status now reports the configured wallet; Disconnect clears it. */
  menu_drive_(app, 4u);
  assert(strstr(app->status, skey_path) != NULL ||
         strstr(app->messages_text, skey_path) != NULL);
  menu_drive_(app, 5u);
  assert(app->chain.skey_path[0] == '\0' && app->chain.key_type[0] == '\0');
  assert(strstr(app->status, "disconnected") != NULL);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0 && unlink(skey_path) == 0);
}

int main(void) {
  (void)borland_sample_run;
  pure_helpers_();
  skey_file_checks_();
  menu_and_dialogs_();
  puts("chain menu + .skey validation + argv: PASS");
  return 0;
}
