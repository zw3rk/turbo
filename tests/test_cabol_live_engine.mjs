/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */
//
// Live-engine Node smoke test: loads the REAL unified 13-language CABOL
// browser bundle (cabol_browser_worker.bc.js) into the turbo web tool
// host (web/cabol_tools.js) and verifies, for all thirteen languages
// (cabol / pascard / adabasic / cardalog / karda / uplc / cardaql /
// spada / forthano / lamada / linada / adatalk / objuplc): compile
// writes real .uplc + .uplc.map
// with live metrics (estimate=0, flat/cpu/mem > 0), run/eval returns a
// verdict with cpu/mem > 0, check is ok on valid source and produces
// located diagnostics on invalid source, and test runs inline tests.
//
// Bundle resolution: $CABOL_WASM_WORKER, then $CABOL_BROWSER_BUNDLE,
// then the sibling cabol checkout build, then www/turbo/ and web/
// copies. If no bundle is present the test SKIPS cleanly (exit 0)
// unless a bundle was explicitly requested via an env var (exit 1).
// The multi-MB bundle is never committed; build it with:
//   (in the cabol checkout) nix develop .#wasm -c dune build //     --profile=browser -j 1 src/wasm/cabol_browser_worker.bc.js
// Run: nix develop -c node tests/test_cabol_live_engine.mjs

import { existsSync } from "node:fs";
import { createRequire } from "node:module";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { CANON_VESTING_SOURCES, SAMPLE_SOURCES, createCabolToolHost } from "../web/cabol_tools.js";

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, "..");
const explicit = process.env.CABOL_WASM_WORKER || process.env.CABOL_BROWSER_BUNDLE || null;
const candidates = [
  process.env.CABOL_WASM_WORKER,
  process.env.CABOL_BROWSER_BUNDLE,
  "/Users/angerman/Projects/zw3rk/cabol/_build/default/src/wasm/cabol_browser_worker.bc.js",
  "/Users/angerman/Projects/zw3rk/cabol-wt-v05-wasm-prop/_build/default/src/wasm/cabol_browser_worker.bc.js",
  join(root, "www/turbo/cabol_browser_worker.bc.js"),
  join(root, "web/cabol_browser_worker.bc.js"),
].filter(Boolean);
const bundle = candidates.find(p => existsSync(p));
if (!bundle) {
  if (explicit) {
    console.error(`FAIL explicit engine bundle not found: ${explicit}`);
    process.exit(1);
  }
  console.log("SKIP: cabol_browser_worker.bc.js not present (set CABOL_WASM_WORKER to run the live-engine smoke test)");
  process.exit(0);
}
console.log(`bundle: ${bundle}`);
const require = createRequire(import.meta.url);
require(bundle);
const engine = globalThis.CabolWasmEngine;
if (!engine) { console.error("FAIL: bundle did not install globalThis.CabolWasmEngine"); process.exit(1); }

const BENP = "82fdbc9227c26b0aa318e046ccdda132b4b9f8d0ea5e28a878b56d0b";
const BENK = "070aaad364e0aa33e3fd51816ccb04f9162489064a9e378ea5afcbf3";
const BENC = "62656e5f" + "5f".repeat(24); // 28 bytes
const ZERO28 = "0".repeat(56);

const CONTRACTS = {
  cabol: `       IDENTIFICATION DIVISION.
       CONTRACT-ID. T-VESTING.
       SCRIPT-PURPOSE. SPENDING.
       ENVIRONMENT DIVISION.
       CONFIGURATION SECTION.
       COMPILER-TARGET. CARDANO-UPLC-V3.
       DATA DIVISION.
       LINKAGE SECTION.
       01 SCRIPT-CONTEXT.
       05 SCRIPT-TRANSACTION.
          10 FILLER PIC X(1).
       05 VESTING-REDEEMER.
          10 FILLER PIC X(1).
       05 SCRIPT-INFO.
       10 VESTING-DATUM.
          15 BENEFICIARY PIC X(28).
          15 DEADLINE PIC S9(18) COMP-5.
       PROCEDURE DIVISION.
       VALIDATE-VESTING.
           VALIDATE SIGNATURE OF BENEFICIARY.
           VALIDATE TIME-RANGE IS AFTER DEADLINE.
           ACCEPT.
       END CONTRACT T-VESTING.
`,
  pascard: `program TClaim;
uses PlutusV3;
plutus v3;
params ctx: PlutusV3.ScriptContext;
const
  ben: PaymentKeyHash = PaymentKeyHash('${BENP}');
var
  Spend: PlutusV3.SpendingScript;
begin
  Spend := ctx.ScriptInfo as PlutusV3.SpendingScript;
  require(SignedBy(ctx.TxInfo, ben));
  require(StartsAtOrAfter(ctx.TxInfo.Validity, 1000));
  require(ValuePaidToAtLeast(ctx.TxInfo, ben, 40));
  accept;
end.
`,
  adabasic: `CONTRACT SpendingSigner
TARGET Cardano.PlutusV3

CONST Owner AS PaymentKeyHash = PaymentKeyHash("${BENP}")

VALIDATOR Main SPENDING CONTEXT Ctx
  REQUIRE Owner IN Ctx.Signers
  ACCEPT
END VALIDATOR
END CONTRACT
`,
  cardalog: `:- module(spending_paid_to, [spend/1]).
:- use_module(cardano_plutus_v3).

spend(script_context(Tx, _, spending_script(_, _))) :-
    paid_to(Tx, pkh('${BENC}'), Paid),
    Paid >= 40.

paid_to(Tx, Who, Total) :-
    sum_all(Ada, (tx_output(Tx, _, Out), out_pkh(Out, Who), out_lovelace(Out, Ada)), Total).
`,
  karda: "imports:`PlutusV3;\n" +
    `ben: 0x${BENK};\n` +
    "paidAda: {[tx;who] +/ tx.out.lovelace * tx.out.pkh = who};\n" +
    "paidLogic: {[tx;d;r;own] paidAda[tx;ben] >= 40};\n" +
    "validator: PlutusV3.spending[`data; `data; paidLogic];\n" +
    "PlutusV3.export[`validator; validator];\n",
};

const INLINE_TESTS = {
  cabol: `       TEST DIVISION.
       UNIT-TEST "after-deadline accepts".
           SET beneficiary = 0x${BENP}.
           SET signatory = 0x${BENP}.
           SET deadline = 1000.
           SET validity-lower = 2000.
           EXPECT ACCEPT.
       UNIT-TEST "before-deadline rejects".
           SET beneficiary = 0x${BENP}.
           SET signatory = 0x${BENP}.
           SET deadline = 1000.
           SET validity-lower = 500.
           EXPECT REJECT.
       PROPERTY "validity after deadline accepts" FORALL validity-lower : int(1001, 5000).
           SET beneficiary = 0x${BENP}.
           SET signatory = 0x${BENP}.
           SET deadline = 1000.
           EXPECT ACCEPT.
       END TEST DIVISION.
`,
  pascard: `test 'claim accepts' begin
  set beneficiary = 0x${BENP};
  set signatory = 0x${BENP};
  set validity-lower = 2000;
  set lovelace = 100;
  expect accept;
end;
test 'early claim rejects' begin
  set beneficiary = 0x${BENP};
  set signatory = 0x${BENP};
  set validity-lower = 500;
  set lovelace = 100;
  expect reject;
end;
property 'paid amounts accept' (lovelace: int(40, 1000)) begin
  set beneficiary = 0x${BENP};
  set signatory = 0x${BENP};
  expect accept;
end;
`,
  adabasic: `TEST "owner signs accepts"
SET signatory = 0x${BENP}
EXPECT ACCEPT
END TEST
TEST "stranger rejects"
SET signatory = 0x${ZERO28}
EXPECT REJECT
END TEST
PROPERTY "any lovelace accepts for owner" FORALL lovelace : int(0, 1000)
SET signatory = 0x${BENP}
EXPECT ACCEPT
END PROPERTY
`,
  cardalog: `test(paid_accepts) :- set(beneficiary, 0x${BENC}), set(lovelace, 100), expect(accept).
test(underpaid_rejects) :- set(beneficiary, 0x${BENC}), set(lovelace, 10), expect(reject).
property(enough_paid, [lovelace:int(40, 500)]) :- set(beneficiary, 0x${BENC}), expect(accept).
`,
  karda: `/test[paid_accepts;set[beneficiary;0x${BENK}];set[lovelace;100];expect[accept]]
/test[underpaid_rejects;set[beneficiary;0x${BENK}];set[lovelace;0];expect[reject]]
/prop[enough_paid;lovelace:int(40,500);set[beneficiary;0x${BENK}];expect[accept]]
`,
  uplc: `#pragma test "positive redeemer accepts": SET redeemer = 7; EXPECT ACCEPT
#pragma test "zero redeemer rejects": SET redeemer = 0; EXPECT REJECT
`,
  cardaql: `-- @test 'after deadline accepts'
-- @set beneficiary = 0x${BENP}
-- @set signatory = 0x${BENP}
-- @set deadline = 1000
-- @set validity-lower = 2000
-- @expect accept
-- @end
-- @test 'before deadline rejects'
-- @set beneficiary = 0x${BENP}
-- @set signatory = 0x${BENP}
-- @set deadline = 1000
-- @set validity-lower = 500
-- @expect reject
-- @end
`,
  spada: `-- @test 'after deadline accepts'
-- @set beneficiary = 0x${BENP}
-- @set signatory = 0x${BENP}
-- @set deadline = 1000
-- @set validity-lower = 2000
-- @expect accept
-- @end
-- @test 'before deadline rejects'
-- @set beneficiary = 0x${BENP}
-- @set signatory = 0x${BENP}
-- @set deadline = 1000
-- @set validity-lower = 500
-- @expect reject
-- @end
`,
  forthano: `\\ @test 'after deadline accepts'
\\ @set beneficiary = 0x${BENP}
\\ @set signatory = 0x${BENP}
\\ @set deadline = 1000
\\ @set validity-lower = 2000
\\ @expect accept
\\ @end
\\ @test 'before deadline rejects'
\\ @set beneficiary = 0x${BENP}
\\ @set signatory = 0x${BENP}
\\ @set deadline = 1000
\\ @set validity-lower = 500
\\ @expect reject
\\ @end
`,
  lamada: `; @test 'after deadline accepts'
; @set beneficiary = 0x${BENP}
; @set signatory = 0x${BENP}
; @set deadline = 1000
; @set validity-lower = 2000
; @expect accept
; @end
; @test 'before deadline rejects'
; @set beneficiary = 0x${BENP}
; @set signatory = 0x${BENP}
; @set deadline = 1000
; @set validity-lower = 500
; @expect reject
; @end
`,
  linada: `// @test 'after deadline accepts'
// @set beneficiary = 0x${BENP}
// @set signatory = 0x${BENP}
// @set deadline = 1000
// @set validity-lower = 2000
// @expect accept
// @end
// @test 'before deadline rejects'
// @set beneficiary = 0x${BENP}
// @set signatory = 0x${BENP}
// @set deadline = 1000
// @set validity-lower = 500
// @expect reject
// @end
`,
  adatalk: `" @test 'after deadline accepts' "
" @set beneficiary = 0x${BENP} "
" @set signatory = 0x${BENP} "
" @set deadline = 1000 "
" @set validity-lower = 2000 "
" @expect accept "
" @end "
" @test 'before deadline rejects' "
" @set beneficiary = 0x${BENP} "
" @set signatory = 0x${BENP} "
" @set deadline = 1000 "
" @set validity-lower = 500 "
" @expect reject "
" @end "
`,
  objuplc: `// @test 'after deadline accepts'
// @set beneficiary = 0x${BENP}
// @set signatory = 0x${BENP}
// @set deadline = 1000
// @set validity-lower = 2000
// @expect accept
// @end
// @test 'before deadline rejects'
// @set beneficiary = 0x${BENP}
// @set signatory = 0x${BENP}
// @set deadline = 1000
// @set validity-lower = 500
// @expect reject
// @end
`,
};

// The eight later languages seed from the canon/sample vesting sources
// shipped in web/cabol_tools.js (the same texts cabol.dev embeds).
Object.assign(CONTRACTS, {
  uplc: `[[plutus::validator(spending)]]
bool positive_redeemer(const ScriptContext *ctx, data_t datum, plutus_int_t redeemer) {
    return redeemer > 0;
}
`,
  cardaql: CANON_VESTING_SOURCES.cardaql,
  spada: CANON_VESTING_SOURCES.spada,
  forthano: CANON_VESTING_SOURCES.forthano,
  lamada: CANON_VESTING_SOURCES.lamada,
  linada: SAMPLE_SOURCES.linada.vesting,
  adatalk: CANON_VESTING_SOURCES.adatalk,
  objuplc: SAMPLE_SOURCES.objuplc.vesting,
});

const EXT = { cabol: ".cabol", pascard: ".pascard", adabasic: ".abas", cardalog: ".clog", karda: ".karda", uplc: ".upc", cardaql: ".upql", spada: ".ada", forthano: ".4th", lamada: ".lama", linada: ".lina", adatalk: ".atalk", objuplc: ".m" };
const ALL_LANGS = ["cabol", "pascard", "adabasic", "cardalog", "karda", "uplc", "cardaql", "spada", "forthano", "lamada", "linada", "adatalk", "objuplc"];
const INVALID = "this is not valid source @@@";

class FakeFS {
  files = new Map();
  constructor(seed = {}) { for (const [k, v] of Object.entries(seed)) this.files.set(k, v); }
  readFile(path) {
    if (!this.files.has(path)) { const e = new Error(`ENOENT ${path}`); e.code = "ENOENT"; throw e; }
    return this.files.get(path);
  }
  writeFile(path, data) { this.files.set(path, String(data)); }
}
function fakeModule() {
  const results = [], metrics = [];
  return { results, metrics, stringToNewUTF8: t => t, _free: () => {},
    _turbo_c_tool_result: (handle, id, code, ptr) => { results.push({ handle, id, code, text: ptr }); return 0; },
    _turbo_c_set_metrics: (handle, flat, cpu, mem, estimate) => { metrics.push({ flat, cpu, mem, estimate }); },
    _turbo_c_get_breakpoints: () => 0 };
}

let failures = 0;
function check(label, cond, detail = "") {
  console.log(`  ${cond ? "PASS" : "FAIL"} ${label}${cond ? "" : ` -- ${detail}`}`);
  if (!cond) failures++;
}

for (const lang of ALL_LANGS) {
  console.log(`${lang}:`);
  const file = `/workspace/contract${EXT[lang]}`;
  const uplcPath = `/workspace/contract.uplc`;
  const fs = new FakeFS({ [file]: CONTRACTS[lang] });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1, engine });
  const req = (id, verb, extra = {}) => host.handleRequest(JSON.stringify({
    id, verb, cli: lang, file, out: uplcPath,
    argv: [lang, verb, "-O3", file], ...extra }));

  await req(1, "compile");
  const uplc = fs.files.get(uplcPath) || "";
  check("compile ok (exit 0)", mod.results[0]?.code === 0, mod.results[0]?.text);
  check("compile writes real .uplc", uplc.startsWith("(program"), uplc.slice(0, 80));
  let mapOk = false;
  try { const m = JSON.parse(fs.files.get(uplcPath + ".map")); mapOk = m.version === 3 || Array.isArray(m.sources); } catch {}
  check("compile writes real .uplc.map", mapOk, String(fs.files.get(uplcPath + ".map")).slice(0, 120));
  const cm = mod.metrics.at(-1) || {};
  check("compile live metrics (estimate=0, flat/cpu/mem>0)",
    cm.estimate === 0 && cm.flat > 0 && cm.cpu > 0 && cm.mem > 0, JSON.stringify(cm));

  await req(2, "run");
  const rm = mod.metrics.at(-1) || {};
  check("run exit 0 with verdict",
    mod.results[1]?.code === 0 && /ACCEPT|REJECT|UNSUPPORTED/.test(mod.results[1]?.text || ""),
    mod.results[1]?.text);
  check("run live cpu/mem>0 (estimate=0)", rm.estimate === 0 && rm.cpu > 0 && rm.mem > 0, JSON.stringify(rm));

  await req(3, "check");
  check("check(valid) ok", mod.results[2]?.code === 0 && /check: ok/.test(mod.results[2]?.text || ""), mod.results[2]?.text);

  fs.files.set(file, INVALID);
  await req(4, "check");
  // Wave P0 diagnostic format: "file:line:col: error [CODE] message"
  // (located span + bracketed code, no colon after the severity word).
  check("check(invalid) located diagnostics, exit 1",
    mod.results[3]?.code === 1 && /:\d+:\d+: (error|warning)(:|\s*\[)/.test(mod.results[3]?.text || ""),
    mod.results[3]?.text);

  fs.files.set(file, CONTRACTS[lang] + INLINE_TESTS[lang]);
  await req(5, "test", { cases: 20, seed: 42 });
  check("test(inline) passes",
    mod.results[4]?.code === 0 && /test: \d+ passed, 0 failed/.test(mod.results[4]?.text || ""),
    mod.results[4]?.text);

  const verdict = (mod.results[1]?.text.match(/result\s+.*(ACCEPT|REJECT|UNSUPPORTED)/) || [])[1] || "?";
  console.log(`  ${lang}: flat=${cm.flat} cpu=${rm.cpu} mem=${rm.mem} verdict=${verdict}`);
}

// --- Plutus V3 / PV11 crypto builtins (full-crypto engine) -------------------
// PasCard carries the widest builtin surface; each program below must
// compile to UPLC naming the PV11 builtin(s) and evaluate to ACCEPT
// end-to-end through cabol_tools.js (compile + run, estimate=0).
const CRYPTO_PROGRAMS = {
  hashes: {
    tokens: ["sha2_256", "blake2b_256"],
    source: `program Hashes;
uses PlutusV3;
plutus v3;
params Ctx: TScriptContext;
var
  Spend : TSpendingScript;
begin
  Spend := Ctx.ScriptInfo as TSpendingScript;
  require(Sha256('abc') = Hex('ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'));
  require(Blake2b_256('abc') = Hex('bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319'));
  accept
end.
`,
  },
  signatures: {
    tokens: ["verifyEd25519Signature", "verifyEcdsaSecp256k1Signature", "verifySchnorrSecp256k1Signature"],
    source: `program Sigs;
uses PlutusV3;
plutus v3;
params Ctx: TScriptContext;
var
  Spend : TSpendingScript;
begin
  Spend := Ctx.ScriptInfo as TSpendingScript;
  require(VerifyEd25519(Hex('402e328251f221237f0b738f6acb8492fd70614d61deb1f6f8e020eb5ced7b38'), 'abc', Hex('e582db5abcb31bc0a54aeff12c9c615c8503cbb6bad2d08e9487076fd4c39d78e15aa157a10484d1bf6a9d8d8f6061d0626169da092e30114b6cd89b8f6d010b')));
  require(VerifyEcdsaSecp256k1(Hex('0212ea0bc990a7bbdfeeb99b7314f4d1dc842ee658e660add69229e065d0f796c8'), Sha256('abc'), Hex('4494160407bed3c78ca2c6d77d1dbe6c50a9a996558fd6a3911b3edc5374fae1598df8efdb72e0d0c92cc435464e78612e6467e65722679e8355b3615bf0bf3c')));
  require(VerifySchnorrSecp256k1(Hex('37732f2e11151843fa8d520a9130e111fbf0a4972a3baad858ea75aee0047f8d'), Hex('8b903a5fbb8c71afe3f7ee5bb550828b74a50a01cae940cafd626ea6043abce0'), Hex('7a8d79af8e83f2b1a50418412ddf070afa54e037b8c8d17e501558cc7643cee86546e8163c19e8e189721f7c86ba76736bdb4b1328389ff457acfc374807fe57')));
  accept
end.
`,
  },
  bls12381: {
    tokens: ["bls12_381"],
    source: `program Bls;
uses PlutusV3;
plutus v3;
params Ctx: TScriptContext;
var
  Spend : TSpendingScript;
  G, H : BlsG1;
  Q, T : BlsG2;
  L, R : BlsMlResult;
begin
  Spend := Ctx.ScriptInfo as TSpendingScript;
  G := BlsG1HashToGroup(Hex('01'), 'dst-one');
  H := BlsG1HashToGroup(Hex('02'), 'dst-one');
  Q := BlsG2HashToGroup(Hex('03'), 'dst-two');
  T := BlsG2HashToGroup(Hex('04'), 'dst-two');
  require(Length(BlsG1Compress(G)) = 48);
  require(Length(BlsG2Compress(Q)) = 96);
  require(BlsG1Equal(G, BlsG1Uncompress(BlsG1Compress(G))));
  require(BlsG2Equal(Q, BlsG2Uncompress(BlsG2Compress(Q))));
  require(BlsG1Equal(BlsG1Add(G, H), BlsG1Add(H, G)));
  require(BlsG2Equal(BlsG2Add(Q, T), BlsG2Add(T, Q)));
  require(BlsG1Equal(BlsG1ScalarMul(2, G), BlsG1ScalarMul(2, G)));
  require(BlsG2Equal(BlsG2ScalarMul(2, Q), BlsG2ScalarMul(2, Q)));
  L := BlsMillerLoop(BlsG1ScalarMul(2, G), Q);
  R := BlsMillerLoop(G, BlsG2ScalarMul(2, Q));
  require(BlsFinalVerify(L, R));
  require(BlsFinalVerify(BlsMulMlResult(L, L), BlsMulMlResult(L, L)));
  accept
end.
`,
  },
};

console.log("pascard PV11 crypto:");
for (const [name, crypto] of Object.entries(CRYPTO_PROGRAMS)) {
  const file = `/workspace/crypto-${name}.pascard`;
  const uplcPath = `/workspace/crypto-${name}.uplc`;
  const fs = new FakeFS({ [file]: crypto.source });
  const mod = fakeModule();
  const host = createCabolToolHost({ FS: fs, module: mod, handle: 1, engine });
  const req = (id, verb) => host.handleRequest(JSON.stringify({
    id, verb, cli: "pascard", file, out: uplcPath,
    argv: ["pascard", verb, "-O3", file] }));
  await req(1, "compile");
  const uplc = fs.files.get(uplcPath) || "";
  check(`${name}: compile exit 0`, mod.results[0]?.code === 0, mod.results[0]?.text);
  for (const token of crypto.tokens) {
    check(`${name}: uplc names builtin ${token}`, uplc.includes(token), uplc.slice(0, 120));
  }
  const cm = mod.metrics.at(-1) || {};
  check(`${name}: live metrics (estimate=0)`, cm.estimate === 0 && cm.flat > 0 && cm.cpu > 0 && cm.mem > 0, JSON.stringify(cm));
  await req(2, "run");
  check(`${name}: run ACCEPT with live cpu/mem`,
    mod.results[1]?.code === 0 && /ACCEPT/.test(mod.results[1]?.text || ""),
    mod.results[1]?.text);
  const rm = mod.metrics.at(-1) || {};
  check(`${name}: run live cpu/mem>0 (estimate=0)`, rm.estimate === 0 && rm.cpu > 0 && rm.mem > 0, JSON.stringify(rm));
  await req(3, "check");
  check(`${name}: check ok`, mod.results[2]?.code === 0 && /check: ok/.test(mod.results[2]?.text || ""), mod.results[2]?.text);
}

if (failures) { console.log(`\nFAIL: ${failures} live-engine check(s) failed`); process.exit(1); }
console.log("\nPASS: live 13-language CABOL engine verified through web/cabol_tools.js (compile/run/check/test) + PV11 crypto (Sha2_256/Blake2b_256/Ed25519/secp256k1/BLS12-381)");
