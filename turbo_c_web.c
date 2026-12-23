/* Turbo C browser session over the production sample workbench.
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
#ifndef TURBO_C_NO_HOST
#define TURBO_C_NO_HOST
#endif
#ifndef TIMUI_NO_THREADS
#define TIMUI_NO_THREADS
#endif
#ifndef TIMUI_NO_IMAGES
#define TIMUI_NO_IMAGES
#endif
#ifndef TIMUI_IMPLEMENTATION
#define TIMUI_IMPLEMENTATION
#endif
#include "timui.h"
#ifndef TIMUI_BORLAND_IMPLEMENTATION
#define TIMUI_BORLAND_IMPLEMENTATION
#endif
/* The browser bridge sends explicit Alt reports. Composition and other
 * committed Unicode must not be reinterpreted as legacy terminal Option keys.
 */
#define TIMUI_BORLAND_NO_LEGACY_OPTION_TEXT
#include "timui_borland.h"
#include "borland_sample.h"
#include "turbo_c_web.h"

#include <limits.h>
#ifdef TURBO_C_WEB_TESTING
#include <stdarg.h>
#endif

#ifndef TURBO_C_WEB_CALLOC
#define TURBO_C_WEB_CALLOC calloc
#endif
#ifndef TURBO_C_WEB_MALLOC
#define TURBO_C_WEB_MALLOC malloc
#endif
#ifndef TURBO_C_WEB_FREE
#define TURBO_C_WEB_FREE free
#endif

enum { TURBO_C_WEB_RING_BYTES = 1024 * 1024 };
enum {
  TURBO_C_WEB_GRID_AXIS_MAX = 4096,
  TURBO_C_WEB_CELL_WORDS = 6,
  TURBO_C_WEB_LINK_WORDS = 5,
  TURBO_C_WEB_ARENA_BYTES = 1024 * 1024
};
#define TURBO_C_WEB_CELL_COUNT_MAX ((size_t)262144u)

typedef struct {
  uint32_t descriptor[16];
  uint32_t *cells;
  uint32_t *links; /* Interior span in the owned cells allocation. */
  char *arena;
  size_t cell_capacity, arena_capacity, arena_used, cell_count, link_count;
} TurboCWebSnapshot;

static const char turbo_c_web_hello_[] = "#include <stdio.h>\n\n"
                                         "int main(void) {\n"
                                         "    puts(\"Hello, world!\");\n"
                                         "    return 0;\n"
                                         "}\n";
static const char turbo_c_web_seed_marker_[] = ".timui-turbo-c-seeded";

/* Per-edition seed marker: a single global marker made every edition
 * after the first open a blank default file. Key by the profile's
 * program name (turbo_cabol, turbo_spada, ...) so each edition seeds
 * its own template exactly once. */
static void turbo_c_web_seed_marker_for_(const SampleWorkbenchProfile *profile,
                                         char *buf, size_t cap) {
  const char *prog = profile && profile->prog_name ? profile->prog_name : "turbo_c";
  size_t n = 0, i;
  if (!buf || !cap)
    return;
  for (i = 0; turbo_c_web_seed_marker_[i] && n + 1u < cap; ++i)
    buf[n++] = turbo_c_web_seed_marker_[i];
  if (n + 1u < cap)
    buf[n++] = '-';
  for (i = 0; prog[i] && n + 1u < cap; ++i) {
    char c = prog[i];
    if ((c >= 'A' && c <= 'Z'))
      c = (char)(c - 'A' + 'a');
    buf[n++] = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'
                   ? c
                   : '_';
  }
  buf[n] = '\0';
}

/* Test/cleanup helper: drop every per-edition seed marker (and the
 * legacy global one) so temp workspaces can be removed. */
static void turbo_c_web_seed_markers_remove_all_(void) {
  size_t i;
  for (i = 0; i < sizeof(sample_tool_profiles_) / sizeof(sample_tool_profiles_[0]); ++i) {
    char marker_name[96];
    turbo_c_web_seed_marker_for_(sample_tool_profiles_[i], marker_name,
                                 sizeof marker_name);
    (void)remove(marker_name);
  }
  (void)remove(turbo_c_web_seed_marker_);
}

/* CABOL-family vesting templates (v3-bench workload, as in the
 * cabol.dev prototype's CABOL_SNIPPETS.vesting). Seeded as the branded
 * profile's default file on a fresh workspace only. */
static const char turbo_c_web_vesting_cabol_[] =
    "       IDENTIFICATION DIVISION.\n       CONTRACT-ID. "
    "V3-BENCH-VESTING.\n       AUTHOR. \"V3-BENCH\".\n       DATE-WRITTEN. "
    "\"2026-12-07\".\n       SCRIPT-PURPOSE. SPENDING.\n      *\n      * "
    "Vesting: datum Constr 0 [beneficiary pkh28, deadline int].\n      * "
    "Accept iff the beneficiary signed and the validity lower\n      * bound "
    "is finite and strictly greater than the deadline.\n      *\n       "
    "ENVIRONMENT DIVISION.\n       CONFIGURATION SECTION.\n       "
    "COMPILER-TARGET. CARDANO-UPLC-V3.\n      *\n       DATA DIVISION.\n       "
    "LINKAGE SECTION.\n       01 SCRIPT-CONTEXT.\n       05 "
    "SCRIPT-TRANSACTION.\n          10 FILLER PIC X(1).\n      *\n       05 "
    "VESTING-REDEEMER.\n          10 FILLER           PIC X(1).\n       05 "
    "SCRIPT-INFO.\n\n       10 VESTING-DATUM.\n          15 BENEFICIARY      "
    "PIC X(28).\n          15 DEADLINE         PIC S9(18) COMP-5.\n      *\n   "
    "    "
    "PROCEDURE DIVISION.\n       VALIDATE-VESTING.\n           VALIDATE "
    "SIGNATURE OF BENEFICIARY.\n           VALIDATE TIME-RANGE IS AFTER "
    "DEADLINE.\n           ACCEPT.\n\n       END CONTRACT "
    "V3-BENCH-VESTING.\n";
static const char turbo_c_web_vesting_pascard_[] =
    "{ Vesting (v3-bench workload).\n  Datum Constr 0 [Beneficiary : "
    "pkh28, Deadline : int]; any redeemer.\n  Accept iff the beneficiary "
    "signed and the validity lower bound is finite\n  and strictly after "
    "the deadline. }\nprogram Vesting;\nuses PlutusV3;\nplutus v3;\n\ntype\n  "
    "TVestingDatum = record [constr 0]\n    Beneficiary : TPubKeyHash;\n    "
    "Deadline    : TPosixTime;\n  end;\n\nparams Ctx: TScriptContext;\n\nvar\n "
    " "
    "Spend : TSpendingScript;\n  Datum : TVestingDatum;\n\nbegin\n  Spend := "
    "Ctx.ScriptInfo as TSpendingScript;\n  Datum := Spend.Datum as "
    "TVestingDatum;\n\n  require(SignedBy(Ctx.TxInfo, Datum.Beneficiary));\n  "
    "require(StartsAfter(Ctx.TxInfo.Validity, Datum.Deadline));\n  "
    "accept\nend.\n";
static const char turbo_c_web_vesting_adabasic_[] =
    "' Vesting (v3-bench workload).\n' Datum Constr 0 [Beneficiary, "
    "Deadline]; any redeemer.\n' Accept iff the beneficiary signed and the "
    "validity lower bound is finite\n' and strictly after the "
    "deadline.\nCONTRACT "
    "Vesting\nTARGET Cardano.PlutusV3\n\nTYPE VestingDatum CONSTR 0\n  "
    "Beneficiary AS PaymentKeyHash\n  Deadline    AS PosixTime\nEND "
    "TYPE\n\nVALIDATOR "
    "SpendVesting SPENDING CONTEXT Ctx\n  DIM Datum AS VestingDatum = "
    "Ctx.Datum\n\n  REQUIRE Datum.Beneficiary IN Ctx.Signers\n  REQUIRE "
    "VALIDITY_STARTS_AFTER(Ctx.Validity, Datum.Deadline)\n  ACCEPT\nEND "
    "VALIDATOR\nEND CONTRACT\n";
static const char turbo_c_web_vesting_cardalog_[] =
    "% Vesting (spending): the beneficiary must have signed and the validity\n"
    "% range must start strictly after the datum's deadline.\n:- "
    "module(vesting, [spend/1]).\n:- use_module(cardano_plutus_v3).\n\n:- data "
    "vesting_datum/2 = [vesting(pkh, posix_time) -> constr(0)].\n\n:- "
    "mode(spend(in), semidet).\nspend(script_context(Tx, _Redeemer, "
    "spending_script(_OwnRef, just(RawDatum)))) :-\n    decode_data(RawDatum, "
    "vesting(Beneficiary, Deadline)),\n    tx_signed_by(Tx, Beneficiary),\n    "
    "validity_starts_after(Tx, Deadline).\n";
static const char turbo_c_web_vesting_karda_[] =
    "/ Vesting (spending): the beneficiary must have signed and the validity\n"
    "/ range must start strictly after the datum's "
    "deadline.\nimports:`PlutusV3;\n\n"
    "Vesting: PlutusV3.constr[0; `beneficiary`deadline ! (`pkh;`int)];\n\n"
    "hasSig: {[tx;who] (tx.sigs ? who) < #tx.sigs};\n\nclaim: {[tx;d;r;own] "
    "hasSig[tx;d.beneficiary] & tx.valid.from > d.deadline};\n\nvalidator: "
    "PlutusV3.spending[Vesting; `data; claim];\nPlutusV3.export[`validator; "
    "validator];\n";

static const char turbo_c_web_vesting_uplc_[] =
    "#pragma target cardano-uplc-v3\n"
    "\n"
    "typedef struct {\n"
    "    pkh_t beneficiary;\n"
    "    plutus_int_t lock_time;\n"
    "} VestingDatum;\n"
    "\n"
    "[[plutus::validator(spending)]]\n"
    "bool vesting(const ScriptContext *ctx, const VestingDatum *d,\n"
    "             data_t redeemer) {\n"
    "    bool signed_by_owner = false;\n"
    "    for (size_t i = 0; i < ctx->tx.signatories.len; i++) {\n"
    "        if (ctx->tx.signatories.items[i] == d->beneficiary) {\n"
    "            signed_by_owner = true;\n"
    "        }\n"
    "    }\n"
    "    return signed_by_owner && plutus_starts_at_or_after(ctx, "
    "d->lock_time);\n"
    "}\n"
    "\n"
    "#pragma blaster invariant \"EarlyUnlockBlocked\": \\\n"
    "    plutus_starts_at_or_after(ctx, d->lock_time)\n";
static const char turbo_c_web_vesting_cardaql_[] =
    "TARGET CARDANO_UPLC_V3;\n"
    "\n"
    "CREATE TYPE VestingDatum AS (\n"
    "    beneficiary BYTES(28),\n"
    "    lock_time INT\n"
    ");\n"
    "\n"
    "CREATE VALIDATOR Vesting (SPENDING)\n"
    "  DATUM d VestingDatum\n"
    "AS\n"
    "  ASSERT beneficiary_signed:\n"
    "    EXISTS (\n"
    "      SELECT 1\n"
    "      FROM tx_signatories s\n"
    "      WHERE s.pkh = d.beneficiary\n"
    "    );\n"
    "\n"
    "  ASSERT after_lock_time:\n"
    "    VALIDITY_STARTS_AT_OR_AFTER(d.lock_time);\n"
    "\n"
    "  BLASTER INVARIANT early_unlock_blocked:\n"
    "    COALESCE((SELECT SUM(o.lovelace)\n"
    "              FROM tx_outputs o\n"
    "              WHERE PAYS_PKH(o, d.beneficiary)), 0) >= 0;\n";

static const char turbo_c_web_vesting_spada_[] =
    "-- Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n"
    "-- any redeemer. Accept iff beneficiary signed and validity starts\n"
    "-- strictly after the deadline.\n"
    "package Vesting is\n"
    "   type Vesting_Datum is record\n"
    "      Beneficiary : Pub_Key_Hash;\n"
    "      Deadline    : Posix_Time;\n"
    "   end record with Plutus_Tag => 0;\n"
    "\n"
    "   function Validate (Datum : in Vesting_Datum; Redeemer : in "
    "Opaque_Data)\n"
    "     return Boolean\n"
    "     with Pre             => (Datum.Deadline > 0),\n"
    "          Post            => (if Validate'Result then Signed_By "
    "(Datum.Beneficiary) and then Starts_After (Datum.Deadline) else True),\n"
    "          Global          => (Input => (Tx_Signatories, "
    "Tx_Validity_Range)),\n"
    "          Depends         => (Validate'Result => (Datum, Tx_Signatories, "
    "Tx_Validity_Range), null => Redeemer),\n"
    "          Validator_Entry => (Purpose => Spending);\n"
    "end Vesting;\n"
    "\n"
    "package body Vesting is\n"
    "   function Validate (Datum : in Vesting_Datum; Redeemer : in "
    "Opaque_Data)\n"
    "     return Boolean is\n"
    "   begin\n"
    "      if not Signed_By (Datum.Beneficiary) then\n"
    "         return False;\n"
    "      end if;\n"
    "      return Starts_After (Datum.Deadline);\n"
    "   end Validate;\n"
    "end Vesting;\n";

static const char turbo_c_web_vesting_forthano_[] =
    "\\ Vesting: shootout ABI exact. Accept iff beneficiary signed AND\n"
    "\\ validity starts strictly after deadline. Redeemer: any (dropped).\n"
    "RECORD VESTING-DATUM 0 BENEFICIARY:PKH DEADLINE:POSIX END\n"
    "\n"
    ": VALIDATE ( vesting-datum data -- bool )\n"
    "  DROP\n"
    "  DUP >BENEFICIARY SIGNED-BY?\n"
    "  SWAP >DEADLINE STARTS-AFTER?\n"
    "  AND ;\n"
    "ENTRY SPENDING VALIDATE\n";

static const char turbo_c_web_vesting_lamada_[] =
    ";; Vesting: beneficiary signed and validity starts strictly after the\n"
    ";; deadline. Datum Constr 0 [Beneficiary, Deadline]; any redeemer.\n"
    "(module vesting\n"
    "  (define-record vesting-datum 0\n"
    "    (beneficiary pkh) (deadline posix-time))\n"
    "\n"
    "  ;; Hygienic helper macro: the template binder can never capture, and\n"
    "  ;; the injected require! cannot be captured by a use-site `require!`.\n"
    "  (define-syntax-rule (require-signed-by who)\n"
    "    (require! (signed-by? who) \"signatory missing\"))\n"
    "\n"
    "  (define-validator vesting spending\n"
    "    ((datum vesting-datum) (redeemer data))\n"
    "    (require-signed-by (vesting-datum-beneficiary datum))\n"
    "    (starts-after? (vesting-datum-deadline datum))))\n";

static const char turbo_c_web_vesting_linada_[] =
    "// Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n"
    "// any redeemer. The OwnInput must be discharged on every path:\n"
    "// strictly after deadline authorizes the spend (authorize_spend\n"
    "// itself scans the signatories, so no duplicate fold here), anything\n"
    "// else explicitly rejects while consuming the handle.\n"
    "// @test vesting\n"
    "validator Vesting {\n"
    "  datum record VestingDatum @0 {\n"
    "    beneficiary: Pkh,\n"
    "    deadline: PosixTime\n"
    "  }\n"
    "  redeemer opaque OpaqueRedeemer;\n"
    "  invariant beneficiary_authorized(beneficiary: Pkh) -> Bool {\n"
    "    return tx.signed_by(beneficiary);\n"
    "  }\n"
    "  spending validate(own: OwnInput, datum: VestingDatum, redeemer: "
    "OpaqueRedeemer) -> Bool {\n"
    "    if tx.starts_strictly_after(datum.deadline) {\n"
    "      authorize_spend(own, datum.beneficiary);\n"
    "      return true;\n"
    "    } else {\n"
    "      reject(own, \"vesting conditions not met\");\n"
    "    }\n"
    "  }\n"
    "}\n";

static const char turbo_c_web_vesting_adatalk_[] =
    "\"Vesting: beneficiary signed and validity starts strictly after deadline.\n"
    "Datum ABI (SPADA shootout parity): Constr 0 [Beneficiary Pkh, Deadline PosixTime].\n"
    "Any redeemer (opaque). @test vesting accept/reject vectors in test/adatalk.\"\n"
    "Validator subclass: Vesting [\n"
    "    datum VestingDatum tag: 0 [\n"
    "        beneficiary : Pkh.\n"
    "        deadline : PosixTime.\n"
    "    ]\n"
    "\n"
    "    redeemer VestingRedeemer opaque.\n"
    "\n"
    "    validate: datum redeeming: redeemer [\n"
    "        \"Answer true iff signed by beneficiary and range starts strictly after deadline.\"\n"
    "        | tx |\n"
    "        tx := self txInfo.\n"
    "        ^ (tx signatories includes: datum beneficiary)\n"
    "            and: [ tx validityRange startsStrictlyAfter: datum deadline ]\n"
    "    ]\n"
    "]\n"
;

static const char turbo_c_web_vesting_objuplc_[] =
    "// Vesting: shootout ABI exact. Datum Constr 0 [beneficiary, deadline];\n"
    "// any redeemer. Strictly after deadline, the beneficiary must sign.\n"
    "@record VestingDatum { Pkh beneficiary; PosixTime deadline; }\n"
    "@opaque OpaqueRedeemer;\n"
    "@validator(spending) Vesting\n"
    "@implementation Vesting\n"
    "- (Bool)validate:(VestingDatum)datum redeeming:(OpaqueRedeemer)redeemer {\n"
    "  TxInfo tx = [self txInfo];\n"
    "  if ([tx validityStartsAfter:datum.deadline]) {\n"
    "    require([tx isSignedBy:datum.beneficiary]);\n"
    "    return true;\n"
    "  }\n"
    "  return false;\n"
    "}\n"
    "@end\n"
;

static const char *turbo_c_web_template_for_(const SampleLanguageProfile *lang,
                                             size_t *len) {
  const char *text = turbo_c_web_hello_;
  if (lang == &sample_language_cabol_)
    text = turbo_c_web_vesting_cabol_;
  else if (lang == &sample_language_pascard_)
    text = turbo_c_web_vesting_pascard_;
  else if (lang == &sample_language_adabasic_)
    text = turbo_c_web_vesting_adabasic_;
  else if (lang == &sample_language_cardalog_)
    text = turbo_c_web_vesting_cardalog_;
  else if (lang == &sample_language_karda_)
    text = turbo_c_web_vesting_karda_;
  else if (lang == &sample_language_uplcc_)
    text = turbo_c_web_vesting_uplc_;
  else if (lang == &sample_language_cardaql_)
    text = turbo_c_web_vesting_cardaql_;
  else if (lang == &sample_language_spada_)
    text = turbo_c_web_vesting_spada_;
  else if (lang == &sample_language_forthano_)
    text = turbo_c_web_vesting_forthano_;
  else if (lang == &sample_language_lamada_)
    text = turbo_c_web_vesting_lamada_;
  else if (lang == &sample_language_linada_)
    text = turbo_c_web_vesting_linada_;
  else if (lang == &sample_language_adatalk_)
    text = turbo_c_web_vesting_adatalk_;
  else if (lang == &sample_language_objuplc_)
    text = turbo_c_web_vesting_objuplc_;
  if (len)
    *len = strlen(text);
  return text;
}

/* One acknowledged native editing run against an app-owned raw buffer
 * (console, Ed input or Ed config field). Fixed storage avoids allocation
 * after a semantic commit, so acceptance always has an owned postimage.
 * Document runs keep their identity in the supported edit seam's
 * TimuiBorlandEditRun instead (TurboCWebSession.doc_edit). */
typedef struct {
  bool active;
  uint32_t id, sequence;
  int kind;
  size_t start, length, buffer_length, buffer_cursor;
  char value[65536];
  char buffer[1024];
} TurboCWebEditRun;

typedef struct {
  SampleApp *app;
  unsigned char *ring;
  size_t ring_head, ring_used;
  int cols, rows;
  bool stopped;
  bool snapshot_ready;
  TurboCWebEditRun edit;
  TimuiBorlandEditRun doc_edit;
  uint32_t generation;
  /* Library generation last published to JS. A frame publishes only when
   * timui_frame_snapshot reports an end that advanced it, so an edit-frame
   * end or a retried same frame cannot double-publish or skip. */
  uint64_t published_generation;
  TurboCWebSnapshot staging, published;
  char initial_path[512];
#ifdef TURBO_C_WEB_TESTING
  char *probe_text;
  size_t probe_capacity;
#endif
} TurboCWebSession;

static TurboCWebSession *turbo_c_web_session_(uintptr_t handle) {
  return (TurboCWebSession *)handle;
}

static int turbo_c_web_read_(TimuiTransport *transport, void *dst, size_t cap) {
  TurboCWebSession *session = (TurboCWebSession *)transport->ctx;
  size_t count, first;
  if (!session || !dst || !cap || !session->ring_used)
    return 0;
  count = session->ring_used < cap ? session->ring_used : cap;
  first = TURBO_C_WEB_RING_BYTES - session->ring_head;
  if (first > count)
    first = count;
  memcpy(dst, session->ring + session->ring_head, first);
  if (count > first)
    memcpy((unsigned char *)dst + first, session->ring, count - first);
  session->ring_head = (session->ring_head + count) % TURBO_C_WEB_RING_BYTES;
  session->ring_used -= count;
  return count <= (size_t)INT_MAX ? (int)count : -1;
}

static int turbo_c_web_write_(TimuiTransport *transport, const void *src,
                              size_t len) {
  (void)transport;
  (void)src;
  return len <= (size_t)INT_MAX ? (int)len : -1;
}

static int turbo_c_web_flush_(TimuiTransport *transport) {
  (void)transport;
  return 0;
}

static void turbo_c_web_close_(TimuiTransport *transport) { (void)transport; }

static int turbo_c_web_seed_fs_(const SampleWorkbenchProfile *profile) {
  FILE *marker, *file;
  int saved_errno;
  const char *target = profile && profile->default_filename
                           ? profile->default_filename
                           : "new.c";
  const SampleLanguageProfile *lang =
      profile ? profile->default_language : NULL;
  const char *text = turbo_c_web_template_for_(lang, NULL);
  char marker_name[96];
  size_t text_len = strlen(text);
  turbo_c_web_seed_marker_for_(profile, marker_name, sizeof marker_name);
  marker = fopen(marker_name, "rb");
  if (marker) {
    if (fclose(marker) != 0)
      return 0;
    return 1;
  }
  if (errno != ENOENT)
    return 0;

  file = fopen(target, "rb");
  if (file) {
    if (fclose(file) != 0)
      return 0;
  } else {
    if (errno != ENOENT)
      return 0;
    file = fopen(target, "wb");
    if (!file)
      return 0;
    {
      int ok = fwrite(text, 1u, text_len, file) == text_len;
      if (fflush(file) != 0)
        ok = 0;
      if (fclose(file) != 0)
        ok = 0;
      if (!ok) {
        saved_errno = errno;
        (void)remove(target);
        errno = saved_errno;
        return 0;
      }
    }
  }
  marker = fopen(marker_name, "wb");
  if (!marker)
    return 0;
  {
    int ok = fwrite("1\n", 1u, 2u, marker) == 2u;
    if (fflush(marker) != 0)
      ok = 0;
    if (fclose(marker) != 0)
      ok = 0;
    if (!ok) {
      saved_errno = errno;
      (void)remove(marker_name);
      errno = saved_errno;
      return 0;
    }
  }
  return 1;
}

static void turbo_c_web_snapshot_free_(TurboCWebSnapshot *snapshot) {
  if (!snapshot)
    return;
  TURBO_C_WEB_FREE(snapshot->cells);
  TURBO_C_WEB_FREE(snapshot->arena);
  memset(snapshot, 0, sizeof *snapshot);
}

static int turbo_c_web_geometry_(int cols, int rows) {
  return cols >= 80 && rows >= 22 && cols <= TURBO_C_WEB_GRID_AXIS_MAX &&
         rows <= TURBO_C_WEB_GRID_AXIS_MAX &&
         (size_t)cols <= TURBO_C_WEB_CELL_COUNT_MAX / (size_t)rows;
}

static uint32_t *turbo_c_web_snapshot_block_(size_t capacity) {
  size_t stride =
      (TURBO_C_WEB_CELL_WORDS + TURBO_C_WEB_LINK_WORDS) * sizeof(uint32_t);
  if (!capacity || capacity > TURBO_C_WEB_CELL_COUNT_MAX ||
      capacity > SIZE_MAX / stride)
    return NULL;
  return (uint32_t *)TURBO_C_WEB_MALLOC(capacity * stride);
}

static void turbo_c_web_snapshot_install_(TurboCWebSnapshot *snapshot,
                                          uint32_t *block, size_t capacity) {
  TURBO_C_WEB_FREE(snapshot->cells);
  snapshot->cells = block;
  snapshot->cell_capacity = capacity;
  snapshot->links = block + capacity * TURBO_C_WEB_CELL_WORDS;
}

static int turbo_c_web_snapshot_init_(TurboCWebSnapshot *snapshot,
                                      size_t capacity) {
  if (!snapshot)
    return 0;
  memset(snapshot, 0, sizeof *snapshot);
  snapshot->arena_capacity = TURBO_C_WEB_ARENA_BYTES;
  snapshot->cells = turbo_c_web_snapshot_block_(capacity);
  if (!snapshot->cells)
    goto failed;
  snapshot->cell_capacity = capacity;
  snapshot->links = snapshot->cells + capacity * TURBO_C_WEB_CELL_WORDS;
  snapshot->arena = (char *)TURBO_C_WEB_MALLOC(snapshot->arena_capacity);
  if (!snapshot->arena)
    goto failed;
  return 1;
failed:
  turbo_c_web_snapshot_free_(snapshot);
  return 0;
}

static int turbo_c_web_pack_(TurboCWebSession *session, TimuiCellBuffer *buffer,
                             int cursor_x, int cursor_y, int cursor_visible) {
  TurboCWebSnapshot *snapshot;
  size_t count, i;
  TimuiTheme theme;
  if (!session || !buffer || !buffer->cells || buffer->w < 1 || buffer->h < 1 ||
      (size_t)buffer->w > SIZE_MAX / (size_t)buffer->h)
    return 0;
  count = (size_t)buffer->w * (size_t)buffer->h;
  snapshot = &session->staging;
  if (count > snapshot->cell_capacity)
    return 0;
  snapshot->arena_used = 0;
  snapshot->cell_count = count;
  snapshot->link_count = 0;
  for (i = 0; i < count; ++i) {
    const TimuiCell *cell = &buffer->cells[i];
    TimuiStr grapheme = timui_cell_grapheme(buffer, cell);
    uint32_t *packed = snapshot->cells + i * TURBO_C_WEB_CELL_WORDS;
    uint32_t metadata;
    uint32_t offset = 0, length = 0;
    if (cell->width > 255u)
      return 0;
    if (grapheme.len) {
      if (!grapheme.ptr || grapheme.len > UINT32_MAX ||
          snapshot->arena_used > snapshot->arena_capacity ||
          grapheme.len > snapshot->arena_capacity - snapshot->arena_used ||
          snapshot->arena_used > UINT32_MAX)
        return 0;
      offset = (uint32_t)snapshot->arena_used;
      length = (uint32_t)grapheme.len;
      memcpy(snapshot->arena + snapshot->arena_used, grapheme.ptr,
             grapheme.len);
      snapshot->arena_used += grapheme.len;
    }
    metadata = (cell->attrs & 0xffffu) | ((uint32_t)cell->width << 16);
    if (cell->flags & TIMUI_CELL_CONTINUATION)
      metadata |= 1u << 24;
    packed[0] = cell->codepoint;
    packed[1] = cell->fg;
    packed[2] = cell->bg;
    packed[3] = metadata;
    packed[4] = offset;
    packed[5] = length;
  }
  /* Copy actual per-frame hyperlink targets and their visible cell runs.
   * Neither the cell buffer nor its URI table survives frame completion. */
  for (i = 0; i < count;) {
    uint32_t id = buffer->cells[i].hyperlink_id;
    size_t run, length = 0;
    const char *uri;
    uint32_t *packed;
    if (!id) {
      ++i;
      continue;
    }
    if (!buffer->links || buffer->link_count < 0 ||
        id > (uint32_t)buffer->link_count)
      return 0;
    uri = buffer->links[id - 1u].uri;
    while (length <= TIMUI_HYPERLINK_MAX_BYTES && uri[length])
      ++length;
    if (!length || length > TIMUI_HYPERLINK_MAX_BYTES ||
        snapshot->arena_used > snapshot->arena_capacity ||
        length > snapshot->arena_capacity - snapshot->arena_used)
      return 0;
    run = 1;
    while (i + run < count && (i + run) % (size_t)buffer->w != 0u &&
           buffer->cells[i + run].hyperlink_id == id)
      ++run;
    packed = snapshot->links + snapshot->link_count * TURBO_C_WEB_LINK_WORDS;
    packed[0] = (uint32_t)(i / (size_t)buffer->w);
    packed[1] = (uint32_t)(i % (size_t)buffer->w);
    packed[2] = (uint32_t)run;
    packed[3] = (uint32_t)snapshot->arena_used;
    packed[4] = (uint32_t)length;
    memcpy(snapshot->arena + snapshot->arena_used, uri, length);
    snapshot->arena_used += length;
    ++snapshot->link_count;
    i += run;
  }
  memset(snapshot->descriptor, 0, sizeof snapshot->descriptor);
  snapshot->descriptor[0] = 1u;
  snapshot->descriptor[1] = session->generation + 1u;
  snapshot->descriptor[2] = (uint32_t)buffer->w;
  snapshot->descriptor[3] = (uint32_t)buffer->h;
  snapshot->descriptor[5] = TURBO_C_WEB_CELL_WORDS * sizeof(uint32_t);
  snapshot->descriptor[6] = (uint32_t)count;
  snapshot->descriptor[8] = (uint32_t)snapshot->arena_used;
  snapshot->descriptor[9] = (uint32_t)(int32_t)cursor_x;
  snapshot->descriptor[10] = (uint32_t)(int32_t)cursor_y;
  snapshot->descriptor[11] = cursor_visible ? 1u : 0u;
  theme = session->app ? session->app->theme : timui_borland_theme();
  snapshot->descriptor[12] = theme.slots[TIMUI_SLOT_TEXT].fg;
  snapshot->descriptor[13] = theme.slots[TIMUI_SLOT_TEXT].bg;
  snapshot->descriptor[15] = (uint32_t)snapshot->link_count;
#if defined(__wasm32__)
  snapshot->descriptor[4] = (uint32_t)(uintptr_t)(void *)snapshot->cells;
  snapshot->descriptor[7] = (uint32_t)(uintptr_t)(void *)snapshot->arena;
  if (snapshot->link_count)
    snapshot->descriptor[14] = (uint32_t)(uintptr_t)(void *)snapshot->links;
#endif
  return 1;
}

static int turbo_c_web_capture_(SampleApp *app, TimuiFrame *frame,
                                void *userdata) {
  TurboCWebSession *session = (TurboCWebSession *)userdata;
  int cursor_x, cursor_y;
  bool cursor_visible;
  if (!session || !app || !frame ||
      timui_frame_cursor_get(frame, &cursor_x, &cursor_y, &cursor_visible) !=
          TIMUI_OK)
    return 0;
  return turbo_c_web_pack_(session, timui_frame_buffer(frame), cursor_x,
                           cursor_y, cursor_visible ? 1 : 0);
}

static void turbo_c_web_publish_(TurboCWebSession *session) {
  TurboCWebSnapshot previous;
  if (!session)
    return;
  previous = session->published;
  session->published = session->staging;
  session->staging = previous;
  session->generation = session->published.descriptor[1];
  session->snapshot_ready = true;
}

#ifdef TURBO_C_WEB_TESTING
static const char *turbo_c_web_job_state_(const TurboCJob *job) {
  if (!job)
    return "none";
  switch (job->state) {
  case TURBO_C_JOB_IDLE:
    return "idle";
  case TURBO_C_JOB_RUNNING:
    return "running";
  case TURBO_C_JOB_STOPPING:
    return "stopping";
  case TURBO_C_JOB_DONE:
    return "done";
  case TURBO_C_JOB_PENDING_HOST:
    return "pending_host";
  }
  return "unknown";
}

static int turbo_c_web_probe_append_(char *dst, size_t cap, size_t *used,
                                     const char *format, ...) {
  va_list args;
  int n;
  if (!dst || !used || *used >= cap)
    return 0;
  va_start(args, format);
  n = vsnprintf(dst + *used, cap - *used, format, args);
  va_end(args);
  if (n < 0 || (size_t)n >= cap - *used)
    return 0;
  *used += (size_t)n;
  return 1;
}

static int turbo_c_web_probe_string_(char *dst, size_t cap, size_t *used,
                                     const char *bytes, size_t length) {
  size_t i;
  if (!turbo_c_web_probe_append_(dst, cap, used, "\""))
    return 0;
  for (i = 0; i < length; ++i) {
    unsigned char c = (unsigned char)bytes[i];
    if (c == '"' || c == '\\') {
      if (!turbo_c_web_probe_append_(dst, cap, used, "\\%c", (int)c))
        return 0;
    } else if (c < 0x20u) {
      if (!turbo_c_web_probe_append_(dst, cap, used, "\\u%04x", c))
        return 0;
    } else if (!turbo_c_web_probe_append_(dst, cap, used, "%c", (int)c))
      return 0;
  }
  return turbo_c_web_probe_append_(dst, cap, used, "\"");
}

const char *turbo_c_probe(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  SampleApp *app;
  TimuiBorlandTextSnapshot document;
  TimuiBorlandWorkbenchModel pending = {0};
  SampleModel typed;
  TimuiInputStatus input = {0};
  const char *doc_bytes = "";
  size_t doc_len = 0, used = 0;
  int capture_active, capture_kind, workbench_ok, input_debt, search_pending;
  if (!session || session->stopped || !session->probe_text || !session->app)
    return NULL;
  app = session->app;
  if (app->file_count && app->files[0].text &&
      timui_borland_text_snapshot(app->files[0].text, &document) ==
          TIMUI_BORLAND_OK) {
    doc_bytes = document.bytes.ptr;
    doc_len = document.bytes.len;
  }
  if (app->ui)
    (void)timui_input_status(app->ui, &input);
  workbench_ok = app->workbench &&
                 timui_borland_workbench_snapshot(app->workbench, &pending) ==
                     TIMUI_BORLAND_OK;
  memset(&typed, 0, sizeof typed);
  if (workbench_ok && !sample_model_(app, &typed))
    workbench_ok = 0;
  capture_kind = workbench_ok ? (int)pending.workspace.capture.kind : -1;
  capture_active =
      !workbench_ok || capture_kind != (int)TIMUI_BORLAND_GESTURE_NONE;
  search_pending = app->search.request != NULL || app->search.ack_pending;
  input_debt = session->ring_used != 0u || input.queued ||
               input.maintenance_pending || app->retry || app->proposal ||
               app->paste_receipt.paste_id != 0u || !workbench_ok ||
               pending.paste.active || pending.paste.draining || search_pending;
  input_debt = input_debt || capture_active;
  session->probe_text[0] = '\0';
  if (!turbo_c_web_probe_append_(session->probe_text, session->probe_capacity,
                                 &used, "{\"document\":") ||
      !turbo_c_web_probe_string_(session->probe_text, session->probe_capacity,
                                 &used, doc_bytes, doc_len) ||
      !turbo_c_web_probe_append_(
          session->probe_text, session->probe_capacity, &used,
          ",\"jobs\":{\"compile\":\"%s\",\"ed\":\"%s\","
          "\"lsp\":\"%s\",\"debugger\":\"%s\",\"run\":\"%s\"},"
          "\"run_phase\":%d,\"cols\":%d,\"rows\":%d,"
          "\"input\":{\"queued\":%s,\"maintenance\":%s,"
          "\"ring\":%zu,\"retry\":%s,\"proposal\":%s,"
          "\"paste_receipt\":%s,\"paste_active\":%s,"
          "\"paste_draining\":%s,\"search_pending\":%s,"
          "\"capture_kind\":%d,\"capture_active\":%s,"
          "\"workbench_ok\":%s,\"debt\":%s},\"status\":",
          turbo_c_web_job_state_(&app->job),
          turbo_c_web_job_state_(&app->ed.job),
          turbo_c_web_job_state_(&app->lsp_job),
          turbo_c_web_job_state_(&app->dbg.job),
          turbo_c_web_job_state_(&app->run.job), (int)app->run_phase,
          session->cols, session->rows, input.queued ? "true" : "false",
          input.maintenance_pending ? "true" : "false", session->ring_used,
          app->retry ? "true" : "false", app->proposal ? "true" : "false",
          app->paste_receipt.paste_id ? "true" : "false",
          pending.paste.active ? "true" : "false",
          pending.paste.draining ? "true" : "false",
          search_pending ? "true" : "false", capture_kind,
          capture_active ? "true" : "false", workbench_ok ? "true" : "false",
          input_debt ? "true" : "false") ||
      !turbo_c_web_probe_string_(session->probe_text, session->probe_capacity,
                                 &used, app->status, strlen(app->status)) ||
      !turbo_c_web_probe_append_(session->probe_text, session->probe_capacity,
                                 &used, ",\"error\":") ||
      !turbo_c_web_probe_string_(session->probe_text, session->probe_capacity,
                                 &used, app->error, strlen(app->error)) ||
      !turbo_c_web_probe_append_(session->probe_text, session->probe_capacity,
                                 &used, ",\"ed_text\":") ||
      !turbo_c_web_probe_string_(session->probe_text, session->probe_capacity,
                                 &used, app->ed.text, app->ed.len) ||
      !turbo_c_web_probe_append_(session->probe_text, session->probe_capacity,
                                 &used, ",\"windows\":[")) {
    goto failed;
  }
  for (size_t i = 0; workbench_ok && i < pending.workspace.window_count; ++i) {
    const TimuiBorlandWindowState *w = &pending.workspace.windows[i];
    size_t scroll_x = 0, scroll_y = 0;
    for (size_t v = 0; v < typed.value.view_count; ++v)
      if (typed.views[v].state.view_id == w->view_id) {
        scroll_x = typed.views[v].state.scroll_x;
        scroll_y = typed.views[v].state.scroll_y;
        break;
      }
    if (!turbo_c_web_probe_append_(
            session->probe_text, session->probe_capacity, &used,
            "%s{\"scope\":%llu,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,"
            "\"maximized\":%s,\"view_id\":%llu,\"scroll_x\":%zu,\"scroll_y\":%"
            "zu}",
            i ? "," : "", (unsigned long long)w->scope_id, w->rect.x, w->rect.y,
            w->rect.w, w->rect.h, w->maximized ? "true" : "false",
            (unsigned long long)w->view_id, scroll_x, scroll_y))
      goto failed;
  }
  if (!turbo_c_web_probe_append_(session->probe_text, session->probe_capacity,
                                 &used, "]}"))
    goto failed;
  return session->probe_text;
failed:
  session->probe_text[0] = '{';
  session->probe_text[1] = '}';
  session->probe_text[2] = '\0';
  return session->probe_text;
}
#endif

static void turbo_c_web_release_(TurboCWebSession *session) {
  if (!session || session->stopped)
    return;
  session->stopped = true;
  if (session->app) {
    sample_cleanup_(session->app);
    TURBO_C_WEB_FREE(session->app);
    session->app = NULL;
  }
  turbo_c_web_snapshot_free_(&session->staging);
  turbo_c_web_snapshot_free_(&session->published);
#ifdef TURBO_C_WEB_TESTING
  TURBO_C_WEB_FREE(session->probe_text);
  session->probe_text = NULL;
#endif
  TURBO_C_WEB_FREE(session->ring);
  session->ring = NULL;
  TURBO_C_WEB_FREE(session);
}

uintptr_t turbo_c_start(int cols, int rows) {
  return turbo_c_start_ex(cols, rows, NULL, 0u);
}

uintptr_t turbo_c_start_ex(int cols, int rows, const char *lang,
                           unsigned flags) {
  return turbo_c_start_ex2(cols, rows, lang, flags, NULL);
}

uintptr_t turbo_c_start_ex2(int cols, int rows, const char *lang,
                            unsigned flags, const char *initial_file) {
  static const char *const argv[] = {"turbo_c_web"};
  const SampleLanguageProfile *lang_override = NULL;
  const SampleWorkbenchProfile *profile = &sample_profile_turbo_c_;
  TurboCWebSession *session = NULL;
  SampleApp *app = NULL;
  TimuiTransport transport;
  TimuiAllocator allocator;
  TimuiBorlandResult br;
  if (!turbo_c_web_geometry_(cols, rows))
    return (uintptr_t)0;
  if (lang && lang[0]) {
    lang_override = sample_language_by_name_(lang);
    if (!lang_override)
      return (uintptr_t)0; /* Unknown alias: refuse, as --lang does. */
    profile = sample_workbench_profile_for_lang_(profile, lang_override);
  }
#if defined(__wasm32__)
  _Static_assert(sizeof(void *) == 4u, "Turbo C web ABI requires wasm32");
#endif
  session = (TurboCWebSession *)TURBO_C_WEB_CALLOC(1u, sizeof *session);
  if (!session)
    return (uintptr_t)0;
  app = (SampleApp *)TURBO_C_WEB_CALLOC(1u, sizeof *app);
  if (!app) {
    TURBO_C_WEB_FREE(session);
    return (uintptr_t)0;
  }
  session->app = app;
  /* Cleanup sentinels must be established before the next allocation can
   * fail, even though this build's cleanup never closes native descriptors. */
  app->job = TURBO_C_JOB_INIT;
  app->ed.job = TURBO_C_JOB_INIT;
  app->lsp_job = TURBO_C_JOB_INIT;
  app->dbg.job = TURBO_C_JOB_INIT;
  app->run = TURBO_C_RUN_INIT;
  app->input_pipe[0] = -1;
  app->input_pipe[1] = -1;
  session->ring = (unsigned char *)TURBO_C_WEB_MALLOC(TURBO_C_WEB_RING_BYTES);
  if (!session->ring)
    goto failed;
  if (!turbo_c_web_snapshot_init_(&session->staging,
                                  (size_t)cols * (size_t)rows) ||
      !turbo_c_web_snapshot_init_(&session->published,
                                  (size_t)cols * (size_t)rows))
    goto failed;
#ifdef TURBO_C_WEB_TESTING
  session->probe_capacity = BORLAND_SAMPLE_FILE_BYTES * 6u + 256u * 1024u;
  session->probe_text = (char *)TURBO_C_WEB_MALLOC(session->probe_capacity);
  if (!session->probe_text)
    goto failed;
#endif
  session->cols = cols;
  session->rows = rows;
  app->profile = profile;
  {
    const char *open_path = profile->default_filename;
    if (initial_file && initial_file[0] &&
        turbo_c_path_valid_(initial_file) &&
        strlen(initial_file) < sizeof session->initial_path &&
        !strncmp(initial_file, "/workspace/", 11u) &&
        !strchr(initial_file + 11, '/') && !strstr(initial_file, "..")) {
      FILE *probe = fopen(initial_file, "rb");
      if (probe) {
        if (fclose(probe) == 0) {
          memcpy(session->initial_path, initial_file,
                 strlen(initial_file) + 1u);
          open_path = session->initial_path;
        }
      }
    }
    if (borland_sample_parse_args(1, argv, open_path, &app->args) !=
        TURBO_C_OK)
      goto failed;
  }
  app->lang_override = lang_override;
  app->check_mode =
      (flags & 1u) ? SAMPLE_CHECK_UNCHECKED : SAMPLE_CHECK_CHECKED;
  app->turbo = profile->has_toolchain;
  app->tty_session = true;
  app->run_supported = true;
  if (!turbo_c_web_seed_fs_(profile))
    goto failed;
  br = timui_borland_context_init(&app->context, NULL);
  if (br != TIMUI_BORLAND_OK)
    goto failed;
  app->context_initialized = true;
  br = timui_borland_scratch_init(&app->scratch, &app->context, 128u * 1024u);
  if (br != TIMUI_BORLAND_OK)
    goto failed;
  app->scratch_initialized = true;
  transport = (TimuiTransport){turbo_c_web_write_, turbo_c_web_read_,
                               turbo_c_web_flush_, turbo_c_web_close_, session};
  allocator = timui_default_allocator();
  if (timui_open_for_test(&app->ui, transport, cols, rows, &allocator) !=
      TIMUI_OK)
    goto failed;
  if (!sample_ui_attach_(app))
    goto failed;
  /* A browser preview starts with its source filling the available canvas.
   * Use the workbench's existing maximized policy so viewport and dock changes
   * refit it, while an explicit user restore retains normal window behavior. */
  app->desktop = (TimuiRect){0, 1, cols, rows - 2};
  if (!sample_create_in_(app, app->desktop, true))
    goto failed;
  {
    SampleModel model;
    if (!sample_model_(app, &model) || model.value.workspace.window_count != 1u)
      goto failed;
    model.windows[0].maximized = true;
    ++model.value.workspace.epoch;
    if (timui_borland_workbench_editor_replace(app->workbench, &model.value) !=
        TIMUI_BORLAND_OK)
      goto failed;
  }
  /* ed.conf only loads inside sample_create_in_ (after the first attach),
   * so re-apply the persisted scheme + CRT preference now. */
  sample_theme_apply_(app, app->theme_id);
  timui_full_redraw(app->ui);
  app->pre_end_capture = turbo_c_web_capture_;
  app->pre_end_capture_userdata = session;
  return (uintptr_t)session;

failed:
  if (session) {
    if (app && session->app != app)
      session->app = app;
    turbo_c_web_release_(session);
  } else {
    TURBO_C_WEB_FREE(app);
  }
  return (uintptr_t)0;
}

int turbo_c_frame(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  TimuiFrame *frame = NULL;
  TimuiResult begin;
  if (!session || session->stopped || !session->app || !session->app->ui)
    return -1;
  if (session->app->done || timui_should_quit(session->app->ui))
    return 2;
  /* Consume finished tool jobs (native loop polls before begin): without
   * this a completed compile never clears the in-flight lock, never
   * reports results/diagnostics, and blocks every later Make. Poll even
   * when the frame would block so background jobs still drain. */
  if (!sample_job_poll_(session->app)) {
    (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                           "Preview compiler ownership failed");
    session->app->failed = true;
    return -1;
  }
  begin = timui_begin_nonblocking_result(session->app->ui, &frame);
  if (begin == TIMUI_ERR_WOULD_BLOCK)
    return 1;
  if (begin == TIMUI_ERR_EOF) {
    session->app->done = true;
    return 2;
  }
  if (begin != TIMUI_OK || !frame) {
    (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                           "Preview input or frame start failed");
    session->app->failed = true;
    return -1;
  }
  if (!sample_frame_at_(session->app, frame, timui_now_ms())) {
    (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                           "Preview frame transaction failed");
    session->app->failed = true;
    return -1;
  }
  /* Publication follows the supported frame snapshot, not sample-carried
   * outcome fields: WOULD_BLOCK retries the owed frame, any other refused
   * end fails, and only an end that advanced the library generation publishes
   * the staged capture. A same-frame end retry that finally succeeds does
   * publish — its completion advances the generation exactly once. */
  {
    TimuiFrameSnapshot snapshot = TIMUI_FRAME_SNAPSHOT_INIT;
    if (timui_frame_snapshot(session->app->ui, &snapshot) != TIMUI_OK) {
      (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                             "Preview frame transaction failed");
      session->app->failed = true;
      return -1;
    }
    if (snapshot.end_result == TIMUI_ERR_WOULD_BLOCK)
      return 1;
    if (!snapshot.end_seen || snapshot.end_result != TIMUI_OK) {
      (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                             "Preview frame transaction failed");
      session->app->failed = true;
      return -1;
    }
    if (snapshot.generation != session->published_generation) {
      session->published_generation = snapshot.generation;
      if (session->app->frame_paint_ok && session->app->frame_snapshot_ok)
        turbo_c_web_publish_(session);
      else {
        (void)sample_copy_str_(session->app->error, sizeof session->app->error,
                               "Preview frame transaction failed");
        session->app->failed = true;
        return -1;
      }
    }
  }
  if (session->app->done || timui_should_quit(session->app->ui))
    return 2;
  return session->app->retry ? 1 : 0;
}

#include "turbo_c_web_edit.h"

int turbo_c_input(uintptr_t handle, const unsigned char *bytes, size_t len) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  size_t tail, first;
  if (!session || session->stopped || (!bytes && len) ||
      len > TURBO_C_WEB_RING_BYTES || len > (size_t)INT_MAX)
    return -1;
  if (!len)
    return 0;
  if (bytes[0] == 0 && len >= 2u && bytes[1] == 0x54u)
    return turbo_c_web_edit_(session, bytes, len);
  if (len > TURBO_C_WEB_RING_BYTES - session->ring_used)
    return 0;
  tail = (session->ring_head + session->ring_used) % TURBO_C_WEB_RING_BYTES;
  first = TURBO_C_WEB_RING_BYTES - tail;
  if (first > len)
    first = len;
  memcpy(session->ring + tail, bytes, first);
  if (len > first)
    memcpy(session->ring, bytes + first, len - first);
  session->ring_used += len;
  session->edit.active = false;
  session->doc_edit.active = false;
  return (int)len;
}

int turbo_c_resize(uintptr_t handle, int cols, int rows) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  uint32_t *staging = NULL, *published = NULL;
  size_t capacity;
  if (!session || session->stopped || !session->app || !session->app->ui ||
      !turbo_c_web_geometry_(cols, rows))
    return -1;
  if (cols == session->cols && rows == session->rows)
    return 0;
  capacity = (size_t)cols * (size_t)rows;
  /* Reserve both alternating snapshots before accepting new UI geometry.
   * Any refusal leaves the published frame, its pointers and dimensions live.
   */
  if (capacity > session->staging.cell_capacity) {
    staging = turbo_c_web_snapshot_block_(capacity);
    if (!staging)
      goto failed;
  }
  if (capacity > session->published.cell_capacity) {
    published = turbo_c_web_snapshot_block_(capacity);
    if (!published)
      goto failed;
  }
  if (timui_ui_resize(session->app->ui, cols, rows) != TIMUI_OK)
    goto failed;
  if (staging)
    turbo_c_web_snapshot_install_(&session->staging, staging, capacity);
  if (published)
    turbo_c_web_snapshot_install_(&session->published, published, capacity);
  session->cols = cols;
  session->rows = rows;
  session->snapshot_ready = false;
  timui_full_redraw(session->app->ui);
  return 0;
failed:
  TURBO_C_WEB_FREE(staging);
  TURBO_C_WEB_FREE(published);
  return -1;
}

const uint32_t *turbo_c_snapshot(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  return session && !session->stopped && session->snapshot_ready
             ? session->published.descriptor
             : NULL;
}

#ifdef TURBO_C_WEB_TESTING
const uint32_t *turbo_c_web_snapshot_cells(uintptr_t handle,
                                           size_t *cell_count) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->snapshot_ready || !cell_count)
    return NULL;
  *cell_count = session->published.cell_count;
  return session->published.cells;
}

const char *turbo_c_web_snapshot_arena(uintptr_t handle, size_t *byte_count) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->snapshot_ready || !byte_count)
    return NULL;
  *byte_count = session->published.arena_used;
  return session->published.arena;
}

int turbo_c_web_snapshot_test_pack(uintptr_t handle, TimuiCellBuffer *buffer,
                                   int cursor_x, int cursor_y,
                                   int cursor_visible) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped ||
      !turbo_c_web_pack_(session, buffer, cursor_x, cursor_y, cursor_visible))
    return 0;
  turbo_c_web_publish_(session);
  return 1;
}
#endif

void turbo_c_stop(uintptr_t handle) {
  turbo_c_web_release_(turbo_c_web_session_(handle));
}

int turbo_c_get_check_mode(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->app)
    return -1;
  return session->app->check_mode == SAMPLE_CHECK_UNCHECKED ? 1 : 0;
}

int turbo_c_get_theme_state(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->app)
    return -1;
  return (session->app->theme_id & 3) | (session->app->crt ? 4 : 0);
}

const char *turbo_c_tool_request(uintptr_t handle) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->app)
    return NULL;
  if (session->app->job.state != TURBO_C_JOB_PENDING_HOST)
    return NULL;
  return session->app->job.host_request_len ? session->app->job.host_request
                                            : NULL;
}

int turbo_c_tool_result(uintptr_t handle, uint32_t id, int exit_code,
                        const char *stdout_text) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
#ifdef TURBO_C_WEB_TOOL_HOST
  if (!session || session->stopped || !session->app)
    return -1;
  return turbo_c_job_host_result_(&session->app->job, id, exit_code,
                                  stdout_text) == TURBO_C_OK
             ? 0
             : -1;
#else
  (void)session;
  (void)id;
  (void)exit_code;
  (void)stdout_text;
  return -1;
#endif
}

void turbo_c_set_breakpoints(uintptr_t handle, const uint32_t *lines,
                             size_t n) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  size_t i, count = 0;
  if (!session || session->stopped || !session->app || (!lines && n))
    return;
  for (i = 0; i < n && count < 16u; ++i) {
    if (lines[i])
      session->app->dbg.breakpoints[count++] = lines[i];
  }
  session->app->dbg.breakpoint_count = count;
}

size_t turbo_c_get_breakpoints(uintptr_t handle, uint32_t *out, size_t cap) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  size_t count, i;
  if (!session || session->stopped || !session->app)
    return 0;
  count = session->app->dbg.breakpoint_count;
  if (count > 16u)
    count = 16u;
  if (out) {
    size_t copy = count < cap ? count : cap;
    for (i = 0; i < copy; ++i)
      out[i] = (uint32_t)session->app->dbg.breakpoints[i];
  }
  return count;
}

void turbo_c_set_metrics(uintptr_t handle, unsigned long flat, double cpu,
                         double mem, int estimate) {
  TurboCWebSession *session = turbo_c_web_session_(handle);
  if (!session || session->stopped || !session->app)
    return;
  session->app->metrics.flat_bytes = flat;
  session->app->metrics.cpu = cpu > 0.0 ? (unsigned long long)cpu : 0ull;
  session->app->metrics.mem = mem > 0.0 ? (unsigned long long)mem : 0ull;
  session->app->metrics.estimate = estimate != 0;
  /* L-4: all-zero metrics invalidate the display ("—") instead of
     showing stale or zero numbers after a failed compile. A genuine
     compile never reports flat/cpu/mem all zero. */
  session->app->metrics.valid =
      !(flat == 0 && session->app->metrics.cpu == 0 && session->app->metrics.mem == 0);
}
