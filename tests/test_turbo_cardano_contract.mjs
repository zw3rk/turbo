// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
// Pure-JS Conway Plutus V3 contract builder tests (web/cardano_contract.js):
// Blake2b RFC 7693 vectors (cross-checked with hashlib), Bech32 BIP-173,
// script hash = blake2b_224(0x03||cbor(flat)), Plutus Data presets,
// CIP-30 UTxO decoding, and lock / ref-script / spend tx structure.
// Run: node --test tests/test_turbo_cardano_contract.mjs
import assert from "node:assert/strict";
import test from "node:test";
import {
  PLUTUS_V3_COST_MODEL, bech32Decode, bech32Encode, blake2b, blake2b224, blake2b256, buildLockTx,
  buildRefScriptTx, buildSpendScriptTx, bytesToAddress, bytesToHex, cborArrayHeader,
  cborBytes, cborDecodeWhole, cborInt, cborMapHeader, cborTag, cborUint,
  computeScriptDataHash, concatBytes, decodeUtxo, doubleCborHex,
  enterpriseScriptAddress, hexToBytes, plutusDataFromSpec, plutusV3ScriptHash,
  singleCborScript,
} from "../web/cardano_contract.js";

const hex = b => bytesToHex(b);
const HASH_AA = "aa".repeat(32), HASH_BB = "bb".repeat(32), HASH_CC = "cc".repeat(32);
const walletAddrBytes = new Uint8Array(57).fill(7); walletAddrBytes[0] = 0x60;
const changeAddress = bytesToAddress(walletAddrBytes, 0);
const flatHex = "deadbeef0102";

test("blake2b: RFC 7693 / hashlib vectors (224/256/512)", () => {
  assert.equal(hex(blake2b224(new Uint8Array(0))), "836cc68931c2e4e3e838602eca1902591d216837bafddfe6f0c8cb07");
  assert.equal(hex(blake2b224(Buffer.from("abc"))), "9bd237b02a29e43bdd6738afa5b53ff0eee178d6210b618e4511aec8");
  assert.equal(hex(blake2b256(new Uint8Array(0))), "0e5751c026e543b2e8ab2eb06099daa1d1e5df47778f7787faab45cdf12fe3a8");
  assert.equal(hex(blake2b256(Buffer.from("abc"))), "bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319");
  assert.equal(hex(blake2b(Buffer.from("The quick brown fox jumps over the lazy dog"), 64)),
    "a8add4bdddfd93e4877d2746e62817b116364a1fa7bc148d95090bc7333b3673f82401cf7aa2e4cb1ecd90296e3f14cb5413f8ed77be73045b13914cdcd6a918");
  assert.throws(() => blake2b(new Uint8Array(0), 0), /output length/);
  assert.throws(() => blake2b(new Uint8Array(0), 65), /output length/);
});

test("bech32: BIP-173 roundtrip, checksum and case rules", () => {
  const payload = new Uint8Array(29); payload[0] = 0x70; payload.fill(9, 1);
  const addr = bech32Encode("addr_test", payload);
  assert.match(addr, /^addr_test1w/);
  const dec = bech32Decode(addr);
  assert.equal(dec.hrp, "addr_test");
  assert.deepEqual(dec.data, payload);
  assert.throws(() => bech32Decode(addr.slice(0, -1) + (addr.at(-1) === "q" ? "p" : "q")), /checksum/);
  assert.throws(() => bech32Decode("Addr_test1" + addr.slice(10)), /mixed case/);
  // Known BIP-173 valid checksum string decodes without throwing.
  assert.equal(bech32Decode("A12UEL5L").hrp, "a");
});

test("plutus V3 script hash + enterprise address + double CBOR envelope", () => {
  // Conway / Cardano ledger: blake2b_224(0x03 || singleCborScript(flat)).
  assert.equal(plutusV3ScriptHash("deadbeef"), "27fc2855aab1932a857eb6007ee61f6ea1eaa5e5a4191b57e3819ebb");
  assert.equal(hex(singleCborScript("deadbeef")), "44deadbeef");
  assert.equal(doubleCborHex("deadbeef"), "4544deadbeef");
  const ent = enterpriseScriptAddress(flatHex, "preprod");
  assert.match(ent.address, /^addr_test1w/);
  assert.equal(ent.addressBytes[0], 0x70);
  assert.equal(ent.scriptHash, plutusV3ScriptHash(flatHex));
  const main = enterpriseScriptAddress(flatHex, "mainnet");
  assert.match(main.address, /^addr1w/);
  assert.equal(main.addressBytes[0], 0x71);
  assert.equal(main.scriptHash, ent.scriptHash);
});

test("plutus data: unit/int/bytes/constr/JSON/raw CBOR", () => {
  assert.equal(hex(plutusDataFromSpec("unit")), "d87980");
  assert.equal(hex(plutusDataFromSpec("42")), "182a");
  assert.equal(hex(plutusDataFromSpec("-1")), "20");
  assert.equal(hex(plutusDataFromSpec("bytes:deadbeef")), "44deadbeef");
  assert.equal(hex(plutusDataFromSpec("d87980")), "d87980");
  assert.equal(hex(plutusDataFromSpec('{"constructor":0,"fields":[{"int":42}]}')), "d87981" + "182a");
  assert.equal(hex(plutusDataFromSpec('{"bytes":"00ff"}')), "4200ff");
  assert.throws(() => plutusDataFromSpec("nonsense!"), /unrecognised/);
  assert.throws(() => plutusDataFromSpec("zz"), /unrecognised/);
});

function utxoFixture(txHash, index, lovelace, { assets = null, mapForm = false, datumOptionHex = null } = {}) {
  const value = assets ? [lovelace, assets] : lovelace;
  const addr = walletAddrBytes;
  const output = mapForm
    ? new Map([[0n, addr], [1n, value]])
    : [addr, value];
  const cbor = (val) => {
    // Minimal encoder for the fixture via the module's decode inverse:
    // build with cborEncode-equivalent manual bytes is avoided; instead
    // the fixture is assembled from hex helpers below.
    throw new Error("unused");
  };
  void cbor;
  // Hand-assembled CBOR: 82 82 58<<tx>> idx  output
  const parts = [];
  const encHead = (major, n) => {
    if (n < 24) return [((major << 5) | n)];
    if (n < 256) return [((major << 5) | 24), n];
    return [((major << 5) | 25), (n >> 8) & 255, n & 255];
  };
  const encBytes = b => [...encHead(2, b.length), ...b];
  const encInt = n => {
    if (n >= 0n && n < 24n) return [Number(n)];
    if (n >= 0n && n < 256n) return [0x18, Number(n)];
    if (n >= 0n && n < 65536n) return [0x19, Number(n >> 8n), Number(n & 255n)];
    // 8-byte form for large lovelace
    const bytes = []; let v = n;
    for (let i = 0; i < 8; i++) { bytes.unshift(Number(v & 255n)); v >>= 8n; }
    return [0x1b, ...bytes];
  };
  const encValue = (lov, ast) => {
    if (!ast) return encInt(lov);
    const out = [0x82, ...encInt(lov), 0xa1, ...encBytes(hexToBytes(ast.policy)), 0xa1, ...encBytes(hexToBytes(ast.name)), ...encInt(ast.amount)];
    return out;
  };
  parts.push(0x82);
  parts.push(0x82, ...encBytes(hexToBytes(txHash)), ...encInt(BigInt(index)));
  if (mapForm) {
    parts.push(datumOptionHex ? 0xa3 : 0xa2, 0x00, ...encBytes(addr), 0x01, ...encValue(lovelace, assets));
    if (datumOptionHex) parts.push(0x02, ...Array.from(hexToBytes(datumOptionHex)));
  } else {
    parts.push(datumOptionHex ? 0x83 : 0x82, ...encBytes(addr), ...encValue(lovelace, assets));
    if (datumOptionHex) parts.push(...Array.from(hexToBytes(datumOptionHex)));
  }
  return parts.map(b => b.toString(16).padStart(2, "0")).join("");
}

test("CIP-30 UTxO decode: Shelley array, Conway map, multi-asset", () => {
  const plain = decodeUtxo(utxoFixture(HASH_AA, 1, 5000000n));
  assert.equal(plain.txHash, HASH_AA);
  assert.equal(plain.index, 1);
  assert.equal(plain.lovelace, 5000000n);
  assert.equal(plain.address, changeAddress);
  const mapped = decodeUtxo(utxoFixture(HASH_BB, 0, 7000000n, { mapForm: true }));
  assert.equal(mapped.lovelace, 7000000n);
  const multi = decodeUtxo(utxoFixture(HASH_CC, 2, 3000000n, { assets: { policy: "11".repeat(28), name: "544f4b", amount: 5n } }));
  assert.equal(multi.assets.length, 1);
  assert.equal(multi.assets[0].amount, 5n);
  assert.throws(() => decodeUtxo("00"), /UTxO/);
  // Conway datum_option: [1, #6.24(bytes .cbor datum)] (inline) and
  // [0, hash32] (hash), in map form and legacy array form.
  const inlineOpt = "8201" + "d818" + "43" + "d87980";
  const hash32 = "22".repeat(32);
  const hashOpt = "8200" + "5820" + hash32;
  const inl = decodeUtxo(utxoFixture(HASH_AA, 0, 5000000n, { mapForm: true, datumOptionHex: inlineOpt }));
  assert.equal(inl.datumHex, "d87980");
  assert.equal(inl.datumHash, null);
  const hsh = decodeUtxo(utxoFixture(HASH_AA, 0, 5000000n, { mapForm: true, datumOptionHex: hashOpt }));
  assert.equal(hsh.datumHex, null);
  assert.equal(hsh.datumHash, hash32);
  const inlArr = decodeUtxo(utxoFixture(HASH_AA, 0, 5000000n, { datumOptionHex: inlineOpt }));
  assert.equal(inlArr.datumHex, "d87980");
  const hshArr = decodeUtxo(utxoFixture(HASH_AA, 0, 5000000n, { datumOptionHex: hashOpt }));
  assert.equal(hshArr.datumHash, hash32);
});

const walletUtxos = [
  { txHash: HASH_BB, index: 0, lovelace: 20000000n, assets: [] },
  { txHash: HASH_AA, index: 1, lovelace: 5000000n, assets: [] },
];

test("buildLockTx: canonical inputs, inline datum, fee convergence, balance", () => {
  const script = enterpriseScriptAddress(flatHex, "preprod");
  const lockWallet = [
    { txHash: HASH_BB, index: 0, lovelace: 3000000n, assets: [] },
    { txHash: HASH_AA, index: 1, lovelace: 3000000n, assets: [] },
  ];
  const built = buildLockTx({
    walletUtxos: lockWallet, changeAddress, scriptAddress: script.address,
    lockLovelace: 2000000n, datumHex: "unit",
  });
  assert.match(built.txHash, /^[0-9a-f]{64}$/);
  assert.ok(built.fee > 155381n);
  assert.ok(built.txHex.startsWith("84"), "Conway tx must be a 4-element array");
  const tx = cborDecodeWhole(built.txHex);
  assert.ok(Array.isArray(tx) && tx.length === 4);
  assert.equal(tx[2], true);
  assert.equal(tx[3], null);
  const body = tx[0];
  assert.ok(body instanceof Map);
  const inputs = body.get(0n).value;
  // Canonical order: txHash aa.. before bb..
  assert.equal(bytesToHex(inputs[0][0]), HASH_AA);
  assert.equal(bytesToHex(inputs[1][0]), HASH_BB);
  const outputs = body.get(1n);
  assert.equal(outputs.length, 2);
  const lockOut = outputs[0];
  assert.ok(lockOut instanceof Map);
  assert.equal(lockOut.get(1n), 2000000n);
  const datum = lockOut.get(2n);
  assert.ok(Array.isArray(datum) && datum.length === 2, "datum_option must be [1, tag24(bytes)]");
  assert.equal(datum[0], 1n);
  assert.equal(datum[1].tag, 24);
  assert.equal(bytesToHex(datum[1].value), "d87980");
  // Balance: selected inputs = lock + change + fee
  const inSum = lockWallet.reduce((s, u) => s + u.lovelace, 0n);
  assert.equal(inSum, 2000000n + built.changeLovelace + built.fee);
  assert.throws(() => buildLockTx({ walletUtxos, changeAddress, scriptAddress: script.address, lockLovelace: 1000n }), /below minUTxO/);
  // Non-inline lock: datum_option = [0, blake2b_256(datumCbor)].
  const hashed = buildLockTx({
    walletUtxos: lockWallet, changeAddress, scriptAddress: script.address,
    lockLovelace: 2000000n, datumHex: "unit", inlineDatum: false,
  });
  const htx = cborDecodeWhole(hashed.txHex);
  const hdatum = htx[0].get(1n)[0].get(2n);
  assert.ok(Array.isArray(hdatum) && hdatum.length === 2);
  assert.equal(hdatum[0], 0n);
  assert.equal(bytesToHex(hdatum[1]), bytesToHex(blake2b256(hexToBytes("d87980"))));
});

test("computeScriptDataHash: V3 language key 2, empty datums omitted (Conway)", () => {
  const exUnits = { mem: 100000n, cpu: 2000000n };
  // Independent Conway preimage: redeemers || languages{2: costModel}
  // with NO datums member when the tx witness set carries no datums.
  const redeemerCbor = concatBytes([
    cborMapHeader(1),
    concatBytes([cborArrayHeader(2), cborInt(0n), cborUint(1n)]),
    concatBytes([cborArrayHeader(2), plutusDataFromSpec("unit"), concatBytes([cborArrayHeader(2), cborUint(exUnits.mem), cborUint(exUnits.cpu)])]),
  ]);
  const languagesCbor = concatBytes([cborMapHeader(1), cborInt(2n),
    concatBytes([cborArrayHeader(PLUTUS_V3_COST_MODEL.length), ...PLUTUS_V3_COST_MODEL.map(n => cborInt(BigInt(n)))])]);
  const expectedNoDatum = bytesToHex(blake2b256(concatBytes([redeemerCbor, languagesCbor])));
  assert.equal(computeScriptDataHash({ redeemerDataHex: "unit", redeemerIndex: 1, exUnits, datumHexes: [] }), expectedNoDatum);
  // With a witness-set datum the set (tag 258) joins the preimage.
  const datumsCbor = cborTag(258, concatBytes([cborArrayHeader(1), plutusDataFromSpec("d87980")]));
  const expectedDatum = bytesToHex(blake2b256(concatBytes([redeemerCbor, datumsCbor, languagesCbor])));
  assert.equal(computeScriptDataHash({ redeemerDataHex: "unit", redeemerIndex: 1, exUnits, datumHexes: ["d87980"] }), expectedDatum);
  assert.notEqual(expectedNoDatum, expectedDatum);
});

test("buildRefScriptTx: script_ref tag24([3, script]), minUTxO, predicted hash", () => {
  const built = buildRefScriptTx({ walletUtxos, changeAddress, flatHex });
  assert.equal(built.refIndex, 0);
  const tx = cborDecodeWhole(built.txHex);
  const outputs = tx[0].get(1n);
  const refOut = outputs[0];
  const sref = refOut.get(3n);
  assert.equal(sref.tag, 24);
  const inner = cborDecodeWhole(sref.value);
  assert.equal(inner[0], 3n);
  // plutus_v3_script in script_ref is double-CBOR so ledger unwraps outer bytes
  // to singleCborScript(flatHex) and hashes blake2b_224(0x03 || single).
  assert.equal(bytesToHex(inner[1]), bytesToHex(singleCborScript(flatHex)));
  assert.equal(bytesToHex(blake2b224(concatBytes([Uint8Array.of(0x03), inner[1]]))), plutusV3ScriptHash(flatHex));
  assert.equal(built.refTxHash, built.txHash);
  assert.ok(built.refFee > 0n);
});

test("buildSpendScriptTx: redeemer index, script_data_hash, collateral, balance", () => {
  const scriptUtxo = { txHash: HASH_CC, index: 0, lovelace: 2000000n, datumHex: "d87980" };
  const collateral = [{ txHash: "dd".repeat(32), index: 0, lovelace: 5000000n, assets: [] }];
  const built = buildSpendScriptTx({
    scriptUtxo, walletUtxos, collateralUtxos: collateral, changeAddress,
    flatHex, redeemerHex: "unit", exUnits: { mem: 100000n, cpu: 2000000n },
  });
  const tx = cborDecodeWhole(built.txHex);
  const body = tx[0];
  // script_data_hash present and matches recomputation at the same index
  const inputs = body.get(0n).value;
  const redIdx = inputs.findIndex(i => bytesToHex(i[0]) === HASH_CC);
  assert.equal(built.scriptIndex, redIdx);
  assert.equal(body.get(11n).length, 32);
  // Inline-datum script UTxO: datum stays out of witness_set[4] and
  // out of the script_data_hash preimage.
  const expectHash = computeScriptDataHash({ redeemerDataHex: "unit", redeemerIndex: redIdx, exUnits: { mem: 100000n, cpu: 2000000n }, datumHexes: [] });
  assert.equal(bytesToHex(body.get(11n)), expectHash);
  assert.equal(built.scriptDataHash, expectHash);
  assert.equal(tx.length, 4);
  assert.equal(tx[2], true);
  assert.equal(tx[3], null);
  assert.ok(!tx[1].has(4n), "inline datum must not be duplicated into witness_set[4]");
  // Collateral return (16) + total collateral (17) = collateral input
  assert.equal(built.totalCollateral + built.collateralReturn, 5000000n);
  assert.equal(built.totalCollateral, (built.fee * 150n + 99n) / 100n);
  assert.ok(body.get(16n) instanceof Map);
  assert.equal(body.get(13n).value.length, 1);
  // Witness set: redeemers key 5 + plutus V3 scripts key 7
  const ws = tx[1];
  assert.ok(ws instanceof Map);
  assert.ok(ws.has(5n));
  assert.ok(ws.has(7n));
  const v3Set = ws.get(7n);
  assert.equal(v3Set.tag, 258);
  assert.equal(bytesToHex(v3Set.value[0]), bytesToHex(singleCborScript(flatHex)));
  assert.equal(bytesToHex(blake2b224(concatBytes([Uint8Array.of(0x03), v3Set.value[0]]))), plutusV3ScriptHash(flatHex));
  const reds = ws.get(5n);
  const redKey = Array.from(reds.keys())[0];
  assert.equal(Number(redKey[1]), redIdx);
  // Balance: script + wallet inputs = dest + change + fee
  const walletSum = walletUtxos.reduce((s, u) => s + u.lovelace, 0n);
  assert.equal(2000000n + walletSum, 2000000n + built.changeLovelace + built.fee);
  assert.ok(built.exFee > 0n);
  // Fail-closed without flatHex/ref and without collateral
  assert.throws(() => buildSpendScriptTx({ scriptUtxo, walletUtxos, collateralUtxos: collateral, changeAddress }), /flatHex|refInput/);
  assert.throws(() => buildSpendScriptTx({ scriptUtxo, walletUtxos: walletUtxos.map(u => ({ ...u, assets: [{ policy: "11".repeat(28), name: "", amount: 1n }] })), collateralUtxos: [], changeAddress, flatHex }), /collateral/);
});

test("buildSpendScriptTx via CIP-33 reference input omits inline witness", () => {
  const scriptUtxo = { txHash: HASH_CC, index: 3, lovelace: 2000000n, datumHex: "d87980" };
  const built = buildSpendScriptTx({
    scriptUtxo, walletUtxos, collateralUtxos: [{ txHash: "dd".repeat(32), index: 0, lovelace: 5000000n, assets: [] }],
    changeAddress, refInput: { txHash: HASH_AA, index: 1 }, redeemerHex: "d87980",
    exUnits: { mem: 50000n, cpu: 1000000n }, ttl: 123456n, validityStart: 100n,
    requiredSigners: [new Uint8Array(28).fill(3)],
  });
  const tx = cborDecodeWhole(built.txHex);
  const body = tx[0];
  assert.equal(body.get(3n), 123456n);
  assert.equal(body.get(8n), 100n);
  assert.equal(body.get(14n).tag, 258);
  assert.equal(body.get(14n).value.length, 1);
  assert.equal(body.get(18n).value.length, 1);
  assert.ok(!tx[1].has(7n));
});

test("buildSpendScriptTx: non-inline datum goes to witness_set[4] + hash; signer set tag 258", () => {
  const scriptUtxo = { txHash: HASH_CC, index: 0, lovelace: 2000000n, datumHash: bytesToHex(blake2b256(hexToBytes("d87980"))) };
  const built = buildSpendScriptTx({
    scriptUtxo, walletUtxos, collateralUtxos: [{ txHash: "dd".repeat(32), index: 0, lovelace: 5000000n, assets: [] }],
    changeAddress, flatHex, redeemerHex: "unit", datumHex: "d87980", inlineDatum: false,
    exUnits: { mem: 100000n, cpu: 2000000n },
    requiredSigners: [new Uint8Array(28).fill(9), new Uint8Array(28).fill(3)],
  });
  const tx = cborDecodeWhole(built.txHex);
  const wsDatums = tx[1].get(4n);
  assert.equal(wsDatums.tag, 258);
  assert.equal(wsDatums.value.length, 1);
  assert.equal(wsDatums.value[0].tag, 121);
  assert.deepEqual(wsDatums.value[0].value, []);
  const expectHash = computeScriptDataHash({ redeemerDataHex: "unit", redeemerIndex: built.scriptIndex, exUnits: { mem: 100000n, cpu: 2000000n }, datumHexes: ["d87980"] });
  assert.equal(built.scriptDataHash, expectHash);
  const signers = tx[0].get(14n);
  assert.equal(signers.tag, 258, "required_signers is a Conway set (tag 258)");
  assert.equal(signers.value.length, 2);
  // Mismatched datum vs on-chain datum hash fails closed.
  assert.throws(() => buildSpendScriptTx({
    scriptUtxo, walletUtxos, collateralUtxos: [{ txHash: "dd".repeat(32), index: 0, lovelace: 5000000n, assets: [] }],
    changeAddress, flatHex, redeemerHex: "unit", datumHex: "42", inlineDatum: false,
    exUnits: { mem: 100000n, cpu: 2000000n },
  }), /datum hash mismatch/);
});

test("buildSpendScriptTx: collateral return below minUTxO is omitted, all collateral taken", () => {
  const scriptUtxo = { txHash: HASH_CC, index: 0, lovelace: 2000000n, datumHex: "d87980" };
  const built = buildSpendScriptTx({
    scriptUtxo, walletUtxos, collateralUtxos: [{ txHash: "dd".repeat(32), index: 0, lovelace: 600000n, assets: [] }],
    changeAddress, flatHex, redeemerHex: "unit", exUnits: { mem: 100000n, cpu: 2000000n },
  });
  const tx = cborDecodeWhole(built.txHex);
  assert.ok(!tx[0].has(16n), "under-minUTxO collateral_return must not be emitted");
  assert.equal(tx[0].get(17n), 600000n);
  assert.equal(built.totalCollateral + built.collateralReturn, 600000n);
  assert.equal(built.collateralReturn, 0n);
  // Fee must cover the final signed size: a VKey witness adds ~103 bytes.
  const unsignedBytes = built.txHex.length / 2;
  const signedMinFee = 155381n + 44n * (BigInt(unsignedBytes + 103) + 16n) + built.exFee;
  assert.ok(built.fee >= signedMinFee, `fee ${built.fee} < signed-min ${signedMinFee}`);
});
