/* CABOL-family regression: branded profiles for TurboCABOL, TurboPasCard,
 * TurboAdaBasic, TurboCardaLog, and TurboKarda — extension detection,
 * syntax roles, outlines, fake-compiler compile/run argv, and LSP/DAP
 * readiness. Usage: test_sample_cabol_languages <fake-compiler-path>.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#define _POSIX_C_SOURCE 200809L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <stdint.h>
#define TIMUI_IMPLEMENTATION
#include "timui.h"
#define TIMUI_BORLAND_LEGACY_OPTION_TEXT
#define TIMUI_BORLAND_IMPLEMENTATION
#include "timui_borland.h"
#include "../../borland_sample.h"
#include "../sample_native_fixture.h"
#include <assert.h>
#include <poll.h>
#include <stdio.h>

static SampleApp *g_app;
static uint64_t g_next_id = 1000;

static void cabol_snapshot_(const char *text, TimuiBorlandTextBuffer **buf,
                            TimuiBorlandTextSnapshot *snap) {
  TimuiBorlandTextOptions options =
      TIMUI_BORLAND_TEXT_OPTIONS_INIT(g_next_id++, 1);
  options.max_bytes = 65536;
  options.max_lines = 4096;
  options.max_history_bytes = 65536;
  options.max_history_units = 64;
  assert(timui_borland_text_create(&g_app->context, &options,
                                   (TimuiBorlandSpan){text, strlen(text)},
                                   buf) == TIMUI_BORLAND_OK);
  assert(timui_borland_text_snapshot(*buf, snap) == TIMUI_BORLAND_OK);
}

/* Role of the first span covering `needle`, or PLAIN when none does. */
static TimuiBorlandSyntaxRole cabol_role_(const SampleLanguageProfile *lang,
                                          const char *text,
                                          const char *needle) {
  TimuiBorlandTextBuffer *buf = NULL;
  TimuiBorlandTextSnapshot snap;
  const TimuiBorlandDecoration *spans = NULL;
  size_t count = 0, i, off;
  TimuiBorlandSyntaxRole role = TIMUI_BORLAND_SYNTAX_PLAIN;
  const char *found = strstr(text, needle);
  assert(found);
  off = (size_t)(found - text);
  cabol_snapshot_(text, &buf, &snap);
  /* Each role probe is independent: reset the bump scratch so repeated
   * probes over long texts cannot exhaust it (the app resets per frame). */
  timui_borland_scratch_reset(&g_app->scratch);
  assert(lang->tokenize(NULL, &snap, &g_app->scratch, &spans, &count) ==
         TIMUI_BORLAND_OK);
  for (i = 0; i < count; ++i) {
    if (spans[i].start <= off && off < spans[i].end) {
      role = spans[i].role;
      break;
    }
  }
  assert(timui_borland_text_destroy(&buf) == TIMUI_BORLAND_OK);
  return role;
}

static void cabol_outline_has_(const SampleLanguageProfile *lang,
                               const char *text, const char *name) {
  TimuiBorlandTextBuffer *buf = NULL;
  TimuiBorlandTextSnapshot snap;
  SampleSymbol syms[32];
  size_t count, i;
  bool found = false;
  cabol_snapshot_(text, &buf, &snap);
  count = lang->parse_outline(&snap, syms, 32);
  for (i = 0; i < count; ++i)
    if (!strcmp(syms[i].name, name))
      found = true;
  assert(found);
  assert(timui_borland_text_destroy(&buf) == TIMUI_BORLAND_OK);
}

static void cabol_outline_lacks_(const SampleLanguageProfile *lang,
                                 const char *text, const char *name) {
  TimuiBorlandTextBuffer *buf = NULL;
  TimuiBorlandTextSnapshot snap;
  SampleSymbol syms[32];
  size_t count, i;
  cabol_snapshot_(text, &buf, &snap);
  count = lang->parse_outline(&snap, syms, 32);
  for (i = 0; i < count; ++i)
    assert(strcmp(syms[i].name, name));
  assert(timui_borland_text_destroy(&buf) == TIMUI_BORLAND_OK);
}

#define CHECK_ROLE(lang, text, needle, want)                                   \
  do {                                                                         \
    TimuiBorlandSyntaxRole got_ = cabol_role_((lang), (text), (needle));       \
    if (got_ != (want)) {                                                      \
      fprintf(stderr, "role[%s] '%s': got %d want %d\n", (lang)->name,         \
              (needle), (int)got_, (int)(want));                               \
      assert(0);                                                               \
    }                                                                          \
  } while (0)

static void cabol_all_syntax_(void) {
  const SampleLanguageProfile *cabol = sample_language_by_name_("TurboCABOL");
  const SampleLanguageProfile *pascard = sample_language_by_name_("pascard");
  const SampleLanguageProfile *adabasic = sample_language_by_name_("adabasic");
  const SampleLanguageProfile *cardalog = sample_language_by_name_("clog");
  const SampleLanguageProfile *karda = sample_language_by_name_("karda");
  const SampleLanguageProfile *uplcc = sample_language_by_name_("TurboUplC");
  const SampleLanguageProfile *cardaql = sample_language_by_name_("cardaql");
  const SampleLanguageProfile *spada = sample_language_by_name_("TurboSPADA");
  const SampleLanguageProfile *forthano =
      sample_language_by_name_("TurboForthano");
  const SampleLanguageProfile *lamada = sample_language_by_name_("TurboLamAda");
  const SampleLanguageProfile *linada = sample_language_by_name_("TurboLinAda");
  const SampleLanguageProfile *adatalk =
      sample_language_by_name_("TurboAdaTalk");
  const SampleLanguageProfile *objuplc =
      sample_language_by_name_("TurboObjUplC");
  static const char cabol_text[] =
      "IDENTIFICATION DIVISION.\n"
      "       *> floating comment words\n"
      "       * column star comment\n"
      "       / slash comment line\n"
      "       DATA DIVISION.\n"
      "       WORKING-STORAGE SECTION.\n"
      "       01 WS-AMOUNT PIC 9(4).99.\n"
      "       PROCEDURE DIVISION.\n"
      "       MAIN-PARA.\n"
      "           move x\"DEADBEEF\" TO WS-AMOUNT\n"
      "           COMPUTE WS-AMOUNT = 01 + 2.\n";
  static const char pascard_text[] = "{$MODE OBJFPC}\n"
                                     "program Demo;\n"
                                     "(* block comment *)\n"
                                     "{ brace comment }\n"
                                     "uses plutus;\n"
                                     "function CheckIt(x: integer): boolean;\n"
                                     "const S = 'hi';\n"
                                     "begin\n"
                                     "  // line comment\n"
                                     "  # hash comment\n"
                                     "  if x = 42 then accept;\n"
                                     "end.\n";
  static const char adabasic_text[] =
      "CONTRACT Demo TARGET plutus-v3\n"
      "VALIDATOR Spend\n"
      "  DIM amt AS Integer = 42\n"
      "  DIM s AS String = \"hi \"\"q\"\"\"\n"
      "  DIM From AS Integer = 0\n"
      "  DIM Goto AS Integer = 0\n"
      "  ' comment here\n"
      "  REM another comment\n"
      "  SELECT CASE amt\n"
      "  CASE 1\n"
      "    ACCEPT\n"
      "  END SELECT\n"
      "END VALIDATOR\n"
      "FUNCTION Helper(x AS Integer) AS Integer\n"
      "  RETURN x\n"
      "END FUNCTION\n"
      "TYPE Point CONSTR 121\n"
      "ENUM Color\n";
  static const char cardalog_text[] =
      ":- module(demo).\n"
      "% line comment\n"
      "/* block comment */\n"
      "spend(Tx, Ws) :- tx_signed_by(Tx, Ws), Ws = 0x2A.\n"
      "check(Name) :- append(Name, \"x\", _Out), Name = 'atom'.\n";
  static const char karda_text[] = "total: +/ amounts\n"
                                   "/LINE comment here\n"
                                   "masked: xs @ & mask\n"
                                   "hex: 0xDEAD\n"
                                   "flag: 1b\n"
                                   "sym: `mint`token\n"
                                   "msg: \"hi\"\n"
                                   "select from where\n"
                                   "pair: a <= b\n";
  static const char upc_text[] =
      "#pragma target cardano-uplc-v3\n"
      "// line comment\n"
      "/* block comment */\n"
      "typedef struct {\n"
      "    pkh_t beneficiary;\n"
      "    plutus_int_t lock_time;\n"
      "} VestingDatum;\n"
      "[[plutus::validator(spending)]]\n"
      "bool vesting(const ScriptContext *ctx) {\n"
      "    return plutus_starts_at_or_after(ctx, 42);\n"
      "}\n"
      "static int helper(void) { return 1; }\n"
      "const char *msg = \"hi\";\n";
  static const char upql_text[] =
      "-- sql comment\n"
      "/* block comment */\n"
      "TARGET CARDANO_UPLC_V3;\n"
      "CREATE TYPE VestingDatum AS (\n"
      "    beneficiary BYTES(28),\n"
      "    lock_time INT\n"
      ");\n"
      "CREATE VALIDATOR Vesting (SPENDING)\n"
      "  DATUM d VestingDatum\n"
      "AS\n"
      "  ASSERT signed_ok:\n"
      "    EXISTS (SELECT 1 FROM tx_signatories s WHERE "
      "s.pkh = d.beneficiary)\n"
      "    AND VALIDITY_STARTS_AT_OR_AFTER(d.lock_time);\n"
      "CREATE FUNCTION helper AS SELECT COALESCE(SUM(o.lovelace), 0) "
      "FROM tx_outputs o WHERE PAYS_PKH(o, d.beneficiary);\n"
      "CREATE VIEW v AS SELECT 'it''s' FROM tx_outputs;\n"
      "select 1 from tx_outputs where true;\n";
  static const char spada_text[] =
      "-- spada comment\n"
      "with Ada.Text_IO; use Ada.Text_IO;\n"
      "pragma Spark_Mode (On);\n"
      "package Vesting is\n"
      "   type Vesting_Datum is record\n"
      "      Beneficiary : Pub_Key_Hash;\n"
      "      Deadline    : Posix_Time;\n"
      "      Amount    : Lovelace;\n"
      "   end record;\n"
      "   type Hash is new Pkh;\n"
      "   subtype Amount_Range is Lovelace range 0 .. 1_000_000;\n"
      "   function Validate (Ok : Boolean) return Boolean\n"
      "     with Pre => Valid (Ok),\n"
      "          Post => True,\n"
      "          Global => null,\n"
      "          Depends => null,\n"
      "          Contract_Cases => (True => True);\n"
      "   procedure Main is\n"
      "      X : array (1 .. 3) of Integer;\n"
      "      G : Boolean with Ghost;\n"
      "      S : constant String := \"hi \"\"q\"\"\";\n"
      "   begin\n"
      "      pragma Assert (True);\n"
      "      if not Ok and then True or else False then\n"
      "         return;\n"
      "      elsif Ok then\n"
      "         null;\n"
      "      else\n"
      "         null;\n"
      "      end if;\n"
      "      for I in 1 .. 3 loop\n"
      "         case I is\n"
      "         when 1 => null;\n"
      "         when others => null;\n"
      "         end case;\n"
      "      end loop;\n"
      "      X (1) := 1 xor 2;\n"
      "      X (2) := 7 mod 3;\n"
      "      X (3) := 7 rem 3;\n"
      "   end Main;\n"
      "end Vesting;\n"
      "package body Vesting is\n"
      "   function Validate (Ok : Boolean) return Boolean is\n"
      "   begin\n"
      "      return True;\n"
      "   end Validate;\n"
      "end Vesting;\n";
  static const char forthano_text[] =
      "\\ forthano comment words\n"
      "PARAM OWNER PKH\n"
      "RECORD VESTING-DATUM 0 BENEFICIARY:PKH END\n"
      ": VALIDATE ( datum data -- bool )\n"
      "  DROP\n"
      "  DUP >BENEFICIARY SIGNED-BY?\n"
      "  SWAP >DEADLINE STARTS-AFTER?\n"
      "  AND ;\n"
      ": FEE ( lov bps -- lov ) 10000 */ ;\n"
      ": MSG .\" hi\" ;\n"
      "ENTRY SPENDING VALIDATE\n";
  static const char lamada_text[] =
      ";; lamada comment\n"
      "(module vesting\n"
      "  (define-record vesting-datum 0\n"
      "    (beneficiary pkh) (deadline posix-time))\n"
      "  (define-syntax-rule (require-signed-by who)\n"
      "    (require! (signed-by? who) \"signatory missing\"))\n"
      "  (define (fee pot bps) 10000)\n"
      "  (define-validator vesting spending\n"
      "    ((datum vesting-datum) (redeemer data))\n"
      "    (require-signed-by (vesting-datum-beneficiary datum))\n"
      "    (starts-after? (vesting-datum-deadline datum))))\n";
  static const char linada_text[] =
      "// linada comment\n"
      "validator Vesting {\n"
      "  datum record VestingDatum @0 {\n"
      "    beneficiary: Pkh,\n"
      "    deadline: PosixTime\n"
      "  }\n"
      "  redeemer opaque OpaqueRedeemer;\n"
      "  invariant ok(p: Pkh) -> Bool {\n"
      "    return tx.signed_by(p);\n"
      "  }\n"
      "  spending validate(own: OwnInput, r: OpaqueRedeemer) -> Bool {\n"
      "    if tx.starts_strictly_after(p) {\n"
      "      authorize_spend(own, p);\n"
      "      return true;\n"
      "    }\n"
      "    reject(own, \"not yet\");\n"
      "    return false;\n"
      "  }\n"
      "}\n";
  static const char adatalk_text[] =
      "\"adatalk comment words\"\n"
      "Validator subclass: Vesting [\n"
      "    datum VestingDatum tag: 0 [\n"
      "        beneficiary : Pkh.\n"
      "    ]\n"
      "    redeemer VestingRedeemer opaque.\n"
      "    validate: datum redeeming: redeemer [\n"
      "        \"method comment here\"\n"
      "        | tx |\n"
      "        tx := self txInfo.\n"
      "        ^ (tx signatories includes: datum beneficiary)\n"
      "            and: [ tx validityRange startsStrictlyAfter: datum deadline "
      "]\n"
      "    ]\n"
      "]\n";
  static const char objuplc_text[] =
      "// objuplc comment words\n"
      "@record VestingDatum { Pkh beneficiary; PosixTime deadline; }\n"
      "@opaque OpaqueRedeemer;\n"
      "@validator(spending) Vesting\n"
      "@implementation Vesting\n"
      "- (Bool)validate:(VestingDatum)datum redeeming:(OpaqueRedeemer)redeemer "
      "{\n"
      "  TxInfo tx = [self txInfo];\n"
      "  if ([tx validityStartsAfter:datum.deadline]) {\n"
      "    require([tx isSignedBy:datum.beneficiary]);\n"
      "    return true;\n"
      "  }\n"
      "  return false;\n"
      "}\n"
      "@end\n";
  assert(cabol && pascard && adabasic && cardalog && karda && uplcc &&
         cardaql && spada && forthano && lamada && linada && adatalk &&
         objuplc);

  /* CABOL */
  CHECK_ROLE(cabol, cabol_text, "IDENTIFICATION", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cabol, cabol_text, "move", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cabol, cabol_text, "*> floating", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cabol, cabol_text, "* column", TIMUI_BORLAND_SYNTAX_COMMENT);
  /* lexer.mll: '/' is always DIVIDE, never a comment (only '*>' anywhere
   * and '*' as first non-blank are). A line-start '/' must not highlight
   * as COMMENT. */
  assert(cabol_role_(cabol, cabol_text, "/ slash") !=
         TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cabol, cabol_text, "x\"DEADBEEF\"", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(cabol, cabol_text, "9(4).99", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(cabol, cabol_text, "01", TIMUI_BORLAND_SYNTAX_NUMBER);
  cabol_outline_has_(cabol, cabol_text, "IDENTIFICATION DIVISION");
  cabol_outline_has_(cabol, cabol_text, "DATA DIVISION");
  cabol_outline_has_(cabol, cabol_text, "WORKING-STORAGE");
  cabol_outline_has_(cabol, cabol_text, "PROCEDURE DIVISION");
  cabol_outline_has_(cabol, cabol_text, "MAIN-PARA");

  /* PasCard */
  CHECK_ROLE(pascard, pascard_text, "{$MODE", TIMUI_BORLAND_SYNTAX_PREPROC);
  CHECK_ROLE(pascard, pascard_text, "(* block", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(pascard, pascard_text, "{ brace", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(pascard, pascard_text, "// line", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(pascard, pascard_text, "# hash", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(pascard, pascard_text, "program", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(pascard, pascard_text, "'hi'", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(pascard, pascard_text, "42", TIMUI_BORLAND_SYNTAX_NUMBER);
  cabol_outline_has_(pascard, pascard_text, "Demo");
  cabol_outline_has_(pascard, pascard_text, "CheckIt");
  /* PasCard strings treat backslashes literally: 'C:\' terminates at the
   * closing quote, so the following keyword is KEYWORD, not STRING. */
  {
    static const char pascard_escape_text[] =
        "const S = 'foo\\';\n"
        "function AfterEscape(x: integer);\n";
    CHECK_ROLE(pascard, pascard_escape_text, "'foo\\'",
               TIMUI_BORLAND_SYNTAX_STRING);
    CHECK_ROLE(pascard, pascard_escape_text, "function",
               TIMUI_BORLAND_SYNTAX_KEYWORD);
  }
  /* Commented-out declarations never reach the PasCard outline. */
  {
    static const char pascard_ghost_text[] = "{\n"
                                             "function GhostBrace();\n"
                                             "}\n"
                                             "(*\n"
                                             "function GhostParen();\n"
                                             "*)\n"
                                             "{ function GhostInline }\n"
                                             "(* function GhostParenInline *)\n"
                                             "// function GhostLine\n"
                                             "# function GhostHash\n"
                                             "function RealOne();\n";
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostBrace");
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostParen");
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostInline");
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostParenInline");
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostLine");
    cabol_outline_lacks_(pascard, pascard_ghost_text, "GhostHash");
    cabol_outline_has_(pascard, pascard_ghost_text, "RealOne");
  }

  /* AdaBasic */
  CHECK_ROLE(adabasic, adabasic_text, "' comment",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(adabasic, adabasic_text, "REM another",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(adabasic, adabasic_text, "SELECT", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adabasic, adabasic_text, "CASE", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adabasic, adabasic_text, "42", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(adabasic, adabasic_text, "\"hi", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(adabasic, adabasic_text, "From", TIMUI_BORLAND_SYNTAX_PLAIN);
  CHECK_ROLE(adabasic, adabasic_text, "Goto", TIMUI_BORLAND_SYNTAX_PLAIN);
  cabol_outline_has_(adabasic, adabasic_text, "Demo");
  cabol_outline_has_(adabasic, adabasic_text, "Spend");
  cabol_outline_has_(adabasic, adabasic_text, "Helper");
  cabol_outline_has_(adabasic, adabasic_text, "Point");
  cabol_outline_has_(adabasic, adabasic_text, "Color");
  /* AdaBasic strings treat backslashes literally: "foo\" terminates at
   * the closing quote, so the following keyword is KEYWORD, not STRING. */
  {
    static const char adabasic_escape_after[] =
        "DIM s AS String = \"foo\\\"\n"
        "FUNCTION AfterEscape() AS Integer\n";
    CHECK_ROLE(adabasic, adabasic_escape_after, "\"foo\\\"",
               TIMUI_BORLAND_SYNTAX_STRING);
    CHECK_ROLE(adabasic, adabasic_escape_after, "FUNCTION",
               TIMUI_BORLAND_SYNTAX_KEYWORD);
  }

  /* CardaLog */
  CHECK_ROLE(cardalog, cardalog_text, ":-", TIMUI_BORLAND_SYNTAX_PREPROC);
  CHECK_ROLE(cardalog, cardalog_text, "% line", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cardalog, cardalog_text, "/* block", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cardalog, cardalog_text, "Tx", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(cardalog, cardalog_text, "0x2A", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(cardalog, cardalog_text, "'atom'", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(cardalog, cardalog_text, "\"x\"", TIMUI_BORLAND_SYNTAX_STRING);
  cabol_outline_has_(cardalog, cardalog_text, "demo");
  cabol_outline_has_(cardalog, cardalog_text, "spend");
  cabol_outline_has_(cardalog, cardalog_text, "check");

  /* Karda */
  CHECK_ROLE(karda, karda_text, "+/", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(karda, karda_text, "/ amounts", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(karda, karda_text, "/LINE", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(karda, karda_text, "@", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(karda, karda_text, "&", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(karda, karda_text, "0xDEAD", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(karda, karda_text, "1b", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(karda, karda_text, "`mint`", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(karda, karda_text, "\"hi\"", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(karda, karda_text, "select", TIMUI_BORLAND_SYNTAX_PLAIN);
  CHECK_ROLE(karda, karda_text, "from", TIMUI_BORLAND_SYNTAX_PLAIN);
  CHECK_ROLE(karda, karda_text, "where", TIMUI_BORLAND_SYNTAX_PLAIN);
  CHECK_ROLE(karda, karda_text, "<=", TIMUI_BORLAND_SYNTAX_KEYWORD);
  cabol_outline_has_(karda, karda_text, "total");
  cabol_outline_has_(karda, karda_text, "masked");
  cabol_outline_has_(karda, karda_text, "hex");
  cabol_outline_has_(karda, karda_text, "pair");

  /* TurboUplC (.upc) */
  CHECK_ROLE(uplcc, upc_text, "#pragma", TIMUI_BORLAND_SYNTAX_PREPROC);
  CHECK_ROLE(uplcc, upc_text, "// line", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(uplcc, upc_text, "/* block", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(uplcc, upc_text, "[[plutus::validator(spending)]]",
             TIMUI_BORLAND_SYNTAX_PREPROC);
  CHECK_ROLE(uplcc, upc_text, "typedef", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(uplcc, upc_text, "pkh_t", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(uplcc, upc_text, "plutus_int_t", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(uplcc, upc_text, "return", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(uplcc, upc_text, "42", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(uplcc, upc_text, "\"hi\"", TIMUI_BORLAND_SYNTAX_STRING);
  cabol_outline_has_(uplcc, upc_text, "VestingDatum");
  cabol_outline_has_(uplcc, upc_text, "vesting");
  cabol_outline_has_(uplcc, upc_text, "helper");

  /* TurboCardaQL (.upql): SQL keywords are case-insensitive here. */
  CHECK_ROLE(cardaql, upql_text, "-- sql", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cardaql, upql_text, "/* block", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(cardaql, upql_text, "SELECT", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cardaql, upql_text, "select 1", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cardaql, upql_text, "CREATE", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cardaql, upql_text, "COALESCE", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(cardaql, upql_text, "28", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(cardaql, upql_text, "'it''s'", TIMUI_BORLAND_SYNTAX_STRING);
  cabol_outline_has_(cardaql, upql_text, "VestingDatum");
  cabol_outline_has_(cardaql, upql_text, "Vesting");
  cabol_outline_has_(cardaql, upql_text, "helper");
  cabol_outline_has_(cardaql, upql_text, "v");

  /* TurboSPADA (.ada): SPARK/Ada 2012+, case-insensitive keywords. */
  CHECK_ROLE(spada, spada_text, "-- spada", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(spada, spada_text, "with Ada", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "use Ada", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Spark_Mode", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "package Vesting",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Vesting is", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "body Vesting", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "type Vesting_Datum",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "is record", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "record;", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "subtype Amount_Range",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Lovelace range", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "range 0", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Pkh;", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Pub_Key_Hash", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(spada, spada_text, "1_000_000", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(spada, spada_text, "\"hi ", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(spada, spada_text, "function Validate",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "procedure Main", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "return Boolean", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Pre =>", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Post =>", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Global =>", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Depends =>", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Contract_Cases =>",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Valid (Ok)", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "array (1", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "of Integer", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Ghost;", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "begin\n", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "Assert (", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "if not", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "not Ok", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "and then", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "then\n", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "or else", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "elsif Ok", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "else\n", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "return;", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "for I in", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "in 1 ..", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "loop\n", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "case I is", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "when 1", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "xor 2", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "mod 3", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "rem 3", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "True", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(spada, spada_text, "False", TIMUI_BORLAND_SYNTAX_KEYWORD);
  cabol_outline_has_(spada, spada_text, "Vesting");
  cabol_outline_has_(spada, spada_text, "Vesting_Datum");
  cabol_outline_has_(spada, spada_text, "Validate");
  cabol_outline_has_(spada, spada_text, "Main");

  /* TurboForthano (.4th): `\` and `( ... )` comments, word tokens. */
  CHECK_ROLE(forthano, forthano_text, "\\ forthano",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(forthano, forthano_text, "( datum", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(forthano, forthano_text, "PARAM", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, "PKH", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(forthano, forthano_text, "RECORD", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, ": VALIDATE",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, "DROP", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, "DUP", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, "AND", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, ";\n", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(forthano, forthano_text, "10000", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(forthano, forthano_text, "\" hi\"", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(forthano, forthano_text, "*/", TIMUI_BORLAND_SYNTAX_KEYWORD);
  cabol_outline_has_(forthano, forthano_text, "VESTING-DATUM");
  cabol_outline_has_(forthano, forthano_text, "VALIDATE");
  cabol_outline_has_(forthano, forthano_text, "FEE");
  cabol_outline_has_(forthano, forthano_text, "OWNER");

  /* TurboLamAda (.lama): Scheme forms, hygienic macros, `;` comments. */
  CHECK_ROLE(lamada, lamada_text, ";; lamada", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(lamada, lamada_text, "module", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "define-record",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "pkh", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(lamada, lamada_text, "posix-time", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(lamada, lamada_text, "define-syntax-rule",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "\"signatory missing\"",
             TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(lamada, lamada_text, "10000", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(lamada, lamada_text, "define-validator",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "signed-by?", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "starts-after?",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(lamada, lamada_text, "data)", TIMUI_BORLAND_SYNTAX_TYPE);
  cabol_outline_has_(lamada, lamada_text, "vesting");
  cabol_outline_has_(lamada, lamada_text, "vesting-datum");
  cabol_outline_has_(lamada, lamada_text, "require-signed-by");
  cabol_outline_has_(lamada, lamada_text, "fee");

  /* TurboLinAda (.lina): ownership forms, `//` comments. */
  CHECK_ROLE(linada, linada_text, "// linada", TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(linada, linada_text, "validator", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "datum record", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "record VestingDatum",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "Pkh", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(linada, linada_text, "PosixTime", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(linada, linada_text, "opaque", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "invariant", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "Bool", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(linada, linada_text, "return tx", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "0 {", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(linada, linada_text, "\"not yet\"", TIMUI_BORLAND_SYNTAX_STRING);
  CHECK_ROLE(linada, linada_text, "true", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(linada, linada_text, "spending validate",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  cabol_outline_has_(linada, linada_text, "Vesting");
  cabol_outline_has_(linada, linada_text, "VestingDatum");
  cabol_outline_has_(linada, linada_text, "OpaqueRedeemer");
  cabol_outline_has_(linada, linada_text, "ok");
  cabol_outline_has_(linada, linada_text, "validate");

  /* TurboAdaTalk (.atalk): `"..."` comments, keyword selectors. */
  CHECK_ROLE(adatalk, adatalk_text, "\"adatalk comment",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(adatalk, adatalk_text, "subclass:", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "datum ", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "tag:", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "opaque", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "validate:", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "\"method comment",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(adatalk, adatalk_text, "self txInfo",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(adatalk, adatalk_text, "Vesting", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(adatalk, adatalk_text, "Pkh.", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(adatalk, adatalk_text, "0 [", TIMUI_BORLAND_SYNTAX_NUMBER);
  CHECK_ROLE(adatalk, adatalk_text, "redeemer ", TIMUI_BORLAND_SYNTAX_KEYWORD);
  cabol_outline_has_(adatalk, adatalk_text, "Vesting");
  cabol_outline_has_(adatalk, adatalk_text, "validate");
  cabol_outline_has_(adatalk, adatalk_text, "VestingDatum");
  cabol_outline_has_(adatalk, adatalk_text, "VestingRedeemer");
  CHECK_ROLE(objuplc, objuplc_text, "// objuplc comment",
             TIMUI_BORLAND_SYNTAX_COMMENT);
  CHECK_ROLE(objuplc, objuplc_text, "@record", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "@opaque", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "@validator", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "@implementation",
             TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "@end", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "require", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "true", TIMUI_BORLAND_SYNTAX_KEYWORD);
  CHECK_ROLE(objuplc, objuplc_text, "VestingDatum", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(objuplc, objuplc_text, "Pkh", TIMUI_BORLAND_SYNTAX_TYPE);
  CHECK_ROLE(objuplc, objuplc_text, "Bool", TIMUI_BORLAND_SYNTAX_TYPE);
  cabol_outline_has_(objuplc, objuplc_text, "VestingDatum");
  cabol_outline_has_(objuplc, objuplc_text, "OpaqueRedeemer");
  cabol_outline_has_(objuplc, objuplc_text, "Vesting");
}

typedef struct {
  const char *alias, *brand, *ext, *cli_env, *flags_env, *lsp_env, *run_verb,
      *dap_env, *lsp_id;
} FamilyCase;

static void cabol_write_file_(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  assert(fd >= 0);
  assert(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
  assert(close(fd) == 0);
}

static void cabol_run_job_(TurboCJob *job) {
  uint64_t deadline = timui_now_ms() + 8000;
  while (job->state != TURBO_C_JOB_DONE && timui_now_ms() < deadline) {
    TurboCResult r = turbo_c_job_poll(job, timui_now_ms());
    assert(r == TURBO_C_OK);
    if (job->state == TURBO_C_JOB_RUNNING)
      (void)poll(NULL, 0, 5);
  }
  assert(job->state == TURBO_C_JOB_DONE);
  assert(job->outcome == TURBO_C_JOB_EXITED && job->exit_code == 0);
  assert(turbo_c_job_release(job) == TURBO_C_OK);
}

/* Recorded fake-compiler argv lines (one argv word per line). */
static size_t cabol_record_lines_(const char *path, char lines[][512],
                                  size_t cap) {
  FILE *f = fopen(path, "rb");
  size_t n = 0;
  assert(f);
  while (n < cap && fgets(lines[n], (int)sizeof(lines[n]), f)) {
    size_t len = strlen(lines[n]);
    while (len && (lines[n][len - 1u] == '\n' || lines[n][len - 1u] == '\r'))
      lines[n][--len] = 0;
    ++n;
  }
  assert(fclose(f) == 0);
  return n;
}

static bool cabol_line_eq_(char lines[][512], size_t count, const char *want) {
  size_t i;
  for (i = 0; i < count; ++i)
    if (!strcmp(lines[i], want))
      return true;
  return false;
}

static void cabol_family_case_(const FamilyCase *c, const char *fake,
                               unsigned index) {
  const SampleLanguageProfile *lang = sample_language_by_name_(c->alias);
  const SampleWorkbenchProfile *prof;
  char src[128], out[160], record[128], flags[256];
  char lines[32][512];
  size_t count, i;
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJobOptions options = {8000, 80, TURBO_C_OUTPUT_BYTES};
  assert(lang);
  assert(lang->compile_verb && !strcmp(lang->compile_verb, "compile"));
  assert(lang->compile_out_ext && !strcmp(lang->compile_out_ext, ".uplc"));
  assert(lang->check_verb && !strcmp(lang->check_verb, "check"));
  assert(lang->debugger_bin == NULL);
  assert(lang->run_verb && !strcmp(lang->run_verb, "run"));
  assert(lang->lsp_server_bin && !strcmp(lang->lsp_server_bin, "cabol-lsp"));
  assert(lang->dap_adapter_bin && !strcmp(lang->dap_adapter_bin, "cabol-dap"));
  assert(lang->dap_adapter_env && !strcmp(lang->dap_adapter_env, c->dap_env));
  prof = sample_workbench_profile_for_lang_(&sample_profile_turbo_c_, lang);
  assert(prof && prof->default_language == lang);
  assert(!strcmp(prof->title, c->brand));
  assert(strstr(prof->about_title, c->brand));
  assert(strstr(prof->about_headline, c->brand));
  (void)snprintf(src, sizeof src, "/tmp/timui-cabol-%ld-%u.%s", (long)getpid(),
                 index, c->ext);
  (void)snprintf(record, sizeof record, "/tmp/timui-cabol-rec-%ld-%u.txt",
                 (long)getpid(), index);
  assert(sample_language_matches_path_(lang, src));
  assert(sample_workbench_language_for_path_(&sample_profile_editor_, NULL,
                                             src) == lang);
  assert(sample_compile_output_path_(lang, src, out, sizeof out));
  assert(strstr(out, ".uplc") == out + strlen(out) - 5u);

  /* LSP (v0.4.0 unified cabol-lsp): language id matches
   * src/lsp/frontend_kind.ml, static bin is cabol-lsp for all five,
   * per-language env wins, and CABOL_LSP is the shared fallback. */
  assert(lang->lsp_language_id && !strcmp(lang->lsp_language_id, c->lsp_id));
  assert(lang->lsp_server_env && !strcmp(lang->lsp_server_env, c->lsp_env));
  unsetenv(c->lsp_env);
  unsetenv("CABOL_LSP");
  assert(sample_lang_lsp_bin_(lang) &&
         !strcmp(sample_lang_lsp_bin_(lang), "cabol-lsp"));
  assert(setenv("CABOL_LSP", "fake-shared-lsp", 1) == 0);
  assert(!strcmp(sample_lang_lsp_bin_(lang), "fake-shared-lsp"));
  unsetenv("CABOL_LSP");
  assert(setenv(c->lsp_env, "fake-lsp-bin", 1) == 0);
  assert(!strcmp(sample_lang_lsp_bin_(lang), "fake-lsp-bin"));
  if (strcmp(c->lsp_env, "CABOL_LSP")) {
    assert(setenv("CABOL_LSP", "fake-shared-lsp", 1) == 0);
    assert(!strcmp(sample_lang_lsp_bin_(lang), "fake-lsp-bin"));
    unsetenv("CABOL_LSP");
  }
  unsetenv(c->lsp_env);

  /* DAP (shared cabol-dap): per-language env wins, CABOL_DAP is the
   * shared fallback, otherwise the static cabol-dap bin; the legacy
   * debugger_bin stays NULL (asserted above). */
  unsetenv(c->dap_env);
  unsetenv("CABOL_DAP");
  assert(sample_lang_dap_adapter_(lang) &&
         !strcmp(sample_lang_dap_adapter_(lang), "cabol-dap"));
  assert(setenv("CABOL_DAP", "fake-shared-dap", 1) == 0);
  assert(!strcmp(sample_lang_dap_adapter_(lang), "fake-shared-dap"));
  unsetenv("CABOL_DAP");
  assert(setenv(c->dap_env, "fake-dap-bin", 1) == 0);
  assert(!strcmp(sample_lang_dap_adapter_(lang), "fake-dap-bin"));
  if (strcmp(c->dap_env, "CABOL_DAP")) {
    assert(setenv("CABOL_DAP", "fake-shared-dap", 1) == 0);
    assert(!strcmp(sample_lang_dap_adapter_(lang), "fake-dap-bin"));
    unsetenv("CABOL_DAP");
  }
  unsetenv(c->dap_env);

  cabol_write_file_(src, "sample\n");
  assert(setenv(c->cli_env, fake, 1) == 0);
  (void)snprintf(flags, sizeof flags, "--record %s", record);
  assert(setenv(c->flags_env, flags, 1) == 0);
  assert(!strcmp(sample_lang_compiler_(lang), fake));

  /* Compile: <cli> compile [flags] FILE -o <stem>.uplc */
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang),
                                 sample_lang_cflags_(lang), lang->compile_verb,
                                 src, out, options,
                                 timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  count = cabol_record_lines_(record, lines, 32);
  assert(count >= 6);
  assert(!strcmp(lines[0], fake));
  assert(!strcmp(lines[1], "compile"));
  assert(cabol_line_eq_(lines, count, src));
  assert(cabol_line_eq_(lines, count, "-o"));
  assert(cabol_line_eq_(lines, count, out));
  for (i = 0; i < count; ++i)
    if (!strcmp(lines[i], "-o"))
      assert(i + 1u < count && !strcmp(lines[i + 1u], out));

  if (c->run_verb) {
    assert(lang->run_verb && !strcmp(lang->run_verb, c->run_verb));
    assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang),
                                   sample_lang_cflags_(lang), lang->run_verb,
                                   src, NULL, options,
                                   timui_now_ms()) == TURBO_C_OK);
    cabol_run_job_(&job);
    count = cabol_record_lines_(record, lines, 32);
    assert(count >= 3);
    assert(!strcmp(lines[0], fake));
    assert(!strcmp(lines[1], c->run_verb));
    assert(cabol_line_eq_(lines, count, src));
    assert(!cabol_line_eq_(lines, count, "-o"));
    /* Run verbs place FILE before flags (`<cli> <verb> FILE [flags...]`):
     * the source operand precedes every flags token such as --record. */
    {
      size_t src_at = count, flags_at = count;
      for (i = 0; i < count; ++i) {
        if (!strcmp(lines[i], src) && src_at == count)
          src_at = i;
        if (!strcmp(lines[i], "--record") && flags_at == count)
          flags_at = i;
      }
      assert(src_at < count && flags_at < count && src_at < flags_at);
      assert(src_at == 2u);
    }
  }
  unsetenv(c->cli_env);
  unsetenv(c->flags_env);
  (void)unlink(out); /* the fake compiler records argv; it writes no .uplc */
  assert(unlink(src) == 0 && unlink(record) == 0);
}

/* Compile output must never equal the source path: `contract.uplc` with
 * `--lang cabol` falls back to appending the extension (`contract.uplc.uplc`).
 */
static void cabol_compile_output_guard_(void) {
  const SampleLanguageProfile *cabol = sample_language_by_name_("cabol");
  char out[256];
  unsigned i;
  assert(cabol);
  assert(sample_compile_output_path_(cabol, "contract.uplc", out, sizeof out));
  assert(!strcmp(out, "contract.uplc.uplc"));
  assert(strcmp(out, "contract.uplc"));
  assert(sample_compile_output_path_(cabol, "foo.cabol", out, sizeof out));
  assert(!strcmp(out, "foo.uplc"));
  for (i = 4u; i < 18u; ++i) {
    const SampleLanguageProfile *lang = sample_all_languages_[i];
    if (i == 9u)
      continue; /* UPLC display profile has no compile_out_ext. */
    assert(lang && lang->compile_out_ext);
    assert(sample_compile_output_path_(lang, "x.uplc", out, sizeof out));
    assert(strcmp(out, "x.uplc"));
    assert(!strcmp(out, "x.uplc.uplc"));
  }
}

/* Branded argv[0] dispatch resolves exact branded profiles (case-insensitive,
 * path- and .exe-tolerant); unknown names fall back to Turbo C. */
static void cabol_argv0_dispatch_(void) {
  assert(sample_workbench_profile_for_argv0_("turbo_cabol") ==
         &sample_profile_cabol_);
  assert(sample_workbench_profile_for_argv0_("turbocabol") ==
         &sample_profile_cabol_);
  assert(sample_workbench_profile_for_argv0_("TurboCABOL") ==
         &sample_profile_cabol_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_pascard") ==
         &sample_profile_pascard_);
  assert(sample_workbench_profile_for_argv0_("turbopascard") ==
         &sample_profile_pascard_);
  assert(sample_workbench_profile_for_argv0_("TurboPasCard") ==
         &sample_profile_pascard_);
  assert(sample_workbench_profile_for_argv0_("turbo_adabasic") ==
         &sample_profile_adabasic_);
  assert(sample_workbench_profile_for_argv0_("turboadabasic") ==
         &sample_profile_adabasic_);
  assert(sample_workbench_profile_for_argv0_("TurboAdaBasic") ==
         &sample_profile_adabasic_);
  assert(sample_workbench_profile_for_argv0_("turbo_cardalog") ==
         &sample_profile_cardalog_);
  assert(sample_workbench_profile_for_argv0_("turbocardalog") ==
         &sample_profile_cardalog_);
  assert(sample_workbench_profile_for_argv0_("TurboCardaLog") ==
         &sample_profile_cardalog_);
  assert(sample_workbench_profile_for_argv0_("turbo_karda") ==
         &sample_profile_karda_);
  assert(sample_workbench_profile_for_argv0_("turbokarda") ==
         &sample_profile_karda_);
  assert(sample_workbench_profile_for_argv0_("TurboKarda") ==
         &sample_profile_karda_);
  assert(sample_workbench_profile_for_argv0_("turbo_karda.exe") ==
         &sample_profile_karda_);
  assert(sample_workbench_profile_for_argv0_("turbo_uplc") ==
         &sample_profile_uplcc_);
  assert(sample_workbench_profile_for_argv0_("turbouplc") ==
         &sample_profile_uplcc_);
  assert(sample_workbench_profile_for_argv0_("TurboUplC") ==
         &sample_profile_uplcc_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_uplc") ==
         &sample_profile_uplcc_);
  assert(sample_workbench_profile_for_argv0_("turbo_cardaql") ==
         &sample_profile_cardaql_);
  assert(sample_workbench_profile_for_argv0_("turbocardaql") ==
         &sample_profile_cardaql_);
  assert(sample_workbench_profile_for_argv0_("TurboCardaQL") ==
         &sample_profile_cardaql_);
  assert(sample_workbench_profile_for_argv0_("turbo_spada") ==
         &sample_profile_spada_);
  assert(sample_workbench_profile_for_argv0_("turbospada") ==
         &sample_profile_spada_);
  assert(sample_workbench_profile_for_argv0_("TurboSPADA") ==
         &sample_profile_spada_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_spada") ==
         &sample_profile_spada_);
  assert(sample_workbench_profile_for_argv0_("turbo_forthano") ==
         &sample_profile_forthano_);
  assert(sample_workbench_profile_for_argv0_("turboforthano") ==
         &sample_profile_forthano_);
  assert(sample_workbench_profile_for_argv0_("TurboForthano") ==
         &sample_profile_forthano_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_forthano") ==
         &sample_profile_forthano_);
  assert(sample_workbench_profile_for_argv0_("turbo_lamada") ==
         &sample_profile_lamada_);
  assert(sample_workbench_profile_for_argv0_("turbolamada") ==
         &sample_profile_lamada_);
  assert(sample_workbench_profile_for_argv0_("TurboLamAda") ==
         &sample_profile_lamada_);
  assert(sample_workbench_profile_for_argv0_("turbo_linada") ==
         &sample_profile_linada_);
  assert(sample_workbench_profile_for_argv0_("turbolinada") ==
         &sample_profile_linada_);
  assert(sample_workbench_profile_for_argv0_("TurboLinAda") ==
         &sample_profile_linada_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_linada") ==
         &sample_profile_linada_);
  assert(sample_workbench_profile_for_argv0_("turbo_adatalk") ==
         &sample_profile_adatalk_);
  assert(sample_workbench_profile_for_argv0_("turboadatalk") ==
         &sample_profile_adatalk_);
  assert(sample_workbench_profile_for_argv0_("TurboAdaTalk") ==
         &sample_profile_adatalk_);
  assert(sample_workbench_profile_for_argv0_("turbo_objuplc") ==
         &sample_profile_objuplc_);
  assert(sample_workbench_profile_for_argv0_("turboobjuplc") ==
         &sample_profile_objuplc_);
  assert(sample_workbench_profile_for_argv0_("TurboObjUplC") ==
         &sample_profile_objuplc_);
  assert(sample_workbench_profile_for_argv0_("/usr/local/bin/turbo_objuplc") ==
         &sample_profile_objuplc_);
  assert(sample_workbench_profile_for_argv0_("turbo_c") ==
         &sample_profile_turbo_c_);
  assert(sample_workbench_profile_for_argv0_("borland_editor") ==
         &sample_profile_turbo_c_);
  assert(sample_workbench_profile_for_argv0_("something_else") ==
         &sample_profile_turbo_c_);
  assert(sample_workbench_profile_for_argv0_("") == &sample_profile_turbo_c_);
  assert(sample_workbench_profile_for_argv0_(NULL) == &sample_profile_turbo_c_);
}

/* Ctrl-F9 (v0.4.0): all thirteen family languages route Run through the
 * `run` verb into the tool window. The refusal message helper is kept
 * for profiles without a run route, exercised via a synthetic copy. */
static void cabol_ctrlf9_all_run_(void) {
  static const char *const kAll[] = {
      "TurboCABOL",    "TurboPasCard", "TurboAdaBasic", "TurboCardaLog",
      "TurboKarda",    "TurboUplC",    "TurboCardaQL",  "TurboSPADA",
      "TurboForthano", "TurboLamAda",  "TurboLinAda",   "TurboAdaTalk",
      "TurboObjUplC"};
  unsigned i;
  for (i = 0; i < sizeof kAll / sizeof kAll[0]; ++i) {
    const SampleLanguageProfile *lang = sample_language_by_name_(kAll[i]);
    assert(lang && lang->compile_verb &&
           !strcmp(lang->compile_verb, "compile"));
    assert(lang->run_verb && !strcmp(lang->run_verb, "run"));
    assert(lang->check_verb && !strcmp(lang->check_verb, "check"));
  }
  {
    SampleLanguageProfile synth = *sample_language_by_name_("TurboKarda");
    char message[128], want[160];
    synth.run_verb = NULL;
    sample_run_unavailable_message_(&synth, message, sizeof message);
    (void)snprintf(want, sizeof want,
                   "Run: no eval route for %s; use Make (F9)", synth.name);
    assert(!strcmp(message, want));
    assert(sample_lang_lsp_bin_(NULL) == NULL);
    assert(sample_lang_dap_adapter_(NULL) == NULL);
  }
}

/* Uniform `run` argv places FILE before flags: with
 * PASCARDFLAGS='--tx-signer alice' the argv is
 * `<cli> run FILE --tx-signer alice` (the fake compiler's --record
 * operand rides along as extra cc tokens after FILE). CABOL v0.4.0
 * accepts flags on either side of FILE; Turbo uses this one order. */
static void cabol_pascard_run_order_(const char *fake) {
  const SampleLanguageProfile *lang = sample_language_by_name_("pascard");
  char src[128], record[128], cc_env[512];
  char lines[32][512];
  size_t count, i, src_at = 32, tx_at = 32;
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJobOptions options = {8000, 80, TURBO_C_OUTPUT_BYTES};
  assert(lang && lang->run_verb && !strcmp(lang->run_verb, "run"));
  (void)snprintf(src, sizeof src, "/tmp/timui-cabol-run-%ld.pascard",
                 (long)getpid());
  (void)snprintf(record, sizeof record, "/tmp/timui-cabol-evalrec-%ld.txt",
                 (long)getpid());
  (void)snprintf(cc_env, sizeof cc_env, "%s --record %s", fake, record);
  cabol_write_file_(src, "program Demo;\nbegin\nend.\n");
  assert(setenv("PASCARD", cc_env, 1) == 0);
  assert(setenv("PASCARDFLAGS", "--tx-signer alice", 1) == 0);
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang),
                                 sample_lang_cflags_(lang), lang->run_verb, src,
                                 NULL, options, timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  count = cabol_record_lines_(record, lines, 32);
  assert(count >= 7u);
  assert(!strcmp(lines[0], fake));
  assert(!strcmp(lines[1], "run"));
  assert(!strcmp(lines[2], src));
  for (i = 0; i < count; ++i) {
    if (!strcmp(lines[i], src) && src_at == 32u)
      src_at = i;
    if (!strcmp(lines[i], "--tx-signer") && tx_at == 32u)
      tx_at = i;
  }
  assert(src_at < tx_at && tx_at + 1u < count &&
         !strcmp(lines[tx_at + 1u], "alice"));
  unsetenv("PASCARD");
  unsetenv("PASCARDFLAGS");
  assert(unlink(src) == 0 && unlink(record) == 0);
}

/* Check mode (§3) + metrics parsing (§2): --unchecked appends exactly one
 * --unchecked=<nine classes> token after the PASCARDFLAGS tokens in real
 * fake-compiler argv; Checked leaves argv unchanged. The pure metrics
 * parser reads flat_bytes=/cpu=/mem= and refuses incomplete output. */
static void cabol_check_mode_and_metrics_(const char *fake) {
  static const char kToken[] =
      "--unchecked=ledger-context,fault-guards,purpose,payload-shape,"
      "purpose-tag,scriptinfo-payload,txinfo-arity,txoutref-walk,field-kinds";
  const SampleLanguageProfile *lang = sample_language_by_name_("pascard");
  char src[128], out[160], record[128], cc_env[512];
  char eff[TURBO_C_PATH_BYTES];
  char lines[32][512];
  size_t count, i, occurrences;
  const char *cflags, *effective;
  TurboCJob job = TURBO_C_JOB_INIT;
  TurboCJobOptions options = {8000, 80, TURBO_C_OUTPUT_BYTES};
  unsigned long flat = 0;
  unsigned long long cpu = 0, mem = 0;
  char right[160];
  assert(lang && sample_is_family_lang_(lang));
  (void)snprintf(src, sizeof src, "/tmp/timui-cabol-check-%ld.pascard",
                 (long)getpid());
  (void)snprintf(record, sizeof record, "/tmp/timui-cabol-checkrec-%ld.txt",
                 (long)getpid());
  (void)snprintf(cc_env, sizeof cc_env, "%s --record %s", fake, record);
  cabol_write_file_(src, "program Demo;\nbegin\nend.\n");
  assert(sample_compile_output_path_(lang, src, out, sizeof out));
  assert(setenv("PASCARD", cc_env, 1) == 0);
  assert(setenv("PASCARDFLAGS", "--tx-signer alice", 1) == 0);
  cflags = sample_lang_cflags_(lang);
  assert(cflags && !strcmp(cflags, "--tx-signer alice"));

  /* Unchecked: one token, appended after the flags tokens. */
  g_app->check_mode = SAMPLE_CHECK_UNCHECKED;
  effective = sample_effective_flags_(g_app, lang, cflags, eff, sizeof eff);
  assert(effective == eff);
  assert(!strcmp(eff,
                 "--tx-signer alice "
                 "--unchecked=ledger-context,fault-guards,purpose,"
                 "payload-shape,purpose-tag,scriptinfo-payload,txinfo-arity,"
                 "txoutref-walk,field-kinds"));
  occurrences = 0;
  for (i = 0; eff[i]; ++i)
    if (!strncmp(eff + i, "--unchecked=", 12u))
      ++occurrences;
  assert(occurrences == 1u);
  {
    char tiny[8];
    assert(sample_effective_flags_(g_app, lang, cflags, tiny, sizeof tiny) ==
           NULL);
  }
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang), effective,
                                 lang->compile_verb, src, out, options,
                                 timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  count = cabol_record_lines_(record, lines, 32);
  assert(count >= 4u);
  for (i = 0; i + 1u < count; ++i)
    if (!strcmp(lines[i], "alice"))
      break;
  assert(i + 1u < count && !strcmp(lines[i + 1u], kToken));

  /* Checked: flags pass through unchanged, argv byte-identical shape. */
  g_app->check_mode = SAMPLE_CHECK_CHECKED;
  effective = sample_effective_flags_(g_app, lang, cflags, eff, sizeof eff);
  assert(effective == cflags);
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang), effective,
                                 lang->compile_verb, src, out, options,
                                 timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  count = cabol_record_lines_(record, lines, 32);
  assert(count >= 3u);
  assert(!cabol_line_eq_(lines, count, kToken));

  /* Family Make passes --source-map (§10): Checked keeps the language
   * flags plus exactly one --source-map token; Unchecked appends it after
   * the --unchecked token. Real argv carries it to the fake compiler. */
  g_app->check_mode = SAMPLE_CHECK_CHECKED;
  effective = sample_compile_flags_(g_app, lang, cflags, eff, sizeof eff);
  assert(effective == eff);
  assert(!strcmp(eff, "--tx-signer alice --source-map"));
  g_app->check_mode = SAMPLE_CHECK_UNCHECKED;
  effective = sample_compile_flags_(g_app, lang, cflags, eff, sizeof eff);
  assert(effective == eff);
  assert(!strcmp(eff, "--tx-signer alice "
                      "--unchecked=ledger-context,fault-guards,purpose,"
                      "payload-shape,purpose-tag,scriptinfo-payload,"
                      "txinfo-arity,txoutref-walk,field-kinds "
                      "--source-map"));
  occurrences = 0;
  for (i = 0; eff[i]; ++i)
    if (!strncmp(eff + i, "--source-map", 12u))
      ++occurrences;
  assert(occurrences == 1u);
  {
    char tiny[8];
    assert(sample_compile_flags_(g_app, lang, cflags, tiny, sizeof tiny) ==
           NULL);
  }
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang), effective,
                                 lang->compile_verb, src, out, options,
                                 timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  count = cabol_record_lines_(record, lines, 32);
  assert(cabol_line_eq_(lines, count, "--source-map"));
  g_app->check_mode = SAMPLE_CHECK_CHECKED;

  /* C1 regression: unset <LANG>FLAGS env (browser WASM / native unset)
   * must yield "" — never NULL — in Checked mode, so Make does not
   * refuse with "Flags too long". Overflow still returns NULL. */
  assert(unsetenv("PASCARDFLAGS") == 0);
  cflags = sample_lang_cflags_(lang);
  assert(cflags && !strcmp(cflags, ""));
  g_app->check_mode = SAMPLE_CHECK_CHECKED;
  effective = sample_effective_flags_(g_app, lang, cflags, eff, sizeof eff);
  assert(effective && !strcmp(effective, ""));
  effective = sample_effective_flags_(g_app, lang, NULL, eff, sizeof eff);
  assert(effective && !strcmp(effective, ""));
  effective = sample_compile_flags_(g_app, lang, NULL, eff, sizeof eff);
  assert(effective == eff && !strcmp(eff, "--source-map"));
  g_app->check_mode = SAMPLE_CHECK_UNCHECKED;
  effective = sample_effective_flags_(g_app, lang, NULL, eff, sizeof eff);
  assert(effective == eff && strstr(eff, "--unchecked=") == eff);
  assert(turbo_c_job_start_verb_(&job, sample_lang_compiler_(lang), effective,
                                 lang->compile_verb, src, out, options,
                                 timui_now_ms()) == TURBO_C_OK);
  cabol_run_job_(&job);
  g_app->check_mode = SAMPLE_CHECK_CHECKED;

  /* CLI flags parse into BorlandSampleArgs. */
  {
    BorlandSampleArgs args;
    const char *const argv_unchecked[] = {"prog", "--unchecked",
                                          "Demo.pascard"};
    const char *const argv_checked[] = {"prog", "--checked", "Demo.pascard"};
    assert(borland_sample_parse_args(3, argv_unchecked, "new.c", &args) ==
           TURBO_C_OK);
    assert(args.check_mode == 1 && args.check_mode_set);
    assert(borland_sample_parse_args(3, argv_checked, "new.c", &args) ==
           TURBO_C_OK);
    assert(args.check_mode == 0 && args.check_mode_set);
  }

  /* Metrics parser: complete output parses, incomplete refuses. */
  {
    static const char good[] = "flat_bytes=1208\ncpu=20300000 mem=73049\n";
    static const char short_out[] = "flat_bytes=1208 cpu=20300000\n";
    assert(sample_metrics_parse_(good, sizeof good - 1u, &flat, &cpu, &mem) ==
           1);
    assert(flat == 1208ul && cpu == 20300000ull && mem == 73049ull);
    assert(sample_metrics_parse_(short_out, sizeof short_out - 1u, &flat, &cpu,
                                 &mem) == 0);
  }

  /* Status right slot follows check mode + metrics state. */
  g_app->lang_override = lang;
  g_app->metrics.valid = false;
  assert(sample_status_right_text_(g_app, right, sizeof right, NULL, NULL) >
         0u);
  assert(strstr(right, "[Checked]") != NULL);
  g_app->metrics.valid = true;
  g_app->metrics.estimate = true;
  g_app->metrics.flat_bytes = 1208ul;
  g_app->metrics.cpu = 20300000ull;
  g_app->metrics.mem = 73049ull;
  g_app->check_mode = SAMPLE_CHECK_UNCHECKED;
  assert(sample_status_right_text_(g_app, right, sizeof right, NULL, NULL) >
         0u);
  assert(strstr(right, "~1208") != NULL);
  assert(strstr(right, "[--unchecked]") != NULL);
  g_app->lang_override = NULL;
  g_app->metrics.valid = false;
  g_app->metrics.estimate = false;
  g_app->check_mode = SAMPLE_CHECK_CHECKED;

  unsetenv("PASCARD");
  unsetenv("PASCARDFLAGS");
  (void)unlink(out);
  assert(unlink(src) == 0 && unlink(record) == 0);
}

int main(int argc, char **argv) {
  static const FamilyCase kCases[] = {
      {"TurboCABOL", "TurboCABOL", "cabol", "CABOL", "CABOLFLAGS", "CABOL_LSP",
       "run", "CABOL_DAP", "cabol"},
      {"TurboPasCard", "TurboPasCard", "pascard", "PASCARD", "PASCARDFLAGS",
       "PASCARD_LSP", "run", "PASCARD_DAP", "pascard"},
      {"TurboAdaBasic", "TurboAdaBasic", "abas", "ADABASIC", "ADABASICFLAGS",
       "ADABASIC_LSP", "run", "ADABASIC_DAP", "adabasic"},
      {"TurboCardaLog", "TurboCardaLog", "clog", "CARDALOG", "CARDALOGFLAGS",
       "CARDALOG_LSP", "run", "CARDALOG_DAP", "cardalog"},
      {"TurboKarda", "TurboKarda", "karda", "KARDA", "KARDAFLAGS", "KARDA_LSP",
       "run", "KARDA_DAP", "karda"},
      {"TurboUplC", "TurboUplC", "upc", "UPLCC", "UPLCCFLAGS", "UPLC_LSP",
       "run", "UPLC_DAP", "uplc"},
      {"TurboCardaQL", "TurboCardaQL", "upql", "CARDAQL", "CARDAQLFLAGS",
       "CARDAQL_LSP", "run", "CARDAQL_DAP", "cardaql"},
      {"TurboSPADA", "TurboSPADA", "ada", "SPADA", "SPADAFLAGS", "SPADA_LSP",
       "run", "SPADA_DAP", "spada"},
      {"TurboForthano", "TurboForthano", "4th", "FORTHANO", "FORTHANOFLAGS",
       "FORTHANO_LSP", "run", "FORTHANO_DAP", "forthano"},
      {"TurboLamAda", "TurboLamAda", "lama", "LAMADA", "LAMADAFLAGS",
       "LAMADA_LSP", "run", "LAMADA_DAP", "lamada"},
      {"TurboLinAda", "TurboLinAda", "lina", "LINADA", "LINADAFLAGS",
       "LINADA_LSP", "run", "LINADA_DAP", "linada"},
      {"TurboAdaTalk", "TurboAdaTalk", "atalk", "ADATALK", "ADATALKFLAGS",
       "ADATALK_LSP", "run", "ADATALK_DAP", "adatalk"},
      {"TurboObjUplC", "TurboObjUplC", "m", "OBJUPLC", "OBJUPLCFLAGS",
       "OBJUPLC_LSP", "run", "OBJUPLC_DAP", "obj-uplc"}};
  char path[] = "/tmp/timui-cabol-open-XXXXXX";
  int fd, sink;
  unsigned i;
  if (argc < 2) {
    fprintf(stderr, "usage: %s <fake-compiler>\n", argv[0]);
    return 2;
  }
  /* Existing language indices 0..3 untouched; family appended at 4..8,
   * UPLC display profile appended at 9, TurboUplC/TurboCardaQL/TurboSPADA
   * at 10/11/12, Stage 2A editions at 13/14/15/16, TurboObjUplC at 17. */
  assert(!strcmp(sample_all_languages_[0]->name, "C11"));
  assert(!strcmp(sample_all_languages_[1]->name, "Haskell"));
  assert(!strcmp(sample_all_languages_[2]->name, "Scheme"));
  assert(!strcmp(sample_all_languages_[3]->name, "Prolog"));
  assert(sizeof(sample_all_languages_) / sizeof(sample_all_languages_[0]) ==
         18u);
  assert(!strcmp(sample_all_languages_[9]->name, "UPLC"));
  assert(sample_all_languages_[9]->compile_verb == NULL);
  assert(
      sample_language_matches_path_(sample_all_languages_[9], "contract.uplc"));
  assert(sample_language_by_name_("uplc") == sample_all_languages_[9]);
  assert(!strcmp(sample_all_languages_[10]->name, "uplC"));
  assert(sample_all_languages_[10]->compile_verb &&
         !strcmp(sample_all_languages_[10]->compile_verb, "compile"));
  assert(!strcmp(sample_all_languages_[11]->name, "CardaQL"));
  assert(sample_language_matches_path_(sample_all_languages_[10], "x.upc"));
  assert(sample_language_matches_path_(sample_all_languages_[11], "x.upql"));
  assert(!strcmp(sample_all_languages_[12]->name, "SPADA"));
  assert(sample_language_matches_path_(sample_all_languages_[12], "x.ada"));
  assert(!strcmp(sample_all_languages_[13]->name, "Forthano"));
  assert(sample_language_matches_path_(sample_all_languages_[13], "x.4th"));
  assert(!strcmp(sample_all_languages_[14]->name, "LamAda"));
  assert(sample_language_matches_path_(sample_all_languages_[14], "x.lama"));
  assert(!strcmp(sample_all_languages_[15]->name, "LinAda"));
  assert(sample_language_matches_path_(sample_all_languages_[15], "x.lina"));
  assert(!strcmp(sample_all_languages_[16]->name, "AdaTalk"));
  assert(sample_language_matches_path_(sample_all_languages_[16], "x.atalk"));
  assert(!strcmp(sample_all_languages_[17]->name, "Obj-uplC"));
  assert(sample_language_matches_path_(sample_all_languages_[17], "x.m"));
  assert(sample_native_keys_ != NULL && sample_native_step_ != NULL);

  fd = mkstemp(path);
  sink = open("/dev/null", O_WRONLY);
  assert(fd >= 0 && sink >= 0);
  assert(write(fd, "IDENTIFICATION DIVISION.\n", 25) == 25 && close(fd) == 0);
  g_app = sample_native_open_(path, sink, NULL);
  assert(g_app && !g_app->failed);

  cabol_all_syntax_();
  cabol_compile_output_guard_();
  cabol_argv0_dispatch_();
  cabol_ctrlf9_all_run_();
  cabol_pascard_run_order_(argv[1]);
  cabol_check_mode_and_metrics_(argv[1]);
  for (i = 0; i < sizeof kCases / sizeof kCases[0]; ++i)
    cabol_family_case_(&kCases[i], argv[1], i);
  sample_cleanup_(g_app);
  free(g_app);
  assert(close(sink) == 0 && unlink(path) == 0);
  puts("sample cabol languages: profiles/highlight/outline/argv/lsp/dap PASS");
  return 0;
}
