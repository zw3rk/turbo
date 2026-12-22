/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdtempSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import test from "node:test";
import {
  bundleFor, bundleZipFor, crc32, hash53, parseBundleZip, readBundleFromHash, sourceMap,
  validateBundleEntryName, validateBundleManifest, zipStore,
} from "../www/turbo/cabol_bundle.js";
import { CANON_VESTING_SOURCES, uplcFor } from "../www/turbo/cabol_tools.js";

const enc = new TextEncoder();

test("crc32 matches the standard check value; hash53 is stable", () => {
  assert.equal(crc32(enc.encode("123456789")), 0xcbf43926);
  assert.equal(hash53("turbo"), hash53("turbo"));
  assert.notEqual(hash53("turbo"), hash53("turbo!"));
  assert.match(hash53("turbo"), /^[0-9a-f]{14}$/);
});

test("sourceMap is Source Map V3 with one group per UPLC line", () => {
  const map = sourceMap({ name: "escrow.karda", source: "a\n"*1 + "b\nc\n" }, "(program x)\nsecond\nthird\n", "checked");
  assert.equal(map.version, 3);
  assert.deepEqual(map.sources, ["escrow.karda"]);
  assert.equal(map.mappings.split(";").length, 4);
  assert.deepEqual(map.unchecked, []);
});

test("bundleFor produces a turbo-bundle/1 record with a 10-char id prefix", () => {
  const b = bundleFor({ name: "escrow.karda", lang: "karda", template: "escrow", source: "s", breakpoints: [3], mode: "unchecked", cursor: { line: 2, col: 1 } });
  assert.equal(b.format, "turbo-bundle/1");
  assert.equal(b.checkMode, "unchecked");
  assert.ok(b.flags.some(f => f.startsWith("--unchecked=")));
  assert.match(b.id, /^[0-9a-f]{14}$/);
});

test("bundleFor carries TurboUplC/TurboCardaQL edition metadata", () => {
  const upc = bundleFor({ name: "vesting.upc", lang: "uplc", template: "vesting", source: CANON_VESTING_SOURCES.uplc, breakpoints: [], mode: "checked", cursor: { line: 1, col: 1 } });
  assert.equal(upc.edition, "TurboUplC");
  assert.equal(upc.lang, "uplc");
  assert.equal(upc.file, "vesting.upc");
  const upql = bundleFor({ name: "vesting.upql", lang: "cardaql", template: "vesting", source: CANON_VESTING_SOURCES.cardaql, breakpoints: [], mode: "checked", cursor: { line: 1, col: 1 } });
  assert.equal(upql.edition, "TurboCardaQL");
  assert.equal(upql.lang, "cardaql");
  assert.equal(upql.file, "vesting.upql");
});

test("bundleFor carries TurboSPADA metadata; hash deep link round-trips", async () => {
  const ada = bundleFor({ name: "vesting.ada", lang: "spada", template: "vesting", source: CANON_VESTING_SOURCES.spada, breakpoints: [3], mode: "checked", cursor: { line: 1, col: 1 } });
  assert.equal(ada.edition, "TurboSPADA");
  assert.equal(ada.lang, "spada");
  assert.equal(ada.file, "vesting.ada");
  // #b=<packed> share link as built by cabol.dev: base64url(JSON turbo-bundle/1)
  const packed = Buffer.from(JSON.stringify(ada), "utf8").toString("base64url");
  const decoded = readBundleFromHash(`#b=${packed}`);
  assert.equal(decoded.lang, "spada");
  assert.equal(decoded.file, "vesting.ada");
  assert.equal(decoded.source, CANON_VESTING_SOURCES.spada);
  assert.equal(readBundleFromHash("#b=@@@"), null);
  assert.equal(readBundleFromHash("#export"), null);
  assert.equal(readBundleFromHash(`#b=${Buffer.from(JSON.stringify({ format: "nope" })).toString("base64url")}`), null);
  // A spada artifact bundle validates against the strict manifest schema.
  const u = uplcFor({ lang: "spada", template: "vesting", source: CANON_VESTING_SOURCES.spada, mode: "checked" });
  const bundle = await bundleZipFor({
    name: "vesting.ada", lang: "spada", template: "vesting", source: CANON_VESTING_SOURCES.spada,
    uplcText: u.text, provenance: u.provenance, deployable: u.deployable, reference: u.reference,
    metrics: { flat: 266, cpu: 6027446, mem: 25856, fee: 13894, estimate: false, basis: "measured · wave4e O3" },
    mode: "checked", breakpoints: [], cursor: { line: 1, col: 1 }, pristine: true, scenario: "V1-after-deadline-signed",
  });
  const parsed = await parseBundleZip(bundle.zip);
  const manifest = JSON.parse(parsed.entries.find(e => e.name === "manifest.json").text);
  assert.equal(manifest.contract.language, "spada");
  assert.equal(manifest.contract.extension, ".ada");
  assert.equal(validateBundleManifest(manifest), manifest);
});

test("bundleFor carries TurboForthano/TurboLamAda/TurboLinAda/TurboAdaTalk metadata; hash deep links round-trip", async () => {
  const NEW4 = [
    ["forthano", "TurboForthano", ".4th", "RECORD VESTING-DATUM"],
    ["lamada", "TurboLamAda", ".lama", "(define-validator vesting spending"],
    ["linada", "TurboLinAda", ".lina", "validator Vesting"],
    ["adatalk", "TurboAdaTalk", ".atalk", "Validator subclass: Vesting ["],
    ["objuplc", "TurboObjUplC", ".m", "@record VestingDatum"],
  ];
  for (const [lang, edition, ext, needle] of NEW4) {
    const file = `vesting${ext}`;
    const record = bundleFor({ name: file, lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], breakpoints: [3], mode: "checked", cursor: { line: 1, col: 1 } });
    assert.equal(record.edition, edition, lang);
    assert.equal(record.lang, lang);
    assert.equal(record.file, file);
    const packed = Buffer.from(JSON.stringify(record), "utf8").toString("base64url");
    const decoded = readBundleFromHash(`#b=${packed}`);
    assert.equal(decoded.lang, lang);
    assert.equal(decoded.file, file);
    assert.equal(decoded.source, CANON_VESTING_SOURCES[lang]);
    assert.ok(CANON_VESTING_SOURCES[lang].includes(needle), lang);
    const u = uplcFor({ lang, template: "vesting", source: CANON_VESTING_SOURCES[lang], mode: "checked" });
    const bundle = await bundleZipFor({
      name: file, lang, template: "vesting", source: CANON_VESTING_SOURCES[lang],
      uplcText: u.text, provenance: u.provenance, deployable: u.deployable, reference: u.reference,
      metrics: { flat: 266, cpu: 6027446, mem: 25856, fee: 13894, estimate: false, basis: "measured · wave4e O3" },
      mode: "checked", breakpoints: [], cursor: { line: 1, col: 1 }, pristine: true, scenario: "V1-after-deadline-signed",
    });
    const parsed = await parseBundleZip(bundle.zip);
    const manifest = JSON.parse(parsed.entries.find(e => e.name === "manifest.json").text);
    assert.equal(manifest.contract.language, lang);
    assert.equal(manifest.contract.extension, ext);
    assert.equal(manifest.contract.edition, edition);
    assert.equal(validateBundleManifest(manifest), manifest);
  }
});

test("zipStore + artifact bundle passes Python zipfile.testzip and verify_zip expectations", async () => {
  const source = CANON_VESTING_SOURCES.cabol;
  const u = uplcFor({ lang: "cabol", template: "vesting", source, mode: "checked" });
  const bundle = await bundleZipFor({
    name: "vesting.cabol", lang: "cabol", template: "vesting", source,
    uplcText: u.text, provenance: u.provenance, deployable: u.deployable,
    reference: u.reference,
    metrics: { flat: 266, cpu: 6027446, mem: 25856, fee: 13894, estimate: false, basis: "measured · wave4e O3" },
    mode: "checked", breakpoints: [3, 7], cursor: { line: 2, col: 1 },
    pristine: true, scenario: "V1-after-deadline-signed",
  });
  assert.equal(bundle.zipName, "vesting-cabol-bundle.zip");
  assert.deepEqual(bundle.entries.map(e => e.name),
    ["vesting.cabol", "vesting.uplc", "vesting.uplc.map", "manifest.json"]);
  // zipStore alone also round-trips through Python.
  const solo = zipStore([{ name: "a.txt", data: enc.encode("hello") }]);
  const dir = mkdtempSync(join(tmpdir(), "turbo-bundle-test-"));
  const zipPath = join(dir, bundle.zipName);
  const soloPath = join(dir, "solo.zip");
  writeFileSync(zipPath, bundle.zip);
  writeFileSync(soloPath, solo);
  const script = `
import hashlib, json, sys, zipfile
path = sys.argv[1]
assert zipfile.is_zipfile(path), "not a zip"
raw = open(path, "rb").read()
assert raw[:4] == b"PK\\x03\\x04", "missing local header"
with zipfile.ZipFile(path) as zf:
    assert zf.testzip() is None, "CRC mismatch"
    names = zf.namelist()
    assert names == ["vesting.cabol", "vesting.uplc", "vesting.uplc.map", "manifest.json"], names
    assert all(i.compress_type == zipfile.ZIP_STORED and i.flag_bits & 0x800 for i in zf.infolist()), "store/utf8 flags"
    man = json.loads(zf.read("manifest.json"))
    assert man["format"] == "cabol-artifact-bundle/1"
    assert man["generator"]["version"] == "0.5.0"
    cm = man["compiler"]
    assert cm["version"] == "0.4.0" and cm["plutusVersion"] == "v3" and cm["checkMode"] == "checked"
    assert cm["command"].startswith("cabol")
    m = man["metrics"]
    assert m["flatBytes"] == 266 and m["exBudget"]["cpu"] == 6027446 and m["basis"] == "measured"
    assert man["script"]["type"] == "PlutusScriptV3"
    assert man["blueprint"]["preamble"]["plutusVersion"] == "v3"
    h = man["handoff"]
    assert h["format"] == "turbo-bundle/1" and h["protocol"].startswith("turbo://open?")
    assert "--import=" in h["native"]
    assert h["breakpoints"] == [3, 7]
    for key in ("source", "uplc", "sourceMap"):
        a = man["artifacts"][key]
        data = zf.read(a["path"])
        assert len(data) == a["bytes"] and hashlib.sha256(data).hexdigest() == a["sha256"], key
    sm = json.loads(zf.read("vesting.uplc.map"))
    assert sm["version"] == 3 and sm["sources"] == ["vesting.cabol"]
    assert sm["sourcesContent"][0] == zf.read("vesting.cabol").decode()
    assert sm["mappings"].count(";") == zf.read("vesting.uplc").decode().count("\\n")
with zipfile.ZipFile(sys.argv[2]) as zf:
    assert zf.testzip() is None
    assert zf.read("a.txt") == b"hello"
print("verify_zip expectations OK")
`;
  const out = execFileSync("python3", ["-I", "-c", script, zipPath, soloPath], { encoding: "utf8" });
  assert.ok(out.includes("verify_zip expectations OK"), out);
});

// --- Hardening: bounded zip import -------------------------------------------

test("hardening: zipStore refuses traversal entry names on export", () => {
  assert.throws(() => zipStore([{ name: "../evil.cabol", data: enc.encode("x") }]), /bundle import/);
  assert.throws(() => zipStore([{ name: "/etc/passwd", data: enc.encode("x") }]), /bundle import/);
  assert.throws(() => zipStore([{ name: "C:\\evil.cabol", data: enc.encode("x") }]), /bundle import/);
  assert.equal(validateBundleEntryName("./vesting.cabol"), "vesting.cabol");
});

test("hardening: parseBundleZip round-trips an exported bundle and rejects bad manifests", async () => {
  const source = CANON_VESTING_SOURCES.cabol;
  const u = uplcFor({ lang: "cabol", template: "vesting", source, mode: "checked" });
  const bundle = await bundleZipFor({
    name: "vesting.cabol", lang: "cabol", template: "vesting", source,
    uplcText: u.text, provenance: u.provenance, deployable: u.deployable, reference: u.reference,
    metrics: { flat: 266, cpu: 6027446, mem: 25856, fee: 13894, estimate: false, basis: "measured" },
    mode: "checked", breakpoints: [], cursor: { line: 1, col: 1 }, pristine: true, scenario: "V1",
  });
  const parsed = await parseBundleZip(bundle.zip);
  assert.equal(parsed.manifest.format, "cabol-artifact-bundle/1");
  assert.equal(parsed.entries.length, 4);
  assert.throws(() => validateBundleManifest({ format: "cabol-artifact-bundle/1" }), /invalid manifest/);
  const tampered = JSON.parse(JSON.stringify(parsed.manifest));
  tampered.compiler.plutusVersion = "v2";
  assert.throws(() => validateBundleManifest(tampered), /invalid manifest/);
});
