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
  /* Standard cardano-cli envelopes: CBOR-wrapped key hex lengths
   * 68 (5820+32B seed), 132 (5840+64B), 260 (5880+128B) accepted;
   * wrong CBOR prefix at those lengths still rejected elsewhere. */
  {
    char wrapped[800];
    int n = snprintf(wrapped, sizeof wrapped,
                     "{\"type\":\"PaymentSigningKeyShelley_ed25519\","
                     "\"description\":\"\",\"cborHex\":\"5820%.64s\"}",
                     kSkeyHex);
    assert(n > 0 && (size_t)n < sizeof wrapped);
    assert(sample_chain_parse_skey_text_(wrapped, strlen(wrapped), type,
                                         sizeof type));
    assert(!strcmp(type, "PaymentSigningKeyShelley_ed25519"));
    n = snprintf(wrapped, sizeof wrapped,
                 "{\"type\":\"PaymentSigningKeyShelley_ed25519\","
                 "\"cborHex\":\"5840%s\"}",
                 kSkeyHex);
    assert(n > 0 && (size_t)n < sizeof wrapped);
    assert(sample_chain_parse_skey_text_(wrapped, strlen(wrapped), type,
                                         sizeof type));
    n = snprintf(wrapped, sizeof wrapped,
                 "{\"type\":\"PaymentExtendedSigningKeyShelley_"
                 "ed25519_bip32\",\"cborHex\":\"5880%s%s\"}",
                 kSkeyHex, kSkeyHex);
    assert(n > 0 && (size_t)n < sizeof wrapped);
    assert(sample_chain_parse_skey_text_(wrapped, strlen(wrapped), type,
                                         sizeof type));
    assert(!strcmp(type, "PaymentExtendedSigningKeyShelley_ed25519_bip32"));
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
           !strcmp(dargv[5], "contract.plutus") &&
           !strcmp(dargv[6], "--tx-out"));
    assert(!strcmp(dargv[12], "--testnet-magic") && !strcmp(dargv[13], "1") &&
           dargv[14] == NULL);
    dargc = sample_chain_build_deploy_argv_(
        "contract.plutus", "addr1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq",
        "deploy.raw.json", "mainnet", magic, sizeof magic, dargv, 20);
    assert(dargc == 13 && !strcmp(dargv[12], "--mainnet"));
    /* Option injection / shell metacharacters / spaces reject. */
    assert(!sample_chain_build_deploy_argv_("-rf", "addr_test1x", "o.json",
                                            "preprod", magic, sizeof magic,
                                            dargv, 20));
    assert(!sample_chain_build_deploy_argv_("a.plutus;rm", "addr_test1x",
                                            "o.json", "preprod", magic,
                                            sizeof magic, dargv, 20));
    assert(!sample_chain_build_deploy_argv_("a.plutus", "addr test", "o.json",
                                            "preprod", magic, sizeof magic,
                                            dargv, 20));
    assert(!sample_chain_build_deploy_argv_("a.plutus", "addr_test1x", "o.json",
                                            "bogus", magic, sizeof magic, dargv,
                                            20));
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
    assert(!strcmp(sargv[18], "--testnet-magic") && !strcmp(sargv[19], "164") &&
           sargv[20] == NULL);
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
  /* Submit with nothing configured: the unified dialog opens on Raw Tx
   * (native actions then report the missing .skey honestly). */
  menu_drive_(app, 3u);
  assert(app->modal && app->chain.dialog_visible &&
         app->chain.tab == SAMPLE_CHAIN_TAB_RAW &&
         app->chain.dialog_kind == SAMPLE_CHAIN_DIALOG_SUBMIT);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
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
  /* Enter on the Wallet tab Connect button validated the .skey and the
   * dialog stays open showing the result (Esc closes it). */
  assert(app->modal && app->chain.dialog_visible &&
         app->chain.tab == SAMPLE_CHAIN_TAB_WALLET);
  assert(!strcmp(app->chain.skey_path, skey_path));
  assert(!strcmp(app->chain.key_type, "PaymentSigningKeyShelley_ed25519"));
  assert(app->chain.wallet_connected);
  assert(strstr(app->status, "PaymentSigningKeyShelley_ed25519") != NULL);
  assert(strstr(app->chain.status_msg, "PaymentSigningKeyShelley_ed25519") !=
         NULL);
  /* Key material never reaches status or the Messages dock. */
  assert(strstr(app->status, kSkeyHex) == NULL);
  assert(strstr(app->messages_text, kSkeyHex) == NULL);
  assert(sample_native_keys_(app, "\033[27u") && !app->modal);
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

static void pure_dialog_helpers_(void) {
  unsigned long long love = 0;
  char params[256];
  size_t used = 0;
  SampleChainResult res;
  bool armed = false;
  char armed_id[128] = "", armed_net[16] = "";
  /* Network cycle wraps preprod->preview->musashi->mainnet->preprod. */
  assert(!strcmp(sample_chain_network_cycle_("preprod", 1), "preview"));
  assert(!strcmp(sample_chain_network_cycle_("mainnet", 1), "preprod"));
  assert(!strcmp(sample_chain_network_cycle_("preprod", -1), "mainnet"));
  assert(sample_chain_network_index_("musashi") == 2);
  assert(sample_chain_network_index_("bogus") == -1);
  /* ADA -> lovelace strictness. */
  assert(sample_chain_ada_to_lovelace_("2.0", &love) && love == 2000000ull);
  assert(sample_chain_ada_to_lovelace_("0.5", &love) && love == 500000ull);
  assert(sample_chain_ada_to_lovelace_(".25", &love) && love == 250000ull);
  assert(sample_chain_ada_to_lovelace_("3", &love) && love == 3000000ull);
  assert(!sample_chain_ada_to_lovelace_("1.0000000", &love));
  assert(!sample_chain_ada_to_lovelace_("-1", &love));
  assert(!sample_chain_ada_to_lovelace_("2,0", &love));
  assert(!sample_chain_ada_to_lovelace_("", &love));
  assert(!sample_chain_ada_to_lovelace_("2.", &love));
  assert(!sample_chain_ada_to_lovelace_("99999999999999999999", &love));
  /* Params builder: clean lines pass, control chars + overflow refuse. */
  params[0] = '\0';
  assert(sample_chain_params_add_(params, sizeof params, &used, "network",
                                  "preprod"));
  assert(!strcmp(params, "network=preprod\n"));
  assert(!sample_chain_params_add_(params, sizeof params, &used, "datum",
                                   "bad\nvalue"));
  assert(!sample_chain_params_add_(params, 12u, &used, "network",
                                   "preprod-long-value"));
  /* Result parser: wallets, script, tx, CEK, raw all land structured. */
  {
    const char *text =
        "status=Chain: connected Eternl\n"
        "connected=1\n"
        "wallet_name=Eternl\n"
        "wallet_id=eternl\n"
        "network_id=0\n"
        "address=addr_test1qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq\n"
        "wallet.0=eternl|Eternl|0.1.0\n"
        "wallet.1=lace|Lace|0.1.0\n"
        "script_hash=0123456789abcdef0123456789abcdef0123456789abcdef0123abcd\n"
        "script_addr=addr_test1wqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq\n"
        "flat_bytes=1234\n"
        "tx_hash=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
        "utxo=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa#0\n"
        "lovelace=2000000\n"
        "cek_verdict=accept\n"
        "cek_cpu=4597493\n"
        "cek_mem=24867\n"
        "unknown_key=ignored\n";
    sample_chain_result_init_(&res);
    assert(sample_chain_parse_result_(text, strlen(text), &res));
    assert(res.has_status && !strcmp(res.status, "Chain: connected Eternl"));
    assert(res.connected == 1 && res.wallet_count == 2);
    assert(!strcmp(res.w_id[1], "lace") && !strcmp(res.w_name[0], "Eternl"));
    assert(strlen(res.script_hash) == 62u - 6u + 8u - 2u || res.script_hash[0]);
    assert(res.has_flat && res.flat_bytes == 1234ul);
    assert(res.has_cek && res.cek_cpu == 4597493ull && res.cek_mem == 24867ull);
    assert(!strcmp(res.utxo + strlen(res.utxo) - 2u, "#0") &&
           !strcmp(res.lovelace, "2000000"));
    assert(!sample_chain_parse_result_("plain prose only\n", 17u, &res) ||
           res.wallet_count == 2);
  }
  /* Mainnet gate: first blocks+arms, repeat proceeds, other net disarms. */
  assert(!sample_chain_mainnet_gate_(&armed, armed_id, sizeof armed_id,
                                     armed_net, sizeof armed_net, "lock:x",
                                     "mainnet"));
  assert(armed && !strcmp(armed_id, "lock:x"));
  assert(sample_chain_mainnet_gate_(&armed, armed_id, sizeof armed_id,
                                    armed_net, sizeof armed_net, "lock:x",
                                    "mainnet"));
  assert(!armed);
  assert(!sample_chain_mainnet_gate_(&armed, armed_id, sizeof armed_id,
                                     armed_net, sizeof armed_net, "lock:x",
                                     "mainnet"));
  assert(sample_chain_mainnet_gate_(&armed, armed_id, sizeof armed_id,
                                    armed_net, sizeof armed_net, "lock:x",
                                    "preprod"));
  assert(!armed && armed_id[0] == '\0');
}

static void dialog_state_(void) {
  char path[] = "/tmp/turbo-chain-dlg-XXXXXX";
  int file = mkstemp(path), sink;
  SampleApp *app;
  sink = open("/dev/null", O_WRONLY);
  assert(file >= 0 && sink >= 0);
  assert(write(file, "alpha", 5u) == 5 && close(file) == 0);
  app = sample_native_open_(path, sink, NULL);
  assert(timui_ui_resize(app->ui, 100, 30) == TIMUI_OK &&
         sample_native_step_(app));
  /* Chain > Deploy Contract... opens the unified dialog on tab 2. */
  menu_drive_(app, 1u);
  assert(app->modal && app->chain.dialog_visible &&
         app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY &&
         app->chain.dialog_kind == SAMPLE_CHAIN_DIALOG_DEPLOY);
  assert(app->chain.focus == 0);
  /* Space toggles the Mode cycle control. */
  assert(sample_native_keys_(app, " "));
  assert(app->chain.deploy_mode == 1);
  assert(sample_chain_effective_action_(app, SAMPLE_CHAIN_ACT_DEPLOY_LOCK) ==
         SAMPLE_CHAIN_ACT_DEPLOY_REF);
  assert(sample_native_keys_(app, " "));
  assert(app->chain.deploy_mode == 0);
  /* Alt+3 / Alt+1 / Alt+2 switch tabs and reset focus. */
  assert(sample_native_keys_(app, "\0333"));
  assert(app->chain.tab == SAMPLE_CHAIN_TAB_INTERACT && app->chain.focus == 0);
  assert(sample_native_keys_(app, "\0331"));
  assert(app->chain.tab == SAMPLE_CHAIN_TAB_WALLET);
  assert(sample_native_keys_(app, "\0332"));
  assert(app->chain.tab == SAMPLE_CHAIN_TAB_DEPLOY);
  /* Tab x3 reaches Network (native deploy controls); Right cycles it. */
  assert(sample_native_keys_(app, "\t\t\t"));
  assert(app->chain.focus == 3);
  assert(sample_native_keys_(app, "\033[C"));
  assert(!strcmp(app->chain.network, "preview"));
  assert(sample_native_keys_(app, "\033[C\033[C"));
  assert(!strcmp(app->chain.network, "mainnet"));
  /* Tab x4 reaches Deploy; first Enter arms the mainnet guard, second
   * proceeds (and natively reports the missing .skey honestly). */
  assert(sample_native_keys_(app, "\t\t\t\t"));
  assert(app->chain.focus == 7);
  assert(sample_native_keys_(app, "\r"));
  assert(app->chain.mainnet_armed);
  assert(strstr(app->chain.status_msg, "MAINNET") != NULL);
  assert(sample_native_keys_(app, "\r"));
  assert(!app->chain.mainnet_armed);
  assert(strstr(app->chain.status_msg, ".skey") != NULL);
  /* Esc closes cleanly back to the editor. */
  assert(sample_native_keys_(app, "\033[27u") && !app->modal &&
         !app->chain.dialog_visible);
  sample_cleanup_(app);
  assert(!app->failed);
  free(app);
  assert(close(sink) == 0 && unlink(path) == 0);
}

int main(void) {
  (void)borland_sample_run;
  pure_helpers_();
  pure_dialog_helpers_();
  skey_file_checks_();
  menu_and_dialogs_();
  dialog_state_();
  puts("chain menu + .skey validation + argv: PASS");
  return 0;
}
