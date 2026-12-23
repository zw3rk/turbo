// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
//
// JS tool host (TURBO_UI_ADAPTATIONS §5): compile / run / eval / check /
// cost / test / export for the CABOL family. Phase B (live): when the
// unified CABOL browser engine (`cabol_browser_worker.bc.js`, see
// cabol_engine_bridge.js) is reachable, tools run through it — real
// .uplc + .uplc.map via FS and real Flat/CPU/Mem (estimate=0). When it
// is absent, the Phase A prototype model applies unchanged — wave4e
// measured numbers for pristine buffers, the sha256-verified reference
// UPLC for the seeded vesting workload, and clearly labelled
// deterministic estimates otherwise. Nothing in C changes; results go
// back through _turbo_c_tool_result either way.

import { sourceMap, slugOf, hash53, feeScore, bundleZipFor, downloadBlob } from "./cabol_bundle.js";
import { readBreakpointsFromC } from "./cabol_workspace.js";
import { CabolEngineBridge } from "./cabol_engine_bridge.js";

export { CabolEngineBridge, createCabolEngineBridge, defaultWorkerUrl, sanitizeWorkerUrl } from "./cabol_engine_bridge.js";
export { isSafeSameOriginRelativeUrl, assertSafeSameOriginRelativeUrl, escapeHtml, parseTurboOpenUrl } from "./security.js";

export const TOOL_LANGS = {
  cabol: { cli: "cabol", ext: ".cabol", edition: "TurboCABOL" },
  pascard: { cli: "pascard", ext: ".pascard", edition: "TurboPasCard" },
  adabasic: { cli: "adabasic", ext: ".abas", edition: "TurboAdaBasic" },
  cardalog: { cli: "cardalog", ext: ".clog", edition: "TurboCardaLog" },
  karda: { cli: "karda", ext: ".karda", edition: "TurboKarda" },
  uplc: { cli: "uplcc", ext: ".upc", edition: "TurboUplC" },
  cardaql: { cli: "cardaql", ext: ".upql", edition: "TurboCardaQL" },
  spada: { cli: "spada", ext: ".ada", edition: "TurboSPADA" },
  forthano: { cli: "forthano", ext: ".4th", edition: "TurboForthano" },
  lamada: { cli: "lamada", ext: ".lama", edition: "TurboLamAda" },
  linada: { cli: "linada", ext: ".lina", edition: "TurboLinAda" },
  adatalk: { cli: "adatalk", ext: ".atalk", edition: "TurboAdaTalk" },
  objuplc: { cli: "objuplc", ext: ".m", edition: "TurboObjUplC", color: "#ff4d6d" },
};
const EXT2LANG = { ".cabol": "cabol", ".pascard": "pascard", ".abas": "adabasic", ".clog": "cardalog", ".karda": "karda", ".upc": "uplc", ".upql": "cardaql", ".ada": "spada", ".4th": "forthano", ".lama": "lamada", ".lina": "linada", ".atalk": "adatalk", ".m": "objuplc" };
const TEMPLATES = ["vesting", "escrow", "minting", "treasury_split", "auction"];
const SCENARIO = { vesting: "V1-after-deadline-signed", escrow: "E1-release", minting: "M1-mint-one", treasury_split: "T1-release-accept", auction: "A1-first-bid" };
const WAVE4E = {"auction":{"adabasic":{"O3":{"cpu":21459944,"fee":68635,"flat":1412,"mem":81376},"O3-unchecked":{"cpu":20264669,"fee":57120,"flat":1167,"mem":70145}},"cabol":{"O3":{"cpu":31930669,"fee":79929,"flat":1608,"mem":114573},"O3-unchecked":{"cpu":29193803,"fee":68291,"flat":1373,"mem":95489}},"cardalog":{"O3":{"cpu":23311507,"fee":66393,"flat":1346,"mem":90542},"O3-unchecked":{"cpu":21679960,"fee":56336,"flat":1139,"mem":76139}},"karda":{"O3":{"cpu":23279043,"fee":70898,"flat":1448,"mem":90872},"O3-unchecked":{"cpu":21583496,"fee":59845,"flat":1219,"mem":76069}},"pascard":{"O3":{"cpu":21752529,"fee":70194,"flat":1446,"mem":82107},"O3-unchecked":{"cpu":20547274,"fee":57500,"flat":1174,"mem":71036}}},"escrow":{"adabasic":{"O3":{"cpu":7340275,"fee":18064,"flat":346,"mem":35465},"O3-unchecked":{"cpu":6653272,"fee":15240,"flat":293,"mem":27803}},"cabol":{"O3":{"cpu":8843476,"fee":19049,"flat":365,"mem":36176},"O3-unchecked":{"cpu":8206241,"fee":16122,"flat":307,"mem":30472}},"cardalog":{"O3":{"cpu":7693532,"fee":19869,"flat":385,"mem":36568},"O3-unchecked":{"cpu":7230529,"fee":15778,"flat":301,"mem":30306}},"karda":{"O3":{"cpu":7228275,"fee":18103,"flat":348,"mem":34765},"O3-unchecked":{"cpu":6909272,"fee":15175,"flat":289,"mem":29403}},"pascard":{"O3":{"cpu":7276275,"fee":18080,"flat":347,"mem":35065},"O3-unchecked":{"cpu":7492313,"fee":14738,"flat":282,"mem":26439}}},"minting":{"adabasic":{"O3":{"cpu":5976087,"fee":16761,"flat":325,"mem":30603},"O3-unchecked":{"cpu":6426419,"fee":11745,"flat":227,"mem":19370}},"cabol":{"O3":{"cpu":6606835,"fee":16068,"flat":313,"mem":26963},"O3-unchecked":{"cpu":7412684,"fee":12053,"flat":232,"mem":19667}},"cardalog":{"O3":{"cpu":6751384,"fee":17777,"flat":341,"mem":35046},"O3-unchecked":{"cpu":8139089,"fee":12887,"flat":245,"mem":23302}},"karda":{"O3":{"cpu":6703384,"fee":17624,"flat":338,"mem":34746},"O3-unchecked":{"cpu":8107089,"fee":11994,"flat":225,"mem":23102}},"pascard":{"O3":{"cpu":5944087,"fee":16483,"flat":319,"mem":30403},"O3-unchecked":{"cpu":6426419,"fee":11613,"flat":224,"mem":19370}}},"vesting":{"adabasic":{"O3":{"cpu":4597493,"fee":13030,"flat":252,"mem":24867},"O3-unchecked":{"cpu":4524907,"fee":9688,"flat":184,"mem":18880}},"cabol":{"O3":{"cpu":6027446,"fee":13894,"flat":266,"mem":25856},"O3-unchecked":{"cpu":5560090,"fee":9705,"flat":183,"mem":18648}},"cardalog":{"O3":{"cpu":4597493,"fee":13030,"flat":252,"mem":24867},"O3-unchecked":{"cpu":4524907,"fee":9688,"flat":184,"mem":18880}},"karda":{"O3":{"cpu":4597493,"fee":13030,"flat":252,"mem":24867},"O3-unchecked":{"cpu":4524907,"fee":9688,"flat":184,"mem":18880}},"pascard":{"O3":{"cpu":4597493,"fee":13030,"flat":252,"mem":24867},"O3-unchecked":{"cpu":5459948,"fee":9447,"flat":178,"mem":18116}}}}
const REF_UPLC = {"adabasic":{"path":"comparison/v3-bench/out/adabasic-vesting.uplc","sha256":"71495901936962cafc02da4e2c103cdf5898217191d3c33898aa4d2d00d46de7","text":"(program 1.1.0 [(lam f_sndPair_87\n  (lam cir_ctx_0\n    (case [f_sndPair_87 [(builtin unConstrData) cir_ctx_0]] (lam cir_hd_111_3\n      (lam cir_tl_112_4\n        (case cir_tl_112_4 (lam cir_hd_113_5\n          (lam cir_tl_114_6\n            (case cir_tl_114_6 (lam cir_hd_115_7\n              (lam cir_tl_116_8\n                (case [(force (builtin dropList)) (con integer 7) [f_sndPair_87 [(builtin unConstrData) cir_hd_111_3]]] (lam cir_tx_7_12\n                  (lam cir_txtl_101_13\n                    (case cir_txtl_101_13 (lam cir_tx_8_14\n                      (lam cir_txtl_102_15\n                        (case [f_sndPair_87 [(builtin unConstrData) cir_tx_7_12]] (lam cir_hd_69_18\n                          (lam cir_tl_70_19\n                            (case cir_tl_70_19 (lam cir_hd_71_20\n                              (lam cir_tl_72_21\n                                (case (case [f_sndPair_87 [(builtin unConstrData) cir_hd_69_18]] (lam cir_hd_77_71\n                                  (lam cir_tl_78_72\n                                    (case cir_tl_78_72 (lam cir_hd_79_73\n                                      (lam cir_tl_80_74\n                                        [(lam cir_pair_82_75\n                                          (case [(builtin unConstrData) cir_hd_77_71] (lam pv11_pair_a_85\n                                            (lam pv11_pair_b_86\n                                              (case pv11_pair_a_85 (constr 0 (con bool False) (con integer 0)) (case pv11_pair_b_86 (lam cir_hd_93_81\n                                                (lam cir_tl_94_82\n                                                  (constr 0 (con bool True) [(builtin addInteger) [(builtin unIData) cir_hd_93_81] (case [(force (force (builtin fstPair))) cir_pair_82_75] (con integer 1) (con integer 0))])))) (constr 0 (con bool False) (con integer 0)))))))\n                                          [(builtin unConstrData) cir_hd_79_73]])))))) (lam cir_lo_fin_22\n                                  (lam cir_lo_23\n                                    [(lam cir_lst_63_24\n                                      (case [f_sndPair_87 [(builtin unConstrData) cir_hd_115_7]] (lam cir_hd_53_27\n                                        (lam cir_tl_54_28\n                                          (case cir_tl_54_28 (lam cir_hd_55_29\n                                            (lam cir_tl_56_30\n                                              (case [f_sndPair_87 [(builtin unConstrData) cir_hd_55_29]] (lam cir_hd_61_33\n                                                (lam cir_tl_62_34\n                                                  (case [f_sndPair_87 [(builtin unConstrData) cir_hd_61_33]] (lam cir_hd_10_37\n                                                    (lam cir_tl_11_38\n                                                      (case cir_tl_11_38 (lam cir_hd_12_39\n                                                        (lam cir_tl_13_40\n                                                          [(lam cir_bs_22_46\n                                                            [(lam rec_88\n                                                              [rec_88 rec_88])\n                                                              (lam cir_self_25_52\n                                                                (lam cir_sigs_26_53\n                                                                  (case cir_sigs_26_53 (lam cir_signer_27_54\n                                                                    (lam cir_tl_28_55\n                                                                      (case [(builtin equalsByteString) [(builtin unBData) cir_signer_27_54] cir_bs_22_46] [cir_self_25_52 cir_self_25_52 cir_tl_28_55] [(lam cir_n_43_59\n                                                                        (case cir_lo_fin_22 (error) (case [(builtin lessThanInteger) cir_n_43_59 cir_lo_23] (error) (con unit ()))))\n                                                                        [(builtin unIData) cir_hd_12_39]]))) (error))))\n                                                              cir_lst_63_24])\n                                                            [(builtin unBData) cir_hd_10_37]]))))))))))))))))\n                                      [(builtin unListData) cir_tx_8_14]]))))))))))))))))))))))))))\n  (force (force (builtin sndPair)))])"},"cabol":{"path":"comparison/v3-bench/out/cabol-vesting.uplc","sha256":"704cbb70c544c0599dacb34fb19979a4c2bf655da945df24aed9c1719ccf9baa","text":"(program 1.1.0 [(lam f_sndPair_79\n  (lam cir_ctx_0\n    (case [f_sndPair_79 [(builtin unConstrData) cir_ctx_0]] (lam cir_hd_119_3\n      (lam cir_tl_120_4\n        (case cir_tl_120_4 (lam cir_hd_121_5\n          (lam cir_tl_122_6\n            (case cir_tl_122_6 (lam cir_hd_123_7\n              (lam cir_tl_124_8\n                (case [(force (builtin dropList)) (con integer 7) [f_sndPair_79 [(builtin unConstrData) cir_hd_119_3]]] (lam cir_tx_7_12\n                  (lam cir_txtl_109_13\n                    (case cir_txtl_109_13 (lam cir_tx_8_14\n                      (lam cir_txtl_110_15\n                        (case [f_sndPair_79 [(builtin unConstrData) cir_tx_7_12]] (lam cir_hd_77_18\n                          (lam cir_tl_78_19\n                            (case cir_tl_78_19 (lam cir_hd_79_20\n                              (lam cir_tl_80_21\n                                (case (case [f_sndPair_79 [(builtin unConstrData) cir_hd_77_18]] (lam cir_hd_85_63\n                                  (lam cir_tl_86_64\n                                    (case cir_tl_86_64 (lam cir_hd_87_65\n                                      (lam cir_tl_88_66\n                                        [(lam cir_pair_90_67\n                                          (case [(builtin unConstrData) cir_hd_85_63] (lam pv11_pair_a_77\n                                            (lam pv11_pair_b_78\n                                              (case pv11_pair_a_77 (constr 0 (con bool False) (con integer 0)) (case pv11_pair_b_78 (lam cir_hd_101_73\n                                                (lam cir_tl_102_74\n                                                  (constr 0 (con bool True) [(builtin addInteger) [(builtin unIData) cir_hd_101_73] (case [(force (force (builtin fstPair))) cir_pair_90_67] (con integer 1) (con integer 0))])))) (constr 0 (con bool False) (con integer 0)))))))\n                                          [(builtin unConstrData) cir_hd_87_65]])))))) (lam cir_lo_fin_22\n                                  (lam cir_lo_23\n                                    [(lam cir_lst_71_24\n                                      (case [f_sndPair_79 [(builtin unConstrData) cir_hd_123_7]] (lam cir_hd_61_27\n                                        (lam cir_tl_62_28\n                                          (case cir_tl_62_28 (lam cir_hd_63_29\n                                            (lam cir_tl_64_30\n                                              (case [f_sndPair_79 [(builtin unConstrData) cir_hd_63_29]] (lam cir_hd_69_33\n                                                (lam cir_tl_70_34\n                                                  (case [f_sndPair_79 [(builtin unConstrData) cir_hd_69_33]] (lam cir_hd_10_37\n                                                    (lam cir_tl_11_38\n                                                      (case cir_tl_11_38 (lam cir_hd_12_39\n                                                        (lam cir_tl_13_40\n                                                          [(lam cir_bs_22_47\n                                                            [(lam rec_80\n                                                              [rec_80 rec_80])\n                                                              (lam cir_self_32_55\n                                                                (lam cir_lxs_33_56\n                                                                  (case cir_lxs_33_56 (lam cir_hd_34_57\n                                                                    (lam cir_tl_35_58\n                                                                      (case [(builtin equalsData) cir_hd_34_57 cir_hd_10_37] [cir_self_32_55 cir_self_32_55 cir_tl_35_58] [(lam cir_n_49_42\n                                                                        (case cir_lo_fin_22 (error) (case [(builtin lessThanInteger) cir_n_49_42 cir_lo_23] (error) (con unit ()))))\n                                                                        [(builtin unIData) cir_hd_12_39]]))) (error))))\n                                                              cir_lst_71_24])\n                                                            [(builtin unBData) cir_hd_10_37]]))))))))))))))))\n                                      [(builtin unListData) cir_tx_8_14]]))))))))))))))))))))))))))\n  (force (force (builtin sndPair)))])"},"cardalog":{"path":"comparison/v3-bench/out/cardalog-vesting.uplc","sha256":"4ef076dec3ade4afbea5e29b1e6d8814f9ceae8a7eee24d6d36b2764bf7fa0e0","text":"(program 1.1.0 [(lam f_sndPair_85\n  (lam cir_ctx_0\n    (case [f_sndPair_85 [(builtin unConstrData) cir_ctx_0]] (lam cir_hd_113_3\n      (lam cir_tl_114_4\n        (case cir_tl_114_4 (lam cir_hd_115_5\n          (lam cir_tl_116_6\n            (case cir_tl_116_6 (lam cir_hd_117_7\n              (lam cir_tl_118_8\n                (case [(force (builtin dropList)) (con integer 7) [f_sndPair_85 [(builtin unConstrData) cir_hd_113_3]]] (lam cir_tx_7_12\n                  (lam cir_txtl_103_13\n                    (case cir_txtl_103_13 (lam cir_tx_8_14\n                      (lam cir_txtl_104_15\n                        (case [f_sndPair_85 [(builtin unConstrData) cir_tx_7_12]] (lam cir_hd_71_18\n                          (lam cir_tl_72_19\n                            (case cir_tl_72_19 (lam cir_hd_73_20\n                              (lam cir_tl_74_21\n                                (case (case [f_sndPair_85 [(builtin unConstrData) cir_hd_71_18]] (lam cir_hd_79_69\n                                  (lam cir_tl_80_70\n                                    (case cir_tl_80_70 (lam cir_hd_81_71\n                                      (lam cir_tl_82_72\n                                        [(lam cir_pair_84_73\n                                          (case [(builtin unConstrData) cir_hd_79_69] (lam pv11_pair_a_83\n                                            (lam pv11_pair_b_84\n                                              (case pv11_pair_a_83 (constr 0 (con bool False) (con integer 0)) (case pv11_pair_b_84 (lam cir_hd_95_79\n                                                (lam cir_tl_96_80\n                                                  (constr 0 (con bool True) [(builtin addInteger) [(builtin unIData) cir_hd_95_79] (case [(force (force (builtin fstPair))) cir_pair_84_73] (con integer 1) (con integer 0))])))) (constr 0 (con bool False) (con integer 0)))))))\n                                          [(builtin unConstrData) cir_hd_81_71]])))))) (lam cir_lo_fin_22\n                                  (lam cir_lo_23\n                                    [(lam cir_lst_65_24\n                                      (case [f_sndPair_85 [(builtin unConstrData) cir_hd_117_7]] (lam cir_hd_55_27\n                                        (lam cir_tl_56_28\n                                          (case cir_tl_56_28 (lam cir_hd_57_29\n                                            (lam cir_tl_58_30\n                                              (case [f_sndPair_85 [(builtin unConstrData) cir_hd_57_29]] (lam cir_hd_63_33\n                                                (lam cir_tl_64_34\n                                                  (case [f_sndPair_85 [(builtin unConstrData) cir_hd_63_33]] (lam cir_hd_10_37\n                                                    (lam cir_tl_11_38\n                                                      (case cir_tl_11_38 (lam cir_hd_12_39\n                                                        (lam cir_tl_13_40\n                                                          [(lam cir_bs_18_41\n                                                            [(lam cir_n_25_42\n                                                              [(lam rec_86\n                                                                [rec_86 rec_86])\n                                                                (lam cir_self_33_52\n                                                                  (lam cir_sigs_34_53\n                                                                    (case cir_sigs_34_53 (lam cir_signer_35_54\n                                                                      (lam cir_tl_36_55\n                                                                        (case [(builtin equalsByteString) [(builtin unBData) cir_signer_35_54] cir_bs_18_41] [cir_self_33_52 cir_self_33_52 cir_tl_36_55] (case cir_lo_fin_22 (error) (case [(builtin lessThanInteger) cir_n_25_42 cir_lo_23] (error) (con unit ())))))) (error))))\n                                                                cir_lst_65_24])\n                                                              [(builtin unIData) cir_hd_12_39]])\n                                                            [(builtin unBData) cir_hd_10_37]]))))))))))))))))\n                                      [(builtin unListData) cir_tx_8_14]]))))))))))))))))))))))))))\n  (force (force (builtin sndPair)))])\n"},"karda":{"path":"comparison/v3-bench/out/karda-vesting.uplc","sha256":"1aae9100345be4a3401d4499b5896c0179d358784d475bd3f7db2426e5fa31a0","text":"(program 1.1.0 [(lam f_sndPair_93\n  (lam cir_ctx_0\n    (case [f_sndPair_93 [(builtin unConstrData) cir_ctx_0]] (lam cir_hd_113_3\n      (lam cir_tl_114_4\n        (case cir_tl_114_4 (lam cir_hd_115_5\n          (lam cir_tl_116_6\n            (case cir_tl_116_6 (lam cir_hd_117_7\n              (lam cir_tl_118_8\n                (case [(force (builtin dropList)) (con integer 7) [f_sndPair_93 [(builtin unConstrData) cir_hd_113_3]]] (lam cir_tx_7_12\n                  (lam cir_txtl_103_13\n                    (case cir_txtl_103_13 (lam cir_tx_8_14\n                      (lam cir_txtl_104_15\n                        (case [f_sndPair_93 [(builtin unConstrData) cir_tx_7_12]] (lam cir_hd_71_18\n                          (lam cir_tl_72_19\n                            (case cir_tl_72_19 (lam cir_hd_73_20\n                              (lam cir_tl_74_21\n                                (case (case [f_sndPair_93 [(builtin unConstrData) cir_hd_71_18]] (lam cir_hd_79_77\n                                  (lam cir_tl_80_78\n                                    (case cir_tl_80_78 (lam cir_hd_81_79\n                                      (lam cir_tl_82_80\n                                        [(lam cir_pair_84_81\n                                          (case [(builtin unConstrData) cir_hd_79_77] (lam pv11_pair_a_91\n                                            (lam pv11_pair_b_92\n                                              (case pv11_pair_a_91 (constr 0 (con bool False) (con integer 0)) (case pv11_pair_b_92 (lam cir_hd_95_87\n                                                (lam cir_tl_96_88\n                                                  (constr 0 (con bool True) [(builtin addInteger) [(builtin unIData) cir_hd_95_87] (case [(force (force (builtin fstPair))) cir_pair_84_81] (con integer 1) (con integer 0))])))) (constr 0 (con bool False) (con integer 0)))))))\n                                          [(builtin unConstrData) cir_hd_81_79]])))))) (lam cir_lo_fin_22\n                                  (lam cir_lo_23\n                                    [(lam cir_lst_65_24\n                                      (case [f_sndPair_93 [(builtin unConstrData) cir_hd_117_7]] (lam cir_hd_55_27\n                                        (lam cir_tl_56_28\n                                          (case cir_tl_56_28 (lam cir_hd_57_29\n                                            (lam cir_tl_58_30\n                                              (case [f_sndPair_93 [(builtin unConstrData) cir_hd_57_29]] (lam cir_hd_63_33\n                                                (lam cir_tl_64_34\n                                                  (case [f_sndPair_93 [(builtin unConstrData) cir_hd_63_33]] (lam cir_hd_10_37\n                                                    (lam cir_tl_11_38\n                                                      (case cir_tl_11_38 (lam cir_hd_12_39\n                                                        (lam cir_tl_13_40\n                                                          [(lam cir_bs_25_41\n                                                            [(lam rec_94\n                                                              [rec_94 rec_94])\n                                                              (lam cir_self_30_54\n                                                                (lam cir_sigs_31_55\n                                                                  (case cir_sigs_31_55 (lam cir_signer_32_56\n                                                                    (lam cir_tl_33_57\n                                                                      (case [(builtin equalsByteString) [(builtin unBData) cir_signer_32_56] cir_bs_25_41] [cir_self_30_54 cir_self_30_54 cir_tl_33_57] [(lam cir_n_45_63\n                                                                        (case cir_lo_fin_22 (error) (case [(builtin lessThanInteger) cir_n_45_63 cir_lo_23] (error) (con unit ()))))\n                                                                        [(builtin unIData) cir_hd_12_39]]))) (error))))\n                                                              cir_lst_65_24])\n                                                            [(builtin unBData) cir_hd_10_37]]))))))))))))))))\n                                      [(builtin unListData) cir_tx_8_14]]))))))))))))))))))))))))))\n  (force (force (builtin sndPair)))])\n"},"pascard":{"path":"comparison/v3-bench/out/pascard-vesting.uplc","sha256":"90480b939f2530ebba8f9d233aaddb2445f009a4d0e75ca7fc697d66971ae61e","text":"(program 1.1.0 [(lam f_sndPair_85\n  (lam cir_ctx_0\n    (case [f_sndPair_85 [(builtin unConstrData) cir_ctx_0]] (lam cir_hd_102_3\n      (lam cir_tl_103_4\n        (case cir_tl_103_4 (lam cir_hd_104_5\n          (lam cir_tl_105_6\n            (case cir_tl_105_6 (lam cir_hd_106_7\n              (lam cir_tl_107_8\n                (case [(force (builtin dropList)) (con integer 7) [f_sndPair_85 [(builtin unConstrData) cir_hd_102_3]]] (lam cir_tx_7_12\n                  (lam cir_txtl_92_13\n                    (case cir_txtl_92_13 (lam cir_tx_8_14\n                      (lam cir_txtl_93_15\n                        (case [f_sndPair_85 [(builtin unConstrData) cir_tx_7_12]] (lam cir_hd_60_18\n                          (lam cir_tl_61_19\n                            (case cir_tl_61_19 (lam cir_hd_62_20\n                              (lam cir_tl_63_21\n                                (case (case [f_sndPair_85 [(builtin unConstrData) cir_hd_60_18]] (lam cir_hd_68_69\n                                  (lam cir_tl_69_70\n                                    (case cir_tl_69_70 (lam cir_hd_70_71\n                                      (lam cir_tl_71_72\n                                        [(lam cir_pair_73_73\n                                          (case [(builtin unConstrData) cir_hd_68_69] (lam pv11_pair_a_83\n                                            (lam pv11_pair_b_84\n                                              (case pv11_pair_a_83 (constr 0 (con bool False) (con integer 0)) (case pv11_pair_b_84 (lam cir_hd_84_79\n                                                (lam cir_tl_85_80\n                                                  (constr 0 (con bool True) [(builtin addInteger) [(builtin unIData) cir_hd_84_79] (case [(force (force (builtin fstPair))) cir_pair_73_73] (con integer 1) (con integer 0))])))) (constr 0 (con bool False) (con integer 0)))))))\n                                          [(builtin unConstrData) cir_hd_70_71]])))))) (lam cir_lo_fin_22\n                                  (lam cir_lo_23\n                                    [(lam cir_lst_54_24\n                                      (case [f_sndPair_85 [(builtin unConstrData) cir_hd_106_7]] (lam cir_hd_44_27\n                                        (lam cir_tl_45_28\n                                          (case cir_tl_45_28 (lam cir_hd_46_29\n                                            (lam cir_tl_47_30\n                                              (case [f_sndPair_85 [(builtin unConstrData) cir_hd_46_29]] (lam cir_hd_52_33\n                                                (lam cir_tl_53_34\n                                                  (case [f_sndPair_85 [(builtin unConstrData) cir_hd_52_33]] (lam cir_hd_10_37\n                                                    (lam cir_tl_11_38\n                                                      (case cir_tl_11_38 (lam cir_hd_12_39\n                                                        (lam cir_tl_13_40\n                                                          [(lam rec_86\n                                                            [rec_86 rec_86])\n                                                            (lam cir_self_18_51\n                                                              (lam cir_sigs_19_52\n                                                                (case cir_sigs_19_52 (lam cir_signer_20_53\n                                                                  (lam cir_tl_21_54\n                                                                    (case [(builtin equalsData) cir_signer_20_53 cir_hd_10_37] [cir_self_18_51 cir_self_18_51 cir_tl_21_54] [(lam cir_n_34_57\n                                                                      (case cir_lo_fin_22 (error) (case [(builtin lessThanInteger) cir_n_34_57 cir_lo_23] (error) (con unit ()))))\n                                                                      [(builtin unIData) cir_hd_12_39]]))) (error))))\n                                                            cir_lst_54_24]))))))))))))))))\n                                      [(builtin unListData) cir_tx_8_14]]))))))))))))))))))))))))))\n  (force (force (builtin sndPair)))])\n"}}
// Real pinned-pluc shootout rows (cabol.dev SHOOTOUT) for editions with
// no wave4e rows. SPADA/Forthano/LamAda/LinAda/AdaTalk/Obj-uplC auction + treasury_split rows measured checked -O3 pinned pluc (13x5 shootout)
// yet and fall back to honest live-engine estimates for unmeasured workloads.
export const SHOOTOUT_METRICS = {
  uplc: {
    vesting: { ...{ flat: 252, cpu: 5752064, mem: 24331, fee: 13083 }, unchecked: { flat: 197, cpu: 6026661, mem: 20476, fee: 10460 } },
    escrow: { ...{ flat: 369, cpu: 8865881, mem: 37394, fee: 19297 }, unchecked: { flat: 311, cpu: 8402878, mem: 31132, fee: 16350 } },
    minting: { ...{ flat: 311, cpu: 6509397, mem: 27762, fee: 16019 }, unchecked: { flat: 284, cpu: 8583985, mem: 25362, fee: 14842 } },
    auction: { ...{ flat: 2119, cpu: 26706559, mem: 108476, fee: 101685 }, unchecked: { flat: 1813, cpu: 24863561, mem: 95076, fee: 87315 } },
    treasury_split: { ...{ flat: 502, cpu: 10716290, mem: 45652, fee: 25759 }, unchecked: { flat: 416, cpu: 10823846, mem: 40697, fee: 21697 } },
  },
  cardaql: {
    vesting: { ...{ flat: 310, cpu: 5886451, mem: 30601, fee: 16094 }, unchecked: { flat: 199, cpu: 6011845, mem: 20850, fee: 10568 } },
    escrow: { ...{ flat: 409, cpu: 8641478, mem: 41897, fee: 21301 }, unchecked: { flat: 306, cpu: 8424455, mem: 32171, fee: 16192 } },
    minting: { ...{ flat: 314, cpu: 6373290, mem: 32160, fee: 16395 }, unchecked: { flat: 258, cpu: 8674466, mem: 26770, fee: 13786 } },
    auction: { ...{ flat: 1854, cpu: 29484190, mem: 115318, fee: 90620 }, unchecked: { flat: 1536, cpu: 30358106, mem: 100001, fee: 75807 } },
    treasury_split: { ...{ flat: 595, cpu: 9237185, mem: 42868, fee: 29583 }, unchecked: { flat: 427, cpu: 8862267, mem: 33010, fee: 21596 } },
  },
  spada: {
    vesting: { ...{ flat: 261, cpu: 4791527, mem: 25700, fee: 13576 }, unchecked: { flat: 184, cpu: 4524907, mem: 18880, fee: 9688 } },
    escrow: { ...{ flat: 419, cpu: 9246735, mem: 39965, fee: 21673 }, unchecked: { flat: 317, cpu: 8006053, mem: 30940, fee: 16574 } },
    minting: { ...{ flat: 344, cpu: 5966546, mem: 31500, fee: 17648 }, unchecked: { flat: 279, cpu: 7120878, mem: 24667, fee: 14477 } },
    auction: { ...{ flat: 4947, cpu: 35787405, mem: 147302, fee: 229012 }, unchecked: { flat: 2473, cpu: 32557992, mem: 124203, fee: 118590 } },
    treasury_split: { ...{ flat: 1382, cpu: 23085543, mem: 98581, fee: 68425 }, unchecked: { flat: 546, cpu: 10311971, mem: 39435, fee: 27307 } },
  },
  forthano: {
    vesting: { ...{ flat: 259, cpu: 5552676, mem: 24135, fee: 13453 }, unchecked: { flat: 203, cpu: 4524907, mem: 18880, fee: 10524 } },
    escrow: { ...{ flat: 399, cpu: 9051181, mem: 38436, fee: 20690 }, unchecked: { flat: 305, cpu: 7245272, mem: 31503, fee: 16024 } },
    minting: { ...{ flat: 343, cpu: 7103345, mem: 31411, fee: 17681 }, unchecked: { flat: 268, cpu: 7104878, mem: 24567, fee: 13986 } },
    auction: { ...{ flat: 2242, cpu: 34499969, mem: 144286, fee: 109725 }, unchecked: { flat: 1987, cpu: 28753233, mem: 114316, fee: 96361 } },
    treasury_split: { ...{ flat: 606, cpu: 11339192, mem: 48769, fee: 30560 }, unchecked: { flat: 473, cpu: 8749451, mem: 35866, fee: 23776 } },
  },
  lamada: {
    vesting: { ...{ flat: 252, cpu: 4597493, mem: 24867, fee: 13030 }, unchecked: { flat: 184, cpu: 4524907, mem: 18880, fee: 9688 } },
    escrow: { ...{ flat: 390, cpu: 7981437, mem: 38731, fee: 20234 }, unchecked: { flat: 300, cpu: 7197272, mem: 31203, fee: 15783 } },
    minting: { ...{ flat: 327, cpu: 5976979, mem: 31111, fee: 16878 }, unchecked: { flat: 222, cpu: 6256878, mem: 19267, fee: 11507 } },
    auction: { ...{ flat: 1956, cpu: 32180063, mem: 144739, fee: 97000 }, unchecked: { flat: 1692, cpu: 31451273, mem: 120407, fee: 83927 } },
    treasury_split: { ...{ flat: 577, cpu: 10633866, mem: 50698, fee: 29344 }, unchecked: { flat: 413, cpu: 9114783, mem: 37930, fee: 21282 } },
  },
  linada: {
    vesting: { ...{ flat: 252, cpu: 4597493, mem: 24867, fee: 13030 }, unchecked: { flat: 178, cpu: 5459948, mem: 18116, fee: 9447 } },
    escrow: { ...{ flat: 387, cpu: 7923949, mem: 38567, fee: 20089 }, unchecked: { flat: 288, cpu: 8036313, mem: 29839, fee: 15237 } },
    minting: { ...{ flat: 510, cpu: 8168600, mem: 42771, fee: 25761 }, unchecked: { flat: 407, cpu: 10205554, mem: 34928, fee: 20923 } },
    auction: { ...{ flat: 1938, cpu: 27961531, mem: 103381, fee: 93517 }, unchecked: { flat: 1469, cpu: 25134396, mem: 83992, fee: 71559 } },
    treasury_split: { ...{ flat: 590, cpu: 8727656, mem: 40838, fee: 29210 }, unchecked: { flat: 397, cpu: 8194451, mem: 29476, fee: 20024 } },
  },
  adatalk: {
    vesting: { ...{ flat: 261, cpu: 4799926, mem: 25678, fee: 13576 }, unchecked: { flat: 191, cpu: 5816090, mem: 20248, fee: 10168 } },
    escrow: { ...{ flat: 399, cpu: 8109437, mem: 39531, fee: 20686 }, unchecked: { flat: 288, cpu: 8036313, mem: 29839, fee: 15237 } },
    minting: { ...{ flat: 466, cpu: 6438019, mem: 33364, fee: 23157 }, unchecked: { flat: 299, cpu: 6385669, mem: 19362, fee: 14998 } },
    auction: { ...{ flat: 1826, cpu: 24915424, mem: 109057, fee: 88697 }, unchecked: { flat: 1447, cpu: 18613605, mem: 80790, fee: 69936 } },
    treasury_split: { ...{ flat: 598, cpu: 10716634, mem: 50902, fee: 30286 }, unchecked: { flat: 420, cpu: 10348564, mem: 38104, fee: 21689 } },
  },
  objuplc: {
    vesting: { ...{ flat: 252, cpu: 4597493, mem: 24867, fee: 13030 }, unchecked: { flat: 178, cpu: 5459948, mem: 18116, fee: 9447 } },
    escrow: { ...{ flat: 387, cpu: 7923949, mem: 38567, fee: 20089 }, unchecked: { flat: 288, cpu: 8036313, mem: 29839, fee: 15237 } },
    minting: { ...{ flat: 287, cpu: 5210281, mem: 27488, fee: 14854 }, unchecked: { flat: 237, cpu: 6656003, mem: 22066, fee: 12357 } },
    treasury_split: { ...{ flat: 574, cpu: 9103330, mem: 42640, fee: 28637 }, unchecked: { flat: 376, cpu: 8194451, mem: 29476, fee: 19100 } },
    auction: { ...{ flat: 1918, cpu: 23187473, mem: 88659, fee: 91443 }, unchecked: { flat: 1466, cpu: 19404620, mem: 65244, fee: 69932 } },
  },
};
const CANON_VESTING = {"adabasic":"' Vesting (v3-bench workload).\n' Datum Constr 0 [Beneficiary, Deadline]; any redeemer.\n' Accept iff the beneficiary signed and the validity lower bound is finite\n' and strictly after the deadline.\nCONTRACT Vesting\nTARGET Cardano.PlutusV3\n\nTYPE VestingDatum CONSTR 0\n  Beneficiary AS PaymentKeyHash\n  Deadline    AS PosixTime\nEND TYPE\n\nVALIDATOR SpendVesting SPENDING CONTEXT Ctx\n  DIM Datum AS VestingDatum = Ctx.Datum\n\n  REQUIRE Datum.Beneficiary IN Ctx.Signers\n  REQUIRE VALIDITY_STARTS_AFTER(Ctx.Validity, Datum.Deadline)\n  ACCEPT\nEND VALIDATOR\nEND CONTRACT\n","cabol":"       IDENTIFICATION DIVISION.\n       CONTRACT-ID. V3-BENCH-VESTING.\n       AUTHOR. \"V3-BENCH\".\n       DATE-WRITTEN. \"2026-12-07\".\n       SCRIPT-PURPOSE. SPENDING.\n      *\n      * Vesting: datum Constr 0 [beneficiary pkh28, deadline int].\n      * Accept iff the beneficiary signed and the validity lower\n      * bound is finite and strictly greater than the deadline.\n      *\n       ENVIRONMENT DIVISION.\n       CONFIGURATION SECTION.\n       COMPILER-TARGET. CARDANO-UPLC-V3.\n      *\n       DATA DIVISION.\n       LINKAGE SECTION.\n       01 SCRIPT-CONTEXT.\n       05 SCRIPT-TRANSACTION.\n          10 FILLER PIC X(1).\n      *\n       05 VESTING-REDEEMER.\n          10 FILLER           PIC X(1).\n       05 SCRIPT-INFO.\n\n       10 VESTING-DATUM.\n          15 BENEFICIARY      PIC X(28).\n          15 DEADLINE         PIC S9(18) COMP-5.\n      *\n       PROCEDURE DIVISION.\n       VALIDATE-VESTING.\n           VALIDATE SIGNATURE OF BENEFICIARY.\n           VALIDATE TIME-RANGE IS AFTER DEADLINE.\n           ACCEPT.\n\n       END CONTRACT V3-BENCH-VESTING.\n","cardalog":"% Vesting (spending): the beneficiary must have signed and the validity\n% range must start strictly after the datum's deadline.\n:- module(vesting, [spend/1]).\n:- use_module(cardano_plutus_v3).\n\n:- data vesting_datum/2 = [vesting(pkh, posix_time) -> constr(0)].\n\n:- mode(spend(in), semidet).\nspend(script_context(Tx, _Redeemer, spending_script(_OwnRef, just(RawDatum)))) :-\n    decode_data(RawDatum, vesting(Beneficiary, Deadline)),\n    tx_signed_by(Tx, Beneficiary),\n    validity_starts_after(Tx, Deadline).\n","karda":"/ Vesting (spending): the beneficiary must have signed and the validity\n/ range must start strictly after the datum's deadline.\nimports:`PlutusV3;\n\nVesting: PlutusV3.constr[0; `beneficiary`deadline ! (`pkh;`int)];\n\nhasSig: {[tx;who] (tx.sigs ? who) < #tx.sigs};\n\nclaim: {[tx;d;r;own] hasSig[tx;d.beneficiary] & tx.valid.from > d.deadline};\n\nvalidator: PlutusV3.spending[Vesting; `data; claim];\nPlutusV3.export[`validator; validator];\n","pascard":"{ Vesting (v3-bench workload).\n  Datum Constr 0 [Beneficiary : pkh28, Deadline : int]; any redeemer.\n  Accept iff the beneficiary signed and the validity lower bound is finite\n  and strictly after the deadline. }\nprogram Vesting;\nuses PlutusV3;\nplutus v3;\n\ntype\n  TVestingDatum = record [constr 0]\n    Beneficiary : TPubKeyHash;\n    Deadline    : TPosixTime;\n  end;\n\nparams Ctx: TScriptContext;\n\nvar\n  Spend : TSpendingScript;\n  Datum : TVestingDatum;\n\nbegin\n  Spend := Ctx.ScriptInfo as TSpendingScript;\n  Datum := Spend.Datum as TVestingDatum;\n\n  require(SignedBy(Ctx.TxInfo, Datum.Beneficiary));\n  require(StartsAfter(Ctx.TxInfo.Validity, Datum.Deadline));\n  accept\nend.\n"}
Object.assign(CANON_VESTING, {
  uplc: `#pragma target cardano-uplc-v3

/* Shootout ABI: Constr 0 [beneficiary, deadline]. */
typedef struct {
    pkh_t beneficiary;
    plutus_int_t deadline;
} VestingDatum;

static bool signed_by(const ScriptContext *ctx, pkh_t who) {
    return plutus_signed_by(ctx, who);
}

[[plutus::validator(spending)]]
bool vesting(const ScriptContext *ctx, const VestingDatum *d, data_t redeemer) {
    /* This workload requires strictly after, including open-bound handling. */
    return signed_by(ctx, d->beneficiary)
        && plutus_starts_after(ctx, d->deadline);
}
`,
  cardaql: `-- v3-bench ABI: Constr 0 [beneficiary, deadline]. The lower fence is strict.
TARGET CARDANO_UPLC_V3;
CREATE TYPE VestingDatum AS (beneficiary BYTES(28), deadline INT);
CREATE VALIDATOR Vesting (SPENDING) DATUM d VestingDatum AS
  ASSERT beneficiary_signed:
    EXISTS (SELECT 1 FROM tx_signatories s WHERE s.pkh = d.beneficiary);
  ASSERT deadline_passed: VALIDITY_STARTS_AT_OR_AFTER(d.deadline + 1);
`,
});
Object.assign(CANON_VESTING, {
  spada: "-- Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n-- any redeemer. Accept iff beneficiary signed and validity starts\n-- strictly after the deadline.\npackage Vesting is\n   type Vesting_Datum is record\n      Beneficiary : Pub_Key_Hash;\n      Deadline    : Posix_Time;\n   end record with Plutus_Tag => 0;\n\n   function Validate (Datum : in Vesting_Datum; Redeemer : in Opaque_Data)\n     return Boolean\n     with Pre             => (Datum.Deadline > 0),\n          Post            => (if Validate'Result then Signed_By (Datum.Beneficiary) and then Starts_After (Datum.Deadline) else True),\n          Global          => (Input => (Tx_Signatories, Tx_Validity_Range)),\n          Depends         => (Validate'Result => (Datum, Tx_Signatories, Tx_Validity_Range), null => Redeemer),\n          Validator_Entry => (Purpose => Spending);\nend Vesting;\n\npackage body Vesting is\n   function Validate (Datum : in Vesting_Datum; Redeemer : in Opaque_Data)\n     return Boolean is\n   begin\n      if not Signed_By (Datum.Beneficiary) then\n         return False;\n      end if;\n      return Starts_After (Datum.Deadline);\n   end Validate;\nend Vesting;\n",
});
Object.assign(CANON_VESTING, {
  forthano: "\\ Vesting: shootout ABI exact. Accept iff beneficiary signed AND\n\\ validity starts strictly after deadline. Redeemer: any (dropped).\nRECORD VESTING-DATUM 0 BENEFICIARY:PKH DEADLINE:POSIX END\n\n: VALIDATE ( vesting-datum data -- bool )\n  DROP\n  DUP >BENEFICIARY SIGNED-BY?\n  SWAP >DEADLINE STARTS-AFTER?\n  AND ;\nENTRY SPENDING VALIDATE\n",
  lamada: ";; Vesting: beneficiary signed and validity starts strictly after the\n;; deadline. Datum Constr 0 [Beneficiary, Deadline]; any redeemer.\n(module vesting\n  (define-record vesting-datum 0\n    (beneficiary pkh) (deadline posix-time))\n\n  ;; Hygienic helper macro: the template binder can never capture, and\n  ;; the injected require! cannot be captured by a use-site `require!`.\n  (define-syntax-rule (require-signed-by who)\n    (require! (signed-by? who) \"signatory missing\"))\n\n  (define-validator vesting spending\n    ((datum vesting-datum) (redeemer data))\n    (require-signed-by (vesting-datum-beneficiary datum))\n    (starts-after? (vesting-datum-deadline datum))))\n",
  linada: "// Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n// any redeemer. The OwnInput must be discharged on every path:\n// strictly after deadline authorizes the spend (authorize_spend\n// itself scans the signatories, so no duplicate fold here), anything\n// else explicitly rejects while consuming the handle.\n// @test vesting\nvalidator Vesting {\n  datum record VestingDatum @0 {\n    beneficiary: Pkh,\n    deadline: PosixTime\n  }\n  redeemer opaque OpaqueRedeemer;\n  invariant beneficiary_authorized(beneficiary: Pkh) -> Bool {\n    return tx.signed_by(beneficiary);\n  }\n  spending validate(own: OwnInput, datum: VestingDatum, redeemer: OpaqueRedeemer) -> Bool {\n    if tx.starts_strictly_after(datum.deadline) {\n      authorize_spend(own, datum.beneficiary);\n      return true;\n    } else {\n      reject(own, \"vesting conditions not met\");\n    }\n  }\n}\n",
  adatalk: "\"Vesting: beneficiary signed and validity starts strictly after deadline.\nDatum ABI (SPADA shootout parity): Constr 0 [Beneficiary Pkh, Deadline PosixTime].\nAny redeemer (opaque). @test vesting accept/reject vectors in test/adatalk.\"\nValidator subclass: Vesting [\n    datum VestingDatum tag: 0 [\n        beneficiary : Pkh.\n        deadline : PosixTime.\n    ]\n\n    redeemer VestingRedeemer opaque.\n\n    validate: datum redeeming: redeemer [\n        \"Answer true iff signed by beneficiary and range starts strictly after deadline.\"\n        | tx |\n        tx := self txInfo.\n        ^ (tx signatories includes: datum beneficiary)\n            and: [ tx validityRange startsStrictlyAfter: datum deadline ]\n    ]\n]\n",
  objuplc: "// Obj-uplC: Vesting: shootout ABI exact. Datum Constr 0 [beneficiary, deadline];\n// any redeemer. Strictly after deadline, the beneficiary must sign.\n@record VestingDatum { Pkh beneficiary; PosixTime deadline; }\n@opaque OpaqueRedeemer;\n@validator(spending) Vesting\n@implementation Vesting\n- (Bool)validate:(VestingDatum)datum redeeming:(OpaqueRedeemer)redeemer {\n  TxInfo tx = [self txInfo];\n  if ([tx validityStartsAfter:datum.deadline]) {\n    require([tx isSignedBy:datum.beneficiary]);\n    return true;\n  }\n  return false;\n}\n@end\n",
});
export const CANON_VESTING_SOURCES = CANON_VESTING;
export const SAMPLE_SOURCES = {
  uplc: {
    vesting: CANON_VESTING.uplc,
    escrow: `#pragma target cardano-uplc-v3

typedef struct {
    pkh_t buyer;
    pkh_t seller;
    plutus_int_t price;
} EscrowDatum;

[[plutus::validator(spending)]]
bool escrow(const ScriptContext *ctx, const EscrowDatum *d, data_t redeemer) {
    return plutus_signed_by(ctx, d->buyer) &&
           plutus_pays_pkh(ctx, d->seller, d->price);
}
`,
    minting: `#pragma target cardano-uplc-v3

[[plutus::validator(minting)]]
bool minting(const ScriptContext *ctx, data_t redeemer) {
    return plutus_signed_by(ctx, ctx->tx.signatories.items[0]);
}
`,
    auction: `#pragma target cardano-uplc-v3

typedef struct {
    pkh_t seller;
    plutus_int_t reserve;
} AuctionDatum;

static plutus_int_t paid_lovelace(const ScriptContext *ctx, pkh_t who) {
    plutus_int_t total = 0;
    for (size_t i = 0; i < ctx->tx.outputs.len; i++) {
        data_t output = ctx->tx.outputs.items[i];
        if (plutus_pays_pkh(output, who)) {
            total += plutus_output_lovelace(output);
        }
    }
    return total;
}

[[plutus::validator(spending)]]
bool auction(const ScriptContext *ctx, const AuctionDatum *d, data_t redeemer) {
    return plutus_starts_at_or_after(ctx, d->reserve) &&
           paid_lovelace(ctx, d->seller) >= d->reserve;
}
`,
    uplcrane: `#pragma target uplcrane-v1

extern "raylib" void InitWindow(int32_t w, int32_t h, const char *title);
extern "raylib" bool WindowShouldClose(void);
extern "raylib" void BeginDrawing(void);
extern "raylib" void EndDrawing(void);
extern "raylib" void CloseWindow(void);

int main(void) {
    InitWindow(640, 480, "uplC on uplcrane");
    if (!WindowShouldClose()) {
        BeginDrawing();
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
`,
  },
  cardaql: {
    vesting: CANON_VESTING.cardaql,
    escrow: `TARGET CARDANO_UPLC_V3;

CREATE TYPE EscrowDatum AS (
    buyer BYTES(28),
    seller BYTES(28),
    price INT
);

CREATE VALIDATOR Escrow (SPENDING)
  DATUM d EscrowDatum
AS
  ASSERT buyer_signed_and_seller_paid:
    EXISTS (
      SELECT 1
      FROM tx_signatories s
      WHERE s.pkh = d.buyer
    )
    AND EXISTS (
      SELECT 1
      FROM tx_outputs o
      WHERE PAYS_PKH(o, d.seller)
        AND o.lovelace >= d.price
    );
`,
    minting: `TARGET CARDANO_UPLC_V3;

CREATE VALIDATOR MintingPolicy (MINTING)
AS
  ASSERT signed_by_minter:
    EXISTS (
      SELECT 1
      FROM tx_signatories s
      WHERE s.pkh IN (SELECT pkh FROM tx_signatories)
    );
`,
    auction: `TARGET CARDANO_UPLC_V3;

CREATE TYPE AuctionDatum AS (
    seller BYTES(28),
    reserve INT
);

CREATE VALIDATOR Auction (SPENDING)
  DATUM d AuctionDatum
AS
  ASSERT reserve_met_after_deadline:
    VALIDITY_STARTS_AT_OR_AFTER(d.reserve)
    AND EXISTS (
      SELECT 1
      FROM tx_outputs o
      WHERE PAYS_PKH(o, d.seller)
        AND o.lovelace >= d.reserve
    );
`,
    sell_nft: `TARGET CARDANO_UPLC_V3;

CREATE TYPE SaleDatum AS (
    seller BYTES(28),
    buyer BYTES(28),
    price INT,
    nft_policy BYTES(28),
    nft_name BYTES
);

CREATE VALIDATOR SellNft (SPENDING)
  DATUM d SaleDatum
AS
  ASSERT seller_paid_for_this_utxo:
    EXISTS (
      SELECT 1
      FROM tx_outputs o
      WHERE PAYS_PKH(o, d.seller)
        AND o.lovelace >= d.price
        AND HAS_DATUM_HASH(o, blake2b_256(serialise_data(own_input.output_ref)))
    );

  ASSERT nft_delivered_to_buyer:
    EXISTS (
      SELECT 1
      FROM tx_outputs o
      JOIN tx_output_assets a ON a.output_idx = o.idx
      WHERE PAYS_PKH(o, d.buyer)
        AND a.policy_id = d.nft_policy
        AND a.asset_name = d.nft_name
        AND a.qty >= 1
    );

  ASSERT no_double_satisfaction:
    (SELECT COUNT(*)
     FROM tx_inputs i
     WHERE i.script_hash IS NOT NULL
       AND i.script_hash = own_input.script_hash) = 1;

  BLASTER INVARIANT unique_payment_per_utxo:
    COALESCE((SELECT SUM(o.lovelace)
              FROM tx_outputs o
              WHERE PAYS_PKH(o, d.seller)), 0) >= d.price;
`,
  },
  spada: {
    vesting: "-- Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n-- any redeemer. Accept iff beneficiary signed and validity starts\n-- strictly after the deadline.\npackage Vesting is\n   type Vesting_Datum is record\n      Beneficiary : Pub_Key_Hash;\n      Deadline    : Posix_Time;\n   end record with Plutus_Tag => 0;\n\n   function Validate (Datum : in Vesting_Datum; Redeemer : in Opaque_Data)\n     return Boolean\n     with Pre             => (Datum.Deadline > 0),\n          Post            => (if Validate'Result then Signed_By (Datum.Beneficiary) and then Starts_After (Datum.Deadline) else True),\n          Global          => (Input => (Tx_Signatories, Tx_Validity_Range)),\n          Depends         => (Validate'Result => (Datum, Tx_Signatories, Tx_Validity_Range), null => Redeemer),\n          Validator_Entry => (Purpose => Spending);\nend Vesting;\n\npackage body Vesting is\n   function Validate (Datum : in Vesting_Datum; Redeemer : in Opaque_Data)\n     return Boolean is\n   begin\n      if not Signed_By (Datum.Beneficiary) then\n         return False;\n      end if;\n      return Starts_After (Datum.Deadline);\n   end Validate;\nend Vesting;\n",
    escrow: "-- Escrow: shootout ABI exact. Datum Constr 0 [Buyer, Seller, Price];\n-- Release = Constr 0 [], Refund = Constr 1 [].\npackage Escrow is\n   type Escrow_Datum is record\n      Buyer  : Pub_Key_Hash;\n      Seller : Pub_Key_Hash;\n      Price  : Lovelace;\n   end record with Plutus_Tag => 0;\n\n   type Escrow_Action is (Release, Refund);\n\n   for Escrow_Action use (Release => 0, Refund => 1);\n\n   function Validate (Datum : in Escrow_Datum; Redeemer : in Escrow_Action)\n     return Boolean\n     with Pre             => (Datum.Price > 0),\n          Post            => (if Validate'Result then Signed_By (Datum.Buyer) or else Signed_By (Datum.Seller) else True),\n          Global          => (Input => (Tx_Signatories, Tx_Outputs)),\n          Depends         => (Validate'Result => (Datum, Redeemer, Tx_Signatories, Tx_Outputs)),\n          Validator_Entry => (Purpose => Spending);\nend Escrow;\n\npackage body Escrow is\n   function Validate (Datum : in Escrow_Datum; Redeemer : in Escrow_Action)\n     return Boolean is\n   begin\n      case Redeemer is\n         when Release =>\n            return Signed_By (Datum.Buyer) and then Paid_To (Datum.Seller) >= Datum.Price;\n         when Refund =>\n            return Signed_By (Datum.Seller) and then Paid_To (Datum.Buyer) >= Datum.Price;\n      end case;\n      return False;\n   end Validate;\nend Escrow;\n",
    minting: "-- Minting policy: owner signed, exactly one token minted under the\n-- own policy, quantity 1, token name \"TKN\" (Hex 544b4e).\npackage Mint_Policy is\n   Owner : constant Pub_Key_Hash :=\n     Hex (\"0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a\");\n\n   function Validate (Redeemer : in Opaque_Data) return Boolean\n     with Global          => (Input => (Tx_Signatories, Tx_Mint, Own_Policy)),\n          Depends         => (Validate'Result => (Tx_Signatories, Tx_Mint, Own_Policy), null => Redeemer),\n          Validator_Entry => (Purpose => Minting);\nend Mint_Policy;\n\npackage body Mint_Policy is\n   function Validate (Redeemer : in Opaque_Data) return Boolean is\n      Count : Integer := 0;\n      Qty   : Integer := 0;\n   begin\n      if not Signed_By (Owner) then\n         return False;\n      end if;\n      for M of Tx_Mint loop\n         if M.Policy = Own_Policy then\n            Count := Count + 1;\n            if M.Token = Hex (\"544b4e\") then\n               Qty := M.Quantity;\n            end if;\n         end if;\n      end loop;\n      return Count = 1 and then Qty = 1;\n   end Validate;\nend Mint_Policy;\n",
  },
  forthano: {
    vesting: "\\ Vesting: shootout ABI exact. Accept iff beneficiary signed AND\n\\ validity starts strictly after deadline. Redeemer: any (dropped).\nRECORD VESTING-DATUM 0 BENEFICIARY:PKH DEADLINE:POSIX END\n\n: VALIDATE ( vesting-datum data -- bool )\n  DROP\n  DUP >BENEFICIARY SIGNED-BY?\n  SWAP >DEADLINE STARTS-AFTER?\n  AND ;\nENTRY SPENDING VALIDATE\n",
    escrow: "\\ Escrow: shootout ABI exact. Datum Constr 0 [Buyer, Seller, Price];\n\\ Release = Constr 0 [], Refund = Constr 1 [].\nRECORD ESCROW-DATUM 0 BUYER:PKH SELLER:PKH PRICE:LOV END\nENUM ESCROW-ACTION RELEASE:0 REFUND:1 END\n\n: VALIDATE ( escrow-datum escrow-action -- bool )\n  CASE\n    RELEASE OF\n      DUP >SELLER PAID-TO OVER >PRICE >=\n      SWAP >BUYER SIGNED-BY? AND\n    ENDOF\n    REFUND OF\n      DUP >BUYER PAID-TO OVER >PRICE >=\n      SWAP >SELLER SIGNED-BY? AND\n    ENDOF\n  ENDCASE ;\nENTRY SPENDING VALIDATE\nINVARIANT RELEASE-PAYS-SELLER ;\n",
    minting: "\\ Minting policy: owner signed, exactly one token minted under the\n\\ own policy, quantity 1, token name \"TKN\" (Hex 544b4e). The owner is\n\\ a SUB-PARAM-1 script parameter (supply via --params sidecar).\nPARAM OWNER PKH\n\n: VALIDATE ( data -- bool )\n  DROP\n  OWNER SIGNED-BY?\n  0 0\n  FOLD-TX-MINT\n    ELEM >POLICY OWN-POLICY =\n    IF\n      SWAP 1 + SWAP\n      ELEM >TOKEN 0x544b4e =\n      IF DROP ELEM >QUANTITY THEN\n    THEN\n  ENDFOLD\n  1 = SWAP 1 = AND AND ;\nENTRY MINTING VALIDATE\n",
  },
  lamada: {
    vesting: ";; Vesting: beneficiary signed and validity starts strictly after the\n;; deadline. Datum Constr 0 [Beneficiary, Deadline]; any redeemer.\n(module vesting\n  (define-record vesting-datum 0\n    (beneficiary pkh) (deadline posix-time))\n\n  ;; Hygienic helper macro: the template binder can never capture, and\n  ;; the injected require! cannot be captured by a use-site `require!`.\n  (define-syntax-rule (require-signed-by who)\n    (require! (signed-by? who) \"signatory missing\"))\n\n  (define-validator vesting spending\n    ((datum vesting-datum) (redeemer data))\n    (require-signed-by (vesting-datum-beneficiary datum))\n    (starts-after? (vesting-datum-deadline datum))))\n",
    escrow: ";; Escrow: shootout ABI exact. Datum Constr 0 [Buyer, Seller, Price];\n;; Release = Constr 0 [], Refund = Constr 1 [].\n(module escrow\n  (define-record escrow-datum 0\n    (buyer pkh) (seller pkh) (price lovelace))\n  (define-variant escrow-action\n    (release 0)\n    (refund 1))\n\n  (define-validator escrow spending\n    ((datum escrow-datum) (redeemer escrow-action))\n    (match redeemer\n      ((release)\n       (and (signed-by? (escrow-datum-buyer datum))\n            (>= (paid-to (escrow-datum-seller datum))\n                (escrow-datum-price datum))))\n      ((refund)\n       (and (signed-by? (escrow-datum-seller datum))\n            (>= (paid-to (escrow-datum-buyer datum))\n                (escrow-datum-price datum)))))))\n",
    minting: ";; Minting policy: owner signed, exactly one token minted under the\n;; own policy, quantity 1, token name \"TKN\" (Hex 544b4e). Single fused\n;; fold-mint over TxMintFlattened.\n(module mint-policy\n  (define-param owner pkh)\n  (define-record mint-acc 0 (count int) (qty int))\n\n  (define-validator mint-policy minting ((redeemer data))\n    (and (signed-by? owner)\n         (let ((res\n                 (fold-mint\n                   (lambda (m acc)\n                     (if (= (mint-entry-policy m) (own-policy))\n                         (make-mint-acc\n                           (+ (mint-acc-count acc) 1)\n                           (if (bytes=? (mint-entry-token m) 0x544b4e)\n                               (mint-entry-quantity m)\n                               (mint-acc-qty acc)))\n                         acc))\n                   (make-mint-acc 0 0))))\n           (and (= (mint-acc-count res) 1)\n                (= (mint-acc-qty res) 1))))))\n",
  },
  linada: {
    vesting: "// Vesting: shootout ABI exact. Datum Constr 0 [Beneficiary, Deadline];\n// any redeemer. The OwnInput must be discharged on every path:\n// strictly after deadline authorizes the spend (authorize_spend\n// itself scans the signatories, so no duplicate fold here), anything\n// else explicitly rejects while consuming the handle.\n// @test vesting\nvalidator Vesting {\n  datum record VestingDatum @0 {\n    beneficiary: Pkh,\n    deadline: PosixTime\n  }\n  redeemer opaque OpaqueRedeemer;\n  invariant beneficiary_authorized(beneficiary: Pkh) -> Bool {\n    return tx.signed_by(beneficiary);\n  }\n  spending validate(own: OwnInput, datum: VestingDatum, redeemer: OpaqueRedeemer) -> Bool {\n    if tx.starts_strictly_after(datum.deadline) {\n      authorize_spend(own, datum.beneficiary);\n      return true;\n    } else {\n      reject(own, \"vesting conditions not met\");\n    }\n  }\n}\n",
    escrow: "// Escrow: shootout ABI exact. Datum Constr 0 [Buyer, Seller, Price];\n// Release = Constr 0 [] signed by Buyer paying Seller >= Price\n// (summed across split outputs); Refund = Constr 1 [] signed by\n// Seller paying Buyer >= Price. No deadline.\nvalidator Escrow {\n  datum record EscrowDatum @0 {\n    buyer: Pkh,\n    seller: Pkh,\n    price: Lovelace\n  }\n  redeemer variant Action {\n    Release @0,\n    Refund @1\n  }\n  spending validate(own: OwnInput, datum: EscrowDatum, redeemer: Action) -> Bool {\n    match redeemer {\n      Release => {\n        require(tx.signed_by(datum.buyer));\n        settle_lovelace(own, datum.seller, datum.price);\n        return true;\n      }\n      Refund => {\n        require(tx.signed_by(datum.seller));\n        settle_lovelace(own, datum.buyer, datum.price);\n        return true;\n      }\n    }\n  }\n}\n",
    minting: "// Minting policy: the MintAuth capability must be consumed exactly\n// once. Mint: owner signed, exactly one token (\"LINA\") minted under\n// the own policy, quantity in 1..supply_cap (PARAM sidecar). Burn:\n// the exact \"LINA\" quantity is burned (negative) and every entry\n// under the own policy is negative (count >= 1).\nvalidator MintPolicy {\n  params { owner: Pkh, supply_cap: Int }\n  redeemer variant MintAction {\n    Mint @0 (qty: Int),\n    Burn @1 (qty: Int)\n  }\n  minting policy(auth: MintAuth, redeemer: MintAction) -> Bool {\n    match redeemer {\n      Mint(qty) => {\n        require(tx.signed_by(owner));\n        require(qty <= supply_cap);\n        mint_single_token(auth, \"LINA\", qty);\n        return true;\n      }\n      Burn(qty) => {\n        require(qty < 0);\n        require(tx.minted_qty(tx.own_policy(), \"LINA\") == qty);\n        burn_only(auth);\n        return true;\n      }\n    }\n  }\n}\n",
  },
  adatalk: {
    vesting: "\"Vesting: beneficiary signed and validity starts strictly after deadline.\nDatum ABI (SPADA shootout parity): Constr 0 [Beneficiary Pkh, Deadline PosixTime].\nAny redeemer (opaque). @test vesting accept/reject vectors in test/adatalk.\"\nValidator subclass: Vesting [\n    datum VestingDatum tag: 0 [\n        beneficiary : Pkh.\n        deadline : PosixTime.\n    ]\n\n    redeemer VestingRedeemer opaque.\n\n    validate: datum redeeming: redeemer [\n        \"Answer true iff signed by beneficiary and range starts strictly after deadline.\"\n        | tx |\n        tx := self txInfo.\n        ^ (tx signatories includes: datum beneficiary)\n            and: [ tx validityRange startsStrictlyAfter: datum deadline ]\n    ]\n]\n",
    escrow: "\"Escrow: shootout ABI exact. Datum Constr 0 [Buyer Pkh, Seller Pkh, Price Lovelace];\nRelease Constr 0 [], Refund Constr 1 []. Release: buyer signed, pays seller >= price\n(summed across outputs). Refund: seller signed, pays buyer >= price. No deadline.\"\nValidator subclass: Escrow [\n    datum EscrowDatum tag: 0 [\n        buyer : Pkh.\n        seller : Pkh.\n        price : Lovelace.\n    ]\n\n    redeemer EscrowAction [\n        Release tag: 0.\n        Refund tag: 1.\n    ]\n\n    validate: datum redeeming: redeemer [\n        | tx |\n        tx := self txInfo.\n        ^ redeemer caseOf: {\n            #Release -> [\n                tx checkSigner: datum buyer;\n                   checkPaidTo: datum seller atLeast: datum price ].\n            #Refund -> [\n                tx checkSigner: datum seller;\n                   checkPaidTo: datum buyer atLeast: datum price ] }\n    ]\n]\n",
    minting: "\"Minting policy (SUB-PARAM-1 sidecar params owner/tokenName):\nMint: owner signed, exactly one entry under ownPolicy, token == tokenName,\ntotal minted quantity == 1. Burn: at least one own-policy entry and every\nown-policy entry strictly negative. Cross-policy entries are ignored\n(filtered by e policy = self ownPolicy). Redeemer ABI: Mint Constr 0 [],\nBurn Constr 1 [] (shootout Constr 0 [] parity for the mint arm).\nEach arm folds mintFlattened exactly once, carrying a small state:\nMint acc 0 = no own entry yet, 1 = exactly one own entry seen and it is\ntokenName with qty 1, 2 = spoiled; Burn acc 0 = no own entry yet,\n1 = own entries seen, all negative, 2 = spoiled.\"\nValidator subclass: MintPolicy [\n    params [\n        owner : Pkh.\n        tokenName : AssetName.\n    ]\n\n    redeemer MintAction [\n        Mint tag: 0.\n        Burn tag: 1.\n    ]\n\n    policy: redeemer [\n        | tx pol |\n        tx := self txInfo.\n        pol := self ownPolicy.\n        ^ redeemer caseOf: {\n            #Mint -> [\n                ((tx checkSigner: owner)\n                    and: [ ((tx mintFlattened inject: 0 into: [ :acc :e |\n                        (e policy = pol)\n                            ifTrue: [ ((acc = 0)\n                                ifTrue: [ ((e token = tokenName)\n                                    ifTrue: [ ((e qty = 1) ifTrue: [ 1 ] ifFalse: [ 2 ]) ]\n                                    ifFalse: [ 2 ]) ]\n                                ifFalse: [ 2 ]) ]\n                            ifFalse: [ acc ] ])) = 1 ]) ].\n            #Burn -> [\n                ((tx checkSigner: owner)\n                    and: [ ((tx mintFlattened inject: 0 into: [ :acc :e |\n                        (e policy = pol)\n                            ifTrue: [ ((e qty < 0)\n                                ifTrue: [ ((acc = 2) ifTrue: [ 2 ] ifFalse: [ 1 ]) ]\n                                ifFalse: [ 2 ]) ]\n                            ifFalse: [ acc ] ])) = 1 ]) ] }\n    ]\n]\n",
  },
  objuplc: {
    vesting: "// Obj-uplC: Vesting: shootout ABI exact. Datum Constr 0 [beneficiary, deadline];\n// any redeemer. Strictly after deadline, the beneficiary must sign.\n@record VestingDatum { Pkh beneficiary; PosixTime deadline; }\n@opaque OpaqueRedeemer;\n@validator(spending) Vesting\n@implementation Vesting\n- (Bool)validate:(VestingDatum)datum redeeming:(OpaqueRedeemer)redeemer {\n  TxInfo tx = [self txInfo];\n  if ([tx validityStartsAfter:datum.deadline]) {\n    require([tx isSignedBy:datum.beneficiary]);\n    return true;\n  }\n  return false;\n}\n@end\n",
    escrow: "// Obj-uplC: Escrow: shootout ABI exact. Datum Constr 0 [buyer, seller, price];\n// Release @0 signed by buyer paying seller >= price; Refund @1 signed\n// by seller paying buyer >= price.\n@record EscrowDatum { Pkh buyer; Pkh seller; Lovelace price; }\n@variant EscrowAction { Release = 0, Refund = 1 }\n@validator(spending) Escrow\n@implementation Escrow\n- (Bool)validate:(EscrowDatum)datum redeeming:(EscrowAction)redeemer {\n  TxInfo tx = [self txInfo];\n  switch (redeemer) {\n    case @Release:\n      require([tx isSignedBy:datum.buyer]);\n      require([tx paidLovelaceTo:datum.seller] >= datum.price);\n      return true;\n    case @Refund:\n      require([tx isSignedBy:datum.seller]);\n      require([tx paidLovelaceTo:datum.buyer] >= datum.price);\n      return true;\n  }\n}\n@end\n",
    minting: "// Obj-uplC: Minting policy (Obj-uplC shootout ABI): the owner (PARAM sidecar)\n// signed, exactly one token minted under the own policy, quantity 1,\n// token name \"TKN\" (544b4e) — the shared SPADA shootout vectors\n// (10/10). One shared fold over [tx mintFlattened] decodes each\n// MintEntry once at loop-body entry and carries a single scalar\n// state (0 = no own-policy entry yet, 1 = exactly one own-policy\n// \"TKN\" entry of quantity 1 seen, 2 = spoiled).\n@params { Pkh owner; }\n@opaque MintRedeemer;\n@validator(minting) MintPolicy\n@implementation MintPolicy\n- (Bool)policy:(MintRedeemer)redeemer {\n  TxInfo tx = [self txInfo];\n  PolicyId ownPol = [self ownPolicy];\n  require([tx isSignedBy:owner]);\n  Int state = 0;\n  for (MintEntry e in [tx mintFlattened]) {\n    if ([e policy] == ownPol) {\n      if (state == 0 && [e token] == \"TKN\" && [e qty] == 1) {\n        state = 1;\n      } else {\n        state = 2;\n      }\n    }\n  }\n  require(state == 1);\n  return true;\n}\n@end\n",
    treasury_split: "// Obj-uplC: Treasury split: Release deducts a basis-points fee (runtime\n// 0..10000 Bps ingress guard on the redeemer) and pays the seller the\n// remainder (fee target receives no output on Release); Refund is\n// signed by the fee target strictly after the deadline. The seller\n// signs on BOTH arms.\n@record TreasuryDatum { Lovelace pot; Pkh feeTarget; Pkh seller; }\n@variant TreasuryAction { Release(Bps feeBps) = 0, Refund(PosixTime deadline) = 1 }\n@validator(spending) TreasurySplit\n@implementation TreasurySplit\n- (Bool)validate:(TreasuryDatum)datum redeeming:(TreasuryAction)redeemer {\n  TxInfo tx = [self txInfo];\n  require([tx isSignedBy:datum.seller]);\n  switch (redeemer) {\n    case @Release(Bps feeBps):\n      Lovelace fee = (datum.pot * feeBps) / 10000;\n      require([tx paidLovelaceTo:datum.seller] >= datum.pot - fee);\n      return true;\n    case @Refund(PosixTime deadline):\n      require([tx isSignedBy:datum.feeTarget]);\n      require([tx validityStartsAfter:deadline]);\n      return true;\n  }\n}\n@end\n// @test 'release accepts'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatory = 0x53535353535353535353535353535353535353535353535353535353\n// @set redeemer-tag = 0\n// @set redeemer = 500\n// @set value = ada(950000)\n// @expect accept\n// @end\n// @test 'release underpaid rejects'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatory = 0x53535353535353535353535353535353535353535353535353535353\n// @set redeemer-tag = 0\n// @set redeemer = 500\n// @set value = ada(900000)\n// @expect reject\n// @end\n// @test 'release unsigned rejects'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatory = 0x00000000000000000000000000000000000000000000000000000000\n// @set redeemer-tag = 0\n// @set redeemer = 500\n// @set value = ada(950000)\n// @expect reject\n// @end\n// @test 'refund accepts'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatories = [0x46464646464646464646464646464646464646464646464646464646, 0x53535353535353535353535353535353535353535353535353535353]\n// @set redeemer-tag = 1\n// @set redeemer = 5000\n// @set validity-lower = 5001\n// @expect accept\n// @end\n// @test 'refund too early rejects'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatories = [0x46464646464646464646464646464646464646464646464646464646, 0x53535353535353535353535353535353535353535353535353535353]\n// @set redeemer-tag = 1\n// @set redeemer = 5000\n// @set validity-lower = 5000\n// @expect reject\n// @end\n// @test 'release fee out of range rejects'\n// @set pot = 1000000\n// @set fee-target = 0x46464646464646464646464646464646464646464646464646464646\n// @set seller = 0x53535353535353535353535353535353535353535353535353535353\n// @set signatory = 0x53535353535353535353535353535353535353535353535353535353\n// @set redeemer-tag = 0\n// @set redeemer = 10001\n// @set value = ada(0)\n// @expect reject\n// @end\n",
    auction: "// Obj-uplC: English auction (CU-005 shootout ABI): datum Constr 0 [seller,\n// policy, token, minBid, deadline, top]; top = SomeBid(Bid) @0 /\n// NoBid @1; redeemer PlaceBid(bidder, amount) @0 / CloseAuction @1.\n// PlaceBid continues the state in exactly one funded script output\n// carrying the next datum inline (1-scalar Int fold; expected datum\n// encoded once before the loop).\n@record Bid { Pkh bidder; Lovelace amount; }\n@variant OptBid { SomeBid(Bid current) = 0, NoBid = 1 }\n@record AuctionDatum { Pkh seller; PolicyId policy; AssetName token; Lovelace minBid; PosixTime deadline; OptBid top; }\n@variant AuctionAction { PlaceBid(Pkh bidder, Lovelace amount) = 0, CloseAuction = 1 }\n@validator(spending) Auction\n@implementation Auction\n- (Bool)validate:(AuctionDatum)datum redeeming:(AuctionAction)redeemer {\n  TxInfo tx = [self txInfo];\n  switch (redeemer) {\n    case @PlaceBid(Pkh bidder, Lovelace amount):\n      require([tx isSignedBy:bidder]);\n      require([tx validityEndsBefore:datum.deadline]);\n      switch (datum.top) {\n        case @SomeBid(Bid current):\n          require(amount > current.amount);\n          require([tx paidLovelaceTo:current.bidder] >= current.amount);\n        case @NoBid:\n          require(amount >= datum.minBid);\n      }\n      ScriptHash ownHash = [self ownScriptHash];\n      AuctionDatum expected = @AuctionDatum { .seller = datum.seller, .policy = datum.policy, .token = datum.token, .minBid = datum.minBid, .deadline = datum.deadline, .top = @SomeBid(@Bid { .bidder = bidder, .amount = amount }) };\n      Data expectedData = @encode(expected);\n      Int contCount = 0;\n      for (TxOut o in [tx outputs]) {\n        if ([o paysScript:ownHash]) {\n          require([o lovelace] >= amount);\n          require([o assetPolicy:datum.policy token:datum.token] >= 1);\n          require([o inlineDatum] == expectedData);\n          contCount = contCount + 1;\n        }\n      }\n      require(contCount == 1);\n      return true;\n    case @CloseAuction:\n      require([tx validityStartsAtOrAfter:datum.deadline]);\n      switch (datum.top) {\n        case @SomeBid(Bid current):\n          require([tx paidLovelaceTo:datum.seller] >= current.amount);\n          require([tx paidAssetTo:current.bidder policy:datum.policy token:datum.token] >= 1);\n          if ([tx isSignedBy:datum.seller]) {\n            return true;\n          }\n          require([tx isSignedBy:current.bidder]);\n          return true;\n        case @NoBid:\n          require([tx isSignedBy:datum.seller]);\n          require([tx paidAssetTo:datum.seller policy:datum.policy token:datum.token] >= 1);\n          return true;\n      }\n  }\n}\n@end\n",
  },
};
// Escrow/minting samples for the original five editions, plus the
// strict shootout escrow/minting for uplC/CardaQL: synced verbatim
// with cabol.dev CABOL_SNIPPETS so deep links teach the same ABI.
Object.assign(SAMPLE_SOURCES, {
  cabol: { vesting: CANON_VESTING.cabol, escrow: "       IDENTIFICATION DIVISION.\n       CONTRACT-ID. V3-BENCH-ESCROW.\n       AUTHOR. \"V3-BENCH\".\n       DATE-WRITTEN. \"2026-12-07\".\n       SCRIPT-PURPOSE. SPENDING.\n      *\n      * Escrow. Datum Constr 0 [buyer pkh28, seller pkh28, price int].\n      * Redeemer Constr 0 [] (Release) | Constr 1 [] (Refund).\n      *   Release: buyer signed and the outputs paying the seller\n      *            key carry >= price lovelace in total.\n      *   Refund : seller signed and the outputs paying the buyer\n      *            key carry >= price lovelace in total.\n      * Any other redeemer rejects.\n      *\n       ENVIRONMENT DIVISION.\n       CONFIGURATION SECTION.\n       COMPILER-TARGET. CARDANO-UPLC-V3.\n      *\n       DATA DIVISION.\n       WORKING-STORAGE SECTION.\n       01 WS-ESCROW.\n          05 WS-ADA-POL  PIC X(1) VALUE x\"\".\n          05 WS-ADA-NAME PIC X(1) VALUE x\"\".\n          05 WS-PAID     PIC S9(18) USAGE COMP-5 VALUE 0.\n      *\n       LINKAGE SECTION.\n       01 SCRIPT-CONTEXT.\n       05 ESCROW-TRANSACTION.\n          10 FILLER PIC X(1).\n       05 ESCROW-REDEEMER USAGE DATA.\n       05 SCRIPT-INFO.\n\n       10 ESCROW-DATUM.\n          15 BUYER   PIC X(28).\n          15 SELLER  PIC X(28).\n          15 PRICE   PIC S9(18) COMP-5.\n      *\n       PROCEDURE DIVISION.\n       VALIDATE-ESCROW.\n           EVALUATE MATCHING ESCROW-REDEEMER\n              WHEN CONSTR 0 ()\n                 VALIDATE SIGNATURE OF BUYER\n                 CALL \"value-paid-to-pubkey\"\n                      USING SELLER WS-ADA-POL WS-ADA-NAME\n                      RETURNING WS-PAID\n                 IF WS-PAID IS LESS THAN PRICE\n                    REJECT BECAUSE \"seller underpaid\"\n                 END-IF\n              WHEN CONSTR 1 ()\n                 VALIDATE SIGNATURE OF SELLER\n                 CALL \"value-paid-to-pubkey\"\n                      USING BUYER WS-ADA-POL WS-ADA-NAME\n                      RETURNING WS-PAID\n                 IF WS-PAID IS LESS THAN PRICE\n                    REJECT BECAUSE \"buyer underpaid\"\n                 END-IF\n              WHEN OTHER\n                 REJECT BECAUSE \"unknown redeemer\"\n           END-EVALUATE.\n           ACCEPT.\n\n       END CONTRACT V3-BENCH-ESCROW.\n", minting: "       IDENTIFICATION DIVISION.\n       CONTRACT-ID. V3-BENCH-MINTING.\n       AUTHOR. \"V3-BENCH\".\n       DATE-WRITTEN. \"2026-12-07\".\n       MINTING-POLICY-OF \"TO_BE_FILLED_BY_COMPILER\".\n       SCRIPT-PURPOSE. MINTING.\n      *\n      * Owner-gated single-token policy. Accept iff the owner key\n      * (28 bytes of 0x0a) signed and the own policy mints exactly\n      * the one token \"TKN\" with quantity 1 (no other token name\n      * under this policy; foreign policies are not our concern).\n      *\n       ENVIRONMENT DIVISION.\n       CONFIGURATION SECTION.\n       COMPILER-TARGET. CARDANO-UPLC-V3.\n      *\n       DATA DIVISION.\n       WORKING-STORAGE SECTION.\n       01 WS-MINT.\n          05 WS-OWNER PIC X(28) VALUE\n             x\"0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a\".\n          05 WS-NAME  PIC X(3) VALUE \"TKN\".\n          05 WS-COUNT PIC S9(18) USAGE COMP-5 VALUE 0.\n          05 WS-QTY   PIC S9(18) USAGE COMP-5 VALUE 0.\n      *\n       LINKAGE SECTION.\n       01 SCRIPT-CONTEXT.\n       05 MINT-TRANSACTION.\n          10 FILLER PIC X(1).\n       05 MINT-REDEEMER.\n          10 FILLER PIC X(1).\n      *\n       PROCEDURE DIVISION.\n       VALIDATE-MINT.\n           VALIDATE SIGNATURE OF WS-OWNER.\n           CALL \"count-mint-assets-under-policy\"\n                USING CURRENT-POLICY-ID RETURNING WS-COUNT.\n           IF WS-COUNT IS NOT EQUAL TO 1\n              REJECT BECAUSE \"must mint exactly one token name\"\n           END-IF.\n           CALL \"value-of-mint-asset\"\n                USING CURRENT-POLICY-ID WS-NAME RETURNING WS-QTY.\n           IF WS-QTY IS NOT EQUAL TO 1\n              REJECT BECAUSE \"TKN quantity must be 1\"\n           END-IF.\n           ACCEPT.\n\n       END CONTRACT V3-BENCH-MINTING.\n" },
  pascard: { vesting: CANON_VESTING.pascard, escrow: "{ Escrow (v3-bench workload).\n  Datum    Constr 0 [Buyer, Seller : pkh28; Price : int]\n  Redeemer Constr 0 (Release) | Constr 1 (Refund)\n  Release: buyer signed and outputs to the seller key sum to >= Price.\n  Refund : seller signed and outputs to the buyer key sum to >= Price. }\nprogram Escrow;\nuses PlutusV3;\nplutus v3;\n\ntype\n  TEscrowDatum = record [constr 0]\n    Buyer  : TPubKeyHash;\n    Seller : TPubKeyHash;\n    Price  : Lovelace;\n  end;\n\n  TEscrowAction = (\n    Release [constr 0],\n    Refund  [constr 1]\n  );\n\nfunction LovelacePaidTo(const Tx: TTxInfo; const Who: TPubKeyHash): Lovelace;\nvar\n  Out   : TTxOut;\n  Total : Lovelace;\nbegin\n  Total := 0;\n  for Out in Tx.Outputs do\n    if Out.PaymentKey = SomeKey(Who) then\n      Total := Total + Out.Lovelace;\n  LovelacePaidTo := Total\nend;\n\nparams Ctx: TScriptContext;\n\nvar\n  Spend  : TSpendingScript;\n  Datum  : TEscrowDatum;\n  Action : TEscrowAction;\n\nbegin\n  Spend  := Ctx.ScriptInfo as TSpendingScript;\n  Datum  := Spend.Datum as TEscrowDatum;\n  Action := Ctx.Redeemer as TEscrowAction;\n\n  case Action of\n    Release:\n      begin\n        require(SignedBy(Ctx.TxInfo, Datum.Buyer));\n        require(LovelacePaidTo(Ctx.TxInfo, Datum.Seller) >= Datum.Price);\n        accept\n      end;\n\n    Refund:\n      begin\n        require(SignedBy(Ctx.TxInfo, Datum.Seller));\n        require(LovelacePaidTo(Ctx.TxInfo, Datum.Buyer) >= Datum.Price);\n        accept\n      end\n  end\nend.\n", minting: "{ Minting policy (v3-bench workload).\n  The owner key is baked in: Owner = 28 bytes of 0x0a, token name \"TKN\".\n  Redeemer: any.\n  Accept iff Owner signed and the own policy mints exactly one token, TKN, quantity 1:\n  exactly one entry under the own policy, with that name and quantity 1.\n  Entries of other policies are ignored. }\nprogram MintTkn;\nuses PlutusV3;\nplutus v3;\n\nconst\n  Owner: PaymentKeyHash =\n    PaymentKeyHash('0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a');\n\ntype\n  TMint = record\n    Policy   : TPolicyId;\n    Token    : TAssetName;\n    Quantity : Integer;\n  end;\n\nparams Ctx: TScriptContext;\n\nvar\n  Mnt     : TMintingScript;\n  Entry   : TMint;\n  Count   : Integer;\n  Matched : Integer;\n\nbegin\n  Mnt := Ctx.ScriptInfo as TMintingScript;\n  require(SignedBy(Ctx.TxInfo, Owner));\n\n  Count   := 0;\n  Matched := 0;\n  for Entry in Ctx.TxInfo.Mint do\n    if Entry.Policy = Mnt.Policy then\n    begin\n      Count := Count + 1;\n      if (Entry.Token = 'TKN') and (Entry.Quantity = 1) then\n        Matched := Matched + 1\n    end;\n\n  require(Count = 1);\n  require(Matched = 1);\n  accept\nend.\n" },
  adabasic: { vesting: CANON_VESTING.adabasic, escrow: "' Escrow (v3-bench workload).\n' Datum    Constr 0 [Buyer, Seller, Price]\n' Redeemer Constr 0 (Release) | Constr 1 (Refund)\n' Release: buyer signed and outputs to the seller key sum to >= Price.\n' Refund : seller signed and outputs to the buyer key sum to >= Price.\nCONTRACT Escrow\nTARGET Cardano.PlutusV3\n\nTYPE EscrowDatum CONSTR 0\n  Buyer  AS PaymentKeyHash\n  Seller AS PaymentKeyHash\n  Price  AS Lovelace\nEND TYPE\n\nCHOICE EscrowAction\n  CASE Release CONSTR 0\n  CASE Refund  CONSTR 1\nEND CHOICE\n\nFUNCTION LovelacePaidTo(Outputs AS TxOutList, Who AS PaymentKeyHash) AS Lovelace\n  DIM Total AS Lovelace = 0\n  FOR EACH Out IN Outputs\n    IF OUTPUT_PAYS_PKH(Out, Who) THEN\n      Total = Total + Out.Lovelace\n    END IF\n  NEXT Out\n  RETURN Total\nEND FUNCTION\n\nVALIDATOR SpendEscrow SPENDING CONTEXT Ctx\n  DIM Datum  AS EscrowDatum  = Ctx.Datum\n  DIM Action AS EscrowAction = Ctx.Redeemer\n\n  SELECT CASE Action\n    CASE Release\n      REQUIRE Datum.Buyer IN Ctx.Signers\n      REQUIRE LovelacePaidTo(Ctx.Outputs, Datum.Seller) >= Datum.Price\n      ACCEPT\n    CASE Refund\n      REQUIRE Datum.Seller IN Ctx.Signers\n      REQUIRE LovelacePaidTo(Ctx.Outputs, Datum.Buyer) >= Datum.Price\n      ACCEPT\n  END SELECT\nEND VALIDATOR\nEND CONTRACT\n", minting: "' Minting policy (v3-bench workload).\n' The owner key is baked in: Owner = 28 bytes of 0x0a, token name \"TKN\".\n' Redeemer: any.\n' Accept iff Owner signed and the own policy mints exactly one token,\n' TKN, quantity 1: exactly one entry under the own policy, with that name\n' and quantity. Entries of other policies are ignored.\nCONTRACT MintTkn\nTARGET Cardano.PlutusV3\n\nCONST Owner AS PaymentKeyHash = PaymentKeyHash(\"0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a\")\n\nVALIDATOR Main MINTING CONTEXT Ctx\n  DIM Policy AS PolicyId = Ctx.Subject\n  REQUIRE Owner IN Ctx.Signers\n\n  DIM Count   AS Integer = 0\n  DIM Matched AS Integer = 0\n  FOR EACH M IN Ctx.Mint\n    DIM Entry AS MintEntry = M\n    IF Entry.Policy = Policy THEN\n      Count = Count + 1\n      IF (Entry.Token = TextBytes(\"TKN\")) AND (Entry.Quantity = 1) THEN\n        Matched = Matched + 1\n      END IF\n    END IF\n  NEXT M\n  REQUIRE Count = 1\n  REQUIRE Matched = 1\n  ACCEPT\nEND VALIDATOR\nEND CONTRACT\n" },
  cardalog: { vesting: CANON_VESTING.cardalog, escrow: "% Escrow (spending): Release (buyer signs, seller is paid the price) or\n% Refund (seller signs, buyer is paid the price). Payments are sums over\n% every output to the key; the index stays in the generator so identical\n% outputs both contribute.\n:- module(escrow, [spend/1]).\n:- use_module(cardano_plutus_v3).\n\n:- data escrow_datum/3 = [escrow(pkh, pkh, integer) -> constr(0)].\n:- data escrow_action/0 = [release -> constr(0), refund -> constr(1)].\n\n:- mode(spend(in), semidet).\nspend(script_context(Tx, Redeemer, spending_script(_OwnRef, just(RawDatum)))) :-\n    decode_data(RawDatum, Datum),\n    decode_data(Redeemer, Action),\n    settles(Tx, Datum, Action).\n\nsettles(Tx, escrow(Buyer, Seller, Price), release) :-\n    tx_signed_by(Tx, Buyer),\n    lovelace_paid_to(Tx, Seller, Paid),\n    Paid >= Price.\nsettles(Tx, escrow(Buyer, Seller, Price), refund) :-\n    tx_signed_by(Tx, Seller),\n    lovelace_paid_to(Tx, Buyer, Paid),\n    Paid >= Price.\n\nlovelace_paid_to(Tx, Who, Total) :-\n    sum_all(Ada, (tx_output(Tx, _Idx, Out), out_pkh(Out, Who), out_lovelace(Out, Ada)), Total).\n", minting: "% Minting policy: the baked-in owner key must have signed and the own\n% policy must mint exactly one entry: the token \"TKN\" with quantity 1.\n% Entries of other policies are ignored.\n:- module(minting, [mint/1]).\n:- use_module(cardano_plutus_v3).\n\n:- mode(mint(in), semidet).\nmint(script_context(Tx, _Redeemer, minting_script(Policy))) :-\n    tx_signed_by(Tx, pkh('0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a')),\n    count_all(I, (tx_mint(Tx, I, Pol, _, _), Pol = Policy), 1),\n    sum_all(Q, (tx_mint(Tx, _, Pol, Tok, Q), Pol = Policy,\n                Tok = asset_name('544b4e')), 1).\n" },
  karda: { vesting: CANON_VESTING.karda, escrow: "/ Escrow (spending): Release (buyer signs, seller is paid the price) or\n/ Refund (seller signs, buyer is paid the price). Payments are masked sums\n/ over every output to the key.\nimports:`PlutusV3;\n\nEscrow: PlutusV3.constr[0; `buyer`seller`price ! (`pkh;`pkh;`int)];\nAction: PlutusV3.variant[`Release`Refund ! (\n          PlutusV3.constr[0; ()!()];\n          PlutusV3.constr[1; ()!()])];\n\nhasSig:  {[tx;who] (tx.sigs ? who) < #tx.sigs};\npaidAda: {[tx;who] +/ tx.out.lovelace * tx.out.pkh = who};\n\nescrowLogic: {[tx;d;act;own]\n  $[act.tag ~ `Release;\n    hasSig[tx;d.buyer] & paidAda[tx;d.seller] >= d.price;\n    hasSig[tx;d.seller] & paidAda[tx;d.buyer] >= d.price]\n };\n\nvalidator: PlutusV3.spending[Escrow; Action; escrowLogic];\nPlutusV3.export[`validator; validator];\n", minting: "/ Minting policy: the baked-in owner key must have signed and the own policy\n/ must mint exactly one token named \"TKN\" (one entry, quantity 1).\nimports:`PlutusV3;\n\nowner:   0x0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a;\ntknName: 0x544b4e;\n\nmintLogic: {[tx;r;own]\n  ((tx.sigs ? owner) < #tx.sigs)\n    & (1 = +/ tx.mint.pol = own)\n    & (1 = +/ tx.mint.qty * (tx.mint.pol = own) * tx.mint.tok = tknName)};\n\nvalidator: PlutusV3.minting[`data; mintLogic];\nPlutusV3.export[`validator; validator];\n" },
});
Object.assign(SAMPLE_SOURCES.uplc, { escrow: "#pragma target cardano-uplc-v3\ntypedef struct {\n    pkh_t buyer;\n    pkh_t seller;\n    plutus_int_t price;\n} EscrowDatum;\n\nenum EscrowActionTag { Release = 0, Refund = 1 };\ntypedef struct {\n    enum EscrowActionTag tag;\n    union {\n        struct { } release;\n        struct { } refund;\n    } as;\n} EscrowAction;\n\nstatic bool signed_by(const ScriptContext *ctx, pkh_t who) {\n    return plutus_signed_by(ctx, who);\n}\n\nstatic plutus_int_t paid_lovelace(const ScriptContext *ctx, pkh_t who) {\n    plutus_int_t total = 0;\n    for (size_t i = 0; i < ctx->tx.outputs.len; i++) {\n        data_t output = ctx->tx.outputs.items[i];\n        if (plutus_pays_pkh(output, who)) {\n            total += plutus_output_lovelace(output);\n        }\n    }\n    return total;\n}\n\n[[plutus::validator(spending)]]\nbool escrow(const ScriptContext *ctx, const EscrowDatum *d, const EscrowAction *action) {\n    switch (action->tag) {\n        case Release:\n            return signed_by(ctx, d->buyer)\n                && paid_lovelace(ctx, d->seller) >= d->price;\n        case Refund:\n            return signed_by(ctx, d->seller)\n                && paid_lovelace(ctx, d->buyer) >= d->price;\n    }\n    return false;\n}\n", minting: "#pragma target cardano-uplc-v3\n/* Byte literals use C escapes; these are exactly 28 bytes of 0x0a. */\nconst pkh_t owner = \"\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\\x0a\";\n\nstatic bool signed_by(const ScriptContext *ctx, pkh_t who) {\n    return plutus_signed_by(ctx, who);\n}\n\n[[plutus::validator(minting)]]\nbool minting(const ScriptContext *ctx, data_t redeemer) {\n    plutus_int_t count = 0;\n    plutus_int_t matched = 0;\n    for (size_t i = 0; i < ctx->tx.mint.len; i++) {\n        if (ctx->tx.mint.items[i].policy == ctx->own_policy_id) {\n            count += 1;\n            if (ctx->tx.mint.items[i].token == \"TKN\"\n                    && ctx->tx.mint.items[i].quantity == 1) {\n                matched += 1;\n            }\n        }\n    }\n    return signed_by(ctx, owner) && count == 1 && matched == 1;\n}\n" });
Object.assign(SAMPLE_SOURCES.cardaql, { escrow: "-- v3-bench ABI: Constr 0 [buyer, seller, price]; Release tag 0, Refund tag 1.\nTARGET CARDANO_UPLC_V3;\nCREATE TYPE EscrowDatum AS (buyer BYTES(28), seller BYTES(28), price INT);\nCREATE VARIANT EscrowAction AS (Release(), Refund());\nCREATE VALIDATOR Escrow (SPENDING)\n  DATUM d EscrowDatum REDEEMER r EscrowAction AS\n  ASSERT authorized_payment:\n    CASE\n      WHEN r IS Release() THEN\n        EXISTS (SELECT 1 FROM tx_signatories s WHERE s.pkh = d.buyer)\n        AND COALESCE((SELECT SUM(o.lovelace) FROM tx_outputs o\n                      WHERE PAYS_PKH(o, d.seller)), 0) >= d.price\n      WHEN r IS Refund() THEN\n        EXISTS (SELECT 1 FROM tx_signatories s WHERE s.pkh = d.seller)\n        AND COALESCE((SELECT SUM(o.lovelace) FROM tx_outputs o\n                      WHERE PAYS_PKH(o, d.buyer)), 0) >= d.price\n    END;\n", minting: "-- v3-bench: owner is 0a*28; exactly one entry, TKN quantity 1, under own policy.\nTARGET CARDANO_UPLC_V3;\nCREATE VALIDATOR MintToken (MINTING) AS\n  ASSERT owner_signed:\n    EXISTS (SELECT 1 FROM tx_signatories s\n            WHERE s.pkh = X'0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a0a');\n  ASSERT single_own_asset:\n    (SELECT COUNT(*) FROM tx_mint m WHERE m.policy_id = own_mint.policy_id) = 1;\n  ASSERT mint_one_token:\n    COALESCE((SELECT SUM(m.qty) FROM tx_mint m\n              WHERE m.policy_id = own_mint.policy_id\n                AND m.asset_name = X'544b4e'), 0) = 1;\n" });
const OUTLINE_UPLC = {"escrow":"(program 1.1.0\n  (lam ctx\n    [ (lam d\n        (case [ (builtin unConstrData) redeemer ]\n          (lam _release\n            [ (lam paid\n                (force [ [ [ (force (builtin ifThenElse))\n                  [ [ (builtin lessThanInteger) paid ] price ] ]\n                  (delay (error)) ] (delay (con unit ())) ]))\n              [ (lam outs [ fold_lovelace_to seller outs ]) \u2026 ] ])\n          (lam _refund\n            [ \u2026 buyer \u2026 ])))\n      [ (builtin unConstrData) ctx ] ]))","minting":"(program 1.1.0\n  (lam ctx\n    [ (lam own\n        [ (lam mint\n            (force [ [ [ (force (builtin ifThenElse))\n              [ [ (builtin equalsInteger) (con integer 1) ]\n                [ count_policy own mint ] ] ]\n              (delay [ check_tkn (con bytestring #544b4e) \u2026 ]) ]\n              (delay (error)) ]))\n          [ (builtin unMapData) \u2026 ] ])\n      [ (builtin unBData) \u2026 ] ]))","vesting":"(program 1.1.0\n  (lam ctx\n    [ (lam info\n        [ (lam datum\n            (force\n              [ [ [ (force (builtin ifThenElse))\n                    [ [ (builtin lessThanInteger)\n                        [ (builtin unIData) [ (builtin headList) [ (builtin tailList) datum ] ] ] ]\n                      [ (builtin unIData) [ (builtin headList) (lam lb \u2026) ] ] ] ]\n                  (delay\n                    [ (lam sigs [ (force (builtin chooseList)) sigs (error) \u2026 ])\n                      [ (builtin unListData) [ (builtin headList) \u2026 ] ] ]) ]\n                (delay (error)) ]))\n          [ (builtin unConstrData) \u2026 ] ])\n      [ (builtin unConstrData) ctx ] ]))"};

export function langOfRequest(req) {
  const cli = String(req?.cli || "").split("/").pop().toLowerCase();
  if (TOOL_LANGS[cli]) return cli;
  const file = String(req?.file || "");
  const dot = file.lastIndexOf(".");
  const lang = dot >= 0 ? EXT2LANG[file.slice(dot).toLowerCase()] : null;
  return lang || "cabol";
}
export function templateOfRequest(req) {
  const file = String(req?.file || "");
  const base = file.split("/").pop().replace(/\.[^.]+$/, "").toLowerCase();
  return TEMPLATES.includes(base) ? base : "vesting";
}
export function modeOfRequest(req) {
  const argv = Array.isArray(req?.argv) ? req.argv : [];
  return argv.some(a => String(a).startsWith("--unchecked=")) ? "unchecked" : "checked";
}
export function optLevelOfRequest(req) {
  const argv = Array.isArray(req?.argv) ? req.argv : [];
  for (const token of argv) {
    const s = String(token);
    const m = s.match(/^-O([0-3])$/) || s.match(/^--opt(?:Level)?[= ]?([0-3])$/i) ||
      s.match(/^--opt-level=([0-3])$/);
    if (m) return Number(m[1]);
  }
  return 3; // Browser-engine default (fits the JS stack; see engine README).
}
export function uncheckedOfRequest(req) {
  const names = [];
  const push = value => {
    for (const name of String(value).split(",")) {
      const trimmed = name.trim();
      // "x" is the placeholder token the shell uses for mode signalling.
      if (trimmed && trimmed !== "x") names.push(trimmed);
    }
  };
  if (Array.isArray(req?.unchecked)) req.unchecked.forEach(push);
  else if (typeof req?.unchecked === "string") push(req.unchecked);
  const argv = Array.isArray(req?.argv) ? req.argv : [];
  for (const token of argv) {
    const s = String(token);
    if (s.startsWith("--unchecked=")) push(s.slice("--unchecked=".length));
  }
  return names.length ? names : false;
}
export function formatEngineDiagnostics(response, file) {
  const lines = [];
  const diags = Array.isArray(response?.diagnostics) ? response.diagnostics : [];
  // Wave P0/P1 diagnostics carry 0-based columns (columnBase: 0); display
  // columns are 1-based. Legacy payloads without columnBase are 1-based.
  const locText = (loc, fallbackFile, columnBase) => {
    if (!loc || (loc.lineStart == null && loc.line == null)) return "";
    const line = loc.lineStart ?? loc.line;
    const rawCol = loc.columnStart ?? loc.column ?? (columnBase === 0 ? 0 : 1);
    const col = columnBase === 0 ? rawCol + 1 : rawCol;
    return `${loc.file || fallbackFile}:${line}:${col}`;
  };
  for (const d of diags) {
    const severity = d?.severity || "error";
    const message = d?.message || d?.code || "error";
    const columnBase = d?.columnBase ?? response?.columnBase;
    const code = d?.code ? ` [${d.code}]` : "";
    const where = locText(d?.loc, file, columnBase);
    lines.push(where ? `${where}: ${severity}${code} ${message}` : `${file}: ${severity}${code} ${message}`);
    for (const r of Array.isArray(d?.related) ? d.related : []) {
      const rWhere = locText(r?.loc || r, r?.file || file, columnBase);
      const rMsg = r?.message || r?.msg || "";
      lines.push(`  note: ${rWhere ? `${rWhere}: ` : ""}${rMsg}`.trimEnd());
    }
    for (const n of Array.isArray(d?.notes) ? d.notes : []) {
      const text = typeof n === "string" ? n : n?.message || n?.text || "";
      if (text) lines.push(`  note: ${text}`);
    }
    const help = typeof d?.help === "string" ? d.help : d?.help?.message;
    if (help) lines.push(`  help: ${help}`);
  }
  const err = response?.error;
  if (err) lines.push(`${file}: error: ${err.message || err.kind || "engine error"}`);
  if (!lines.length) lines.push(`${file}: error: request failed`);
  return lines;
}
function feeFor(flat, cpu, mem, fallback) {
  if (cpu > 0 || mem > 0) return Math.round(feeScore((flat || 0) + 6, cpu, mem));
  return fallback?.fee ?? Math.round(feeScore((flat || 0) + 6, cpu, mem));
}
function isPristine(lang, template, source) {
  return template === "vesting" && Boolean(CANON_VESTING[lang]) &&
    source.trim() === CANON_VESTING[lang].trim();
}
// Generic scaling seed for editions/templates with no measured row.
// Numbers from this seed are always labelled estimates, never measured.
const ESTIMATE_BASE = { flat: 300, cpu: 6000000, mem: 30000, fee: 14000 };
function measuredRow(lang, template, level) {
  const wave = WAVE4E[template]?.[lang]?.[level] || WAVE4E[template]?.[lang]?.O3;
  if (wave) return { row: wave, basis: `measured · wave4e ${level}` };
  const shoot = SHOOTOUT_METRICS[lang]?.[template];
  if (shoot) {
    if (level === "O3-unchecked" && shoot.unchecked) return { row: shoot.unchecked, basis: "measured · shootout O3-unchecked" };
    return { row: shoot, basis: "measured · shootout O3" };
  }
  return null;
}
export function metricsFor({ lang, template, source, mode }) {
  const level = mode === "unchecked" ? "O3-unchecked" : "O3";
  const measured = measuredRow(lang, template, level);
  if (measured && isPristine(lang, template, source)) {
    return { ...measured.row, estimate: false, basis: measured.basis };
  }
  const base = measured?.row || ESTIMATE_BASE;
  const canon = CANON_VESTING[lang] || "";
  const delta = source.replace(/\s+/g, "").length - canon.replace(/\s+/g, "").length;
  const jitter = (parseInt(hash53(source).slice(-4), 16) % 7) - 3;
  const flat = Math.max(120, Math.round(base.flat + delta * 0.18 + jitter));
  const cpu = Math.max(1000000, Math.round(base.cpu * (1 + delta / 3000)));
  const mem = Math.max(4000, Math.round(base.mem * (1 + delta / 3200)));
  return { flat, cpu, mem, fee: Math.round(feeScore(flat + 6, cpu, mem)), estimate: true,
    basis: measured ? "estimate · edited buffer" : "estimate (live engine)" };
}
// Seed source for a ?contract= deep link: vesting from the canon table,
// escrow/minting from SAMPLE_SOURCES (mint_policy.<ext> aliases minting).
export function seedSourceFor(lang, filename) {
  const base = String(filename || "").split("/").pop().replace(/\.[^.]+$/, "").toLowerCase();
  const template = base === "mint_policy" ? "minting" : base;
  if (template === "vesting") {
    const source = CANON_VESTING[lang] || SAMPLE_SOURCES[lang]?.vesting;
    return source ? { template, source } : null;
  }
  if (template === "escrow" || template === "minting" ||
      template === "treasury_split" || template === "auction") {
    const source = SAMPLE_SOURCES[lang]?.[template];
    return source ? { template, source } : null;
  }
  return null;
}
// L-3: a ?contract= deep link must never silently swap templates. When
// the requested contract has no seed for the requested language, this
// returns the visible notice the caller must surface (status bar /
// message pane) instead of quietly opening the seeded example.
// Returns null when a seed exists (nothing to announce).
export function contractSeedNotice(lang, filename) {
  if (seedSourceFor(lang, filename)) return null;
  const edition = TOOL_LANGS[lang]?.edition || lang || "this language";
  const base = String(filename || "").split("/").pop().replace(/\.[^.]+$/, "").toLowerCase();
  const known = TEMPLATES.includes(base) || base === "mint_policy";
  return known
    ? `Contract "${base}" is not available for ${edition} (no ${base} template for this language); showing the seeded example instead — the requested contract was NOT loaded.`
    : `Unknown contract "${base}" for ${edition} (no such template); showing the seeded example instead — the requested contract was NOT loaded.`;
}
export function uplcFor({ lang, template, source, mode }) {
  const ref = template === "vesting" ? REF_UPLC[lang] : null;
  if (ref && mode === "checked" && isPristine(lang, template, source)) {
    return { text: ref.text, provenance: "reference-build", deployable: true, reference: ref.path, refSha256: ref.sha256 };
  }
  return {
    text: OUTLINE_UPLC[template] || OUTLINE_UPLC.vesting, provenance: "browser-preview",
    deployable: false, reference: null,
    note: "Outline only. Run the native compile for the deployable program.",
  };
}
function fmt(n) { return Math.round(n).toLocaleString("en-US"); }
// Lexical surfacing for the no-live-engine fallback: the prototype model
// cannot parse, so broken source must never silently compile to exit 0
// when the real engine is unavailable. This conservative scanner only
// reports empty input, unterminated strings/block comments, and
// unbalanced (), [], {} delimiters (honouring each language's comment
// and string syntax); anything subtler still needs the live engine.
const LEX_SPEC = {
  cabol: { strings: ['"'], starComment: true },
  pascard: { block: [["{", "}"], ["(*", "*)"]], strings: ["'"] },
  adabasic: { line: ["'"], strings: ['"'] },
  cardalog: { line: ["%"], strings: ["'"] },
  karda: { lineStart: [/^\s*\/\s/], symbols: "`" },
  cardaql: { line: ["--"], strings: ["'"] },
  uplc: { line: ["//"], block: [["/*", "*/"]], strings: ['"', "'"], backslash: true },
  spada: { line: ["--"], strings: ['"'] },
  forthano: { lineStart: [/^\s*\\/] },
  lamada: { line: [";"], strings: ['"'] },
  linada: { line: ["//"], block: [["/*", "*/"]], strings: ['"'], backslash: true },
  adatalk: { strings: ['"'] },
  objuplc: { line: ["//"], block: [["/*", "*/"]], strings: ['"'], backslash: true },
};
export function lexicalErrors(lang, source) {
  if (!String(source).trim()) return [{ line: 1, msg: "empty source — nothing to compile" }];
  const spec = LEX_SPEC[lang] || { strings: ['"'] };
  const src = String(source);
  const openFor = { ")": "(", "]": "[", "}": "{" };
  const stack = [];
  let line = 1, i = 0;
  const atLineStart = (idx) => {
    const ls = src.lastIndexOf("\n", idx - 1) + 1;
    return spec.lineStart?.some(re => re.test(src.slice(ls, idx + 1)));
  };
  while (i < src.length) {
    const ch = src[i];
    if (ch === "\n") { line++; i++; continue; }
    if (spec.starComment && (i === 0 || src[i - 1] === "\n")) {
      const eol = src.indexOf("\n", i);
      const text = src.slice(i, eol < 0 ? src.length : eol);
      if (/^[\t ]*\*/.test(text)) { i = eol < 0 ? src.length : eol; continue; }
    }
    if (spec.lineStart && atLineStart(i)) {
      const eol = src.indexOf("\n", i);
      i = eol < 0 ? src.length : eol;
      continue;
    }
    const lineHit = spec.line?.find(s => src.startsWith(s, i));
    if (lineHit) {
      const eol = src.indexOf("\n", i);
      i = eol < 0 ? src.length : eol;
      continue;
    }
    const blockHit = spec.block?.find(([o]) => src.startsWith(o, i));
    if (blockHit) {
      const [opener, closer] = blockHit;
      const startLine = line;
      const end = src.indexOf(closer, i + opener.length);
      if (end < 0) return [{ line: startLine, msg: `unterminated comment '${opener}' (prototype lexical check)` }];
      line += src.slice(i, end + closer.length).split("\n").length - 1;
      i = end + closer.length;
      continue;
    }
    if (spec.symbols?.includes(ch)) {
      // K backtick symbols are prefix tokens (`name), not paired strings.
      i++;
      while (i < src.length && /[A-Za-z0-9_]/.test(src[i])) i++;
      continue;
    }
    if (spec.strings?.includes(ch)) {
      const startLine = line;
      i++;
      let closed = false;
      while (i < src.length) {
        const c = src[i];
        if (c === "\n") { line++; i++; continue; }
        if (spec.backslash && c === "\\") { i += 2; continue; }
        if (c === ch) {
          if (src[i + 1] === ch && !spec.backslash) { i += 2; continue; }
          closed = true; i++; break;
        }
        i++;
      }
      if (!closed) return [{ line: startLine, msg: `unterminated string (prototype lexical check)` }];
      continue;
    }
    if (ch === "(" || ch === "[" || ch === "{") { stack.push({ ch, line }); i++; continue; }
    if (ch === ")" || ch === "]" || ch === "}") {
      const top = stack.pop();
      if (!top || top.ch !== openFor[ch])
        return [{ line, msg: `unbalanced '${ch}' (prototype lexical check: live engine unavailable)` }];
      i++; continue;
    }
    i++;
  }
  if (stack.length) {
    const top = stack[stack.length - 1];
    return [{ line: top.line, msg: `unbalanced '${top.ch}' (prototype lexical check: live engine unavailable)` }];
  }
  return [];
}
// Structural form for the no-live-engine fallback (M-1): lexical
// balance alone let arbitrary garbage ("garbage words not valid")
// compile to exit 0 in every language while the engine was down.
// A fallback buffer is therefore accepted only when it is a known
// shipped sample (exact trimmed match) or carries the language's
// defining structural markers below; anything else fails closed
// with "Live compiler engine unavailable" instead of a fake success.
const STRUCTURAL_FORM = {
  cabol: [/IDENTIFICATION\s+DIVISION\.|CONTRACT-ID\.|PROCEDURE\s+DIVISION\.|END\s+CONTRACT\b/i],
  pascard: [/\b(?:program|unit)\s+[A-Za-z_][\w]*\s*;/, /\bbegin\b/i],
  adabasic: [/\bCONTRACT\s+\w+|\bVALIDATOR\s+\w+|\bFUNCTION\b[^\n]*\bAS\b/i],
  cardalog: [/:-/],
  karda: [/^\s*[A-Za-z_][\w.]*\s*:/m],
  cardaql: [/\bTARGET\s+CARDANO_UPLC_V3\s*;|\bCREATE\s+(?:TYPE|VARIANT|VALIDATOR)\b/i],
  uplc: [/#pragma\s+target\b|typedef\s+struct\b|\[\[plutus::validator\(/],
  spada: [/\bpackage\s+\w+\s+is\b/i],
  forthano: [/^:\s+\S+/m],
  lamada: [/\(module\b|define-validator\b/],
  linada: [/\bvalidator\s+[A-Za-z_][\w]*\s*\{/],
  adatalk: [/Validator\s+subclass:/],
  objuplc: [/@validator\s*\(|@implementation\b|@record\b|@variant\b/],
};
export function hasStructuralForm(lang, source) {
  const src = String(source);
  if (lang === "karda") {
    // K assignments are `name: expr;` — a bare word salad has neither
    // the colon-led assignment nor the semicolon terminator.
    return /^\s*[A-Za-z_][\w.]*\s*:/m.test(src) && src.includes(";");
  }
  const specs = STRUCTURAL_FORM[lang] || [];
  return specs.length > 0 && specs.every(re => re.test(src));
}
function isKnownSample(lang, source) {
  const text = String(source).trim();
  if (!text) return false;
  if (CANON_VESTING[lang] && text === CANON_VESTING[lang].trim()) return true;
  return Object.values(SAMPLE_SOURCES[lang] || {}).some(s => typeof s === "string" && text === s.trim());
}
export function fallbackErrors(lang, source) {
  const lex = lexicalErrors(lang, source);
  if (lex.length) return lex;
  if (!isKnownSample(lang, source) && !hasStructuralForm(lang, source)) {
    return [{ line: 1, msg: "unrecognized source form — Live compiler engine unavailable; cannot validate or compile arbitrary buffer" }];
  }
  return [];
}
export function compileModel(req, source) {
  const lang = langOfRequest(req), template = templateOfRequest(req), mode = modeOfRequest(req);
  const file = String(req?.file || "contract"), L = TOOL_LANGS[lang];
  const slug = slugOf(file);
  const out = typeof req?.out === "string" && req.out ? req.out : `${slug}.uplc`;
  const cmd = Array.isArray(req?.argv) && req.argv.length ? req.argv.join(" ") : `${L.cli} compile ${file} -o ${out}`;
  const errors = fallbackErrors(lang, source);
  if (errors.length) {
    return { ok: false, lang, template, mode, file, out, cmd, errors,
      log: [`$ ${cmd}`, ...errors.map(e => `${file}:${e.line}: error: ${e.msg}`), `${errors.length} error(s). No .uplc written.`, "COMPILE FAILED — previous metrics cleared."] };
  }
  const pristine = isPristine(lang, template, source);
  const m = metricsFor({ lang, template, source, mode });
  const u = uplcFor({ lang, template, source, mode });
  return { ok: true, lang, template, mode, file, out, map: out + ".map", cmd, pristine,
    metrics: m, uplc: u,
    log: [`$ ${cmd}`,
      `  parse \u25b8 check \u25b8 optimise \u25b8 UPLC  (Plutus V3 \u00b7 PV11)${mode === "unchecked" ? "  \u00b7 ledger-trust" : ""}`,
      `  ${out}  ~${fmt(m.flat)} B Flat  \u2713 < 16 KiB`,
      `  ${out}.map  source map written`,
      m.estimate ? "Success: 0 errors. (edited buffer: size and budget are estimates)"
        : `Success: 0 errors, 0 warnings.  [${L.edition}]`] };
}
export function runModel(req, made) {
  const template = templateOfRequest(req);
  const scen = SCENARIO[template];
  const slug = slugOf(String(req?.file || "contract"));
  const cmd = `pluc --costs-stdout ${slug}.uplc --arg @${scen}.data`;
  if (!made || !made.ok) {
    return { ok: false, cmd, log: [`$ ${cmd}`, "Run: no .uplc \u2014 fix errors and Make (F9) first."] };
  }
  const m = made.metrics;
  return { ok: true, cmd, scenario: scen, metrics: m,
    log: [`$ ${cmd}`, `  result     (con unit ())   ACCEPT  [${scen}]`,
      `  ExBudget   cpu ~${fmt(m.cpu)}   mem ~${fmt(m.mem)}`,
      `  fee score  ~${fmt(m.fee)} lovelace  (44\u00b7B + 0.0577\u00b7mem + 0.0000721\u00b7cpu)${m.estimate ? "  ~estimate" : ""}`] };
}
function readU8Text(host, path) {
  const data = host.FS.readFile(path, { encoding: "utf8" });
  return typeof data === "string" ? data : new TextDecoder().decode(data);
}
function deliver(host, id, exitCode, text) {
  const { module, handle } = host;
  if (typeof module?._turbo_c_tool_result !== "function") return false;
  const ptr = typeof module.stringToNewUTF8 === "function" ? module.stringToNewUTF8(text) : 0;
  try { return module._turbo_c_tool_result(handle, id, exitCode, ptr) === 0; }
  finally { if (ptr && typeof module._free === "function") module._free(ptr); }
}
function setMetrics(host, m) {
  const { module, handle } = host;
  if (typeof module?._turbo_c_set_metrics === "function" && m) {
    module._turbo_c_set_metrics(handle, m.flat, m.cpu, m.mem, m.estimate ? 1 : 0);
  }
}
function clearMetrics(host) {
  // L-4: a failed compile must not leave stale Flat/CPU/Mem on screen.
  // Zero metrics invalidate the C-side display (valid=false → "—").
  setMetrics(host, { flat: 0, cpu: 0, mem: 0, estimate: false });
}
function invalidateMade(host, file) {
  // L-4: drop the previous successful build for this file so run/export
  // cannot reuse stale deployable UPLC/metrics after a failed compile.
  try {
    const slug = slugOf(String(file || ""));
    if (!slug) return;
    const outBase = `/workspace/${slug}.uplc`;
    host.madeByOut?.delete(outBase);
    if (typeof host.FS?.unlink === "function") {
      try { host.FS.unlink(outBase); } catch { /* already gone */ }
      try { host.FS.unlink(outBase + ".map"); } catch { /* already gone */ }
    }
  } catch { /* invalidation is best-effort */ }
}
function failRequest(host, file) {
  clearMetrics(host);
  invalidateMade(host, file);
}
export function createCabolToolHost({
  FS, module, handle, download = null, engine = null, engineBridge = null,
  worker = null, workerUrl = null, WorkerCtor = null, timeoutMs = null,
  pingTimeoutMs = null, liveEngine = true, onStatus = null, onChainRequest = null,
} = {}) {
  const bridge = engineBridge || new CabolEngineBridge({
    engine: engine === false ? null : engine, worker, workerUrl, WorkerCtor,
    timeoutMs: timeoutMs ?? undefined, pingTimeoutMs: pingTimeoutMs ?? undefined,
    onStatus, enabled: liveEngine !== false && engine !== false,
  });
  const host = { FS, module, handle, madeByOut: new Map(), download, engineBridge: bridge };
  host.onChainRequest = onChainRequest;
  host.dapStep = params => bridge.dapStep(params || {});
  host.engineStatus = () => ({
    available: bridge.available, mode: bridge._mode, lastError: bridge.lastError,
  });
  // Restart-engine recovery helper (titlebar button / tests): rejects
  // pending RPCs cleanly and re-probes on the next request.
  host.restartEngine = (reason) => bridge.restart(reason);
  let fallbackReason = null;
  // Persistent fallback visibility: EVERY result produced by the
  // prototype model carries the [PROTOTYPE] marker (not a one-time
  // session log line that scrolls away), and the reason never repeats
  // the "; prototype model (estimates)." suffix.
  const fallbackLog = log => {
    const rawReason = fallbackReason || bridge.lastError || "no live engine bundle";
    const reason = String(rawReason).replace(/[;,\s]*prototype model \(estimates\)\.?\s*$/i, "");
    const lines = [...log];
    // M-1: the marker also rides the FINAL status line (Success:/cost/
    // check result), so it stays visible after the log scrolls — a
    // first-line-only marker scrolls off-screen and reads as a real
    // measured result.
    if (lines.length && !lines[lines.length - 1].includes("[PROTOTYPE]")) {
      lines[lines.length - 1] += "  [PROTOTYPE]";
    }
    return [`  [PROTOTYPE] live CABOL engine unavailable (${reason}); prototype model (estimates).`, ...lines];
  };
  const engineOpts = req => ({
    optLevel: optLevelOfRequest(req), unchecked: uncheckedOfRequest(req),
  });
  const evalOpts = req => ({
    ...engineOpts(req),
    ...(req?.datum ? { datum: req.datum } : {}),
    ...(req?.redeemer ? { redeemer: req.redeemer } : {}),
    ...(req?.context ? { context: req.context } : {}),
  });

  // Live compile+eval. Returns null when the engine is unavailable
  // (caller falls back), otherwise a compileModel-shaped result.
  async function liveCompile(req, source) {
    const lang = langOfRequest(req), template = templateOfRequest(req), mode = modeOfRequest(req);
    const file = String(req?.file || "contract"), L = TOOL_LANGS[lang];
    const slug = slugOf(file);
    const out = typeof req?.out === "string" && req.out ? req.out : `${slug}.uplc`;
    const cmd = Array.isArray(req?.argv) && req.argv.length ? req.argv.join(" ") : `${L.cli} compile ${file} -o ${out}`;
    const response = await bridge.compile(lang, source, engineOpts(req));
    if (!response) return null;
    if (!response.ok || typeof response.uplc !== "string" || !response.uplc) {
      const diagnostics = formatEngineDiagnostics(response, file);
      // Engine-internal failures (BE-INTERNAL, no user diagnostic) are not
      // source errors: callers fall back to the measured prototype model
      // so Make still succeeds with metrics. Genuine located diagnostics
      // (E_* etc.) always propagate as failures.
      const backendInternal = Array.isArray(response.diagnostics)
        && response.diagnostics.length > 0
        && response.diagnostics.every(d => d && d.code === "BE-INTERNAL");
      return { ok: false, live: true, backendInternal, lang, template, mode, file, out, cmd,
        log: [`$ ${cmd}`, ...diagnostics, `${diagnostics.length} error(s). No .uplc written.`, "COMPILE FAILED — previous metrics cleared."] };
    }
    let cpu = Number(response.cpu) || 0, mem = Number(response.mem) || 0;
    let verdict = null, trace = null;
    const evaluated = await bridge.eval(lang, source, engineOpts(req));
    if (evaluated && evaluated.ok !== false) {
      if (Number(evaluated.cpu) > 0) cpu = Number(evaluated.cpu);
      if (Number(evaluated.mem) > 0) mem = Number(evaluated.mem);
      verdict = evaluated.verdict ?? null; trace = evaluated.trace ?? null;
    }
    const flat = Number(response.flatBytes ?? response.flat) ||
      new TextEncoder().encode(response.uplc).byteLength;
    const fallback = metricsFor({ lang, template, source, mode });
    const metrics = { flat, cpu, mem, fee: feeFor(flat, cpu, mem, fallback),
      estimate: false, basis: "live CABOL engine" };
    const uplc = { text: response.uplc, provenance: "browser-compiled",
      deployable: true, reference: null };
    const sourceMapText = typeof response.sourceMap === "string" && response.sourceMap
      ? response.sourceMap
      : response.sourceMap
        ? JSON.stringify(response.sourceMap, null, 1)
        : JSON.stringify(sourceMap({ name: file.split("/").pop(), source }, response.uplc, mode), null, 1);
    const diagLines = Array.isArray(response.diagnostics) && response.diagnostics.length
      ? formatEngineDiagnostics(response, file) : [];
    return { ok: true, live: true, lang, template, mode, file, out, map: out + ".map", cmd, source,
      pristine: isPristine(lang, template, source), metrics, uplc, sourceMapText,
      verdict, trace,
      log: [`$ ${cmd}`,
        `  parse \u25b8 check \u25b8 optimise \u25b8 UPLC  (live CABOL engine \u00b7 Plutus V3 \u00b7 PV11)${mode === "unchecked" ? "  \u00b7 ledger-trust" : ""}`,
        ...diagLines,
        `  ${out}  ${fmt(flat)} B Flat  \u2713 < 16 KiB`,
        `  ${out}.map  source map written`,
        `Success: 0 errors, 0 warnings.  [${L.edition}]`] };
  }

  host.handleRequest = async (requestJson) => {
    let req;
    try { req = JSON.parse(requestJson); } catch { return false; }
    const id = req.id;
    const verb = String(req.verb || "");
    const file = String(req.file || "");
    try {
      if (verb.startsWith("chain-")) {
        // Chain menu verbs (chain-* with structured params) are resolved
        // by the terminal.js backend via onChainRequest; the native C
        // dialog owns the UI, JS only executes wallet/worker requests.
        // its text lands in Turbo's Messages dock through _turbo_c_tool_result.
        if (typeof host.onChainRequest !== "function") {
          return deliver(host, id, 1, "Chain: wallet host unavailable in this preview\n");
        }
        const r = await host.onChainRequest(verb, req);
        const text = typeof r === "string" ? r : String(r?.text || "Chain: wallet request finished");
        const failed = r && typeof r === "object" && r.ok === false;
        return deliver(host, id, failed ? 1 : 0, text.endsWith("\n") ? text : `${text}\n`);
      }
      if (verb === "compile") {
        const source = readU8Text(host, file);
        const live0 = source.trim() ? await liveCompile(req, source) : null;
        if (live0 && !live0.ok && live0.backendInternal)
          fallbackReason = "engine internal error (BE-INTERNAL)";
        const live = live0 && !live0.ok && live0.backendInternal ? null : live0;
        if (live && !live.ok) { failRequest(host, file); return deliver(host, id, 1, live.log.join("\n") + "\n"); }
        if (live) {
          const outBase = live.out.startsWith("/") ? live.out : `/workspace/${live.out.split("/").pop()}`;
          host.FS.writeFile(outBase, live.uplc.text);
          host.FS.writeFile(outBase + ".map", live.sourceMapText);
          host.madeByOut.set(outBase, live);
          setMetrics(host, live.metrics);
          return deliver(host, id, 0, live.log.join("\n") + "\n");
        }
        const made = compileModel(req, source);
        if (!made.ok) { failRequest(host, file); return deliver(host, id, 1, fallbackLog(made.log).join("\n") + "\n"); }
        const outBase = made.out.startsWith("/") ? made.out : `/workspace/${made.out.split("/").pop()}`;
        host.FS.writeFile(outBase, made.uplc.text);
        const map = sourceMap({ name: file.split("/").pop(), source }, made.uplc.text, made.mode);
        host.FS.writeFile(outBase + ".map", JSON.stringify(map, null, 1));
        host.madeByOut.set(outBase, made);
        setMetrics(host, made.metrics);
        return deliver(host, id, 0, fallbackLog(made.log).join("\n") + "\n");
      }
      if (verb === "run" || verb === "eval") {
        const slug = slugOf(file);
        const made = host.madeByOut.get(`/workspace/${slug}.uplc`);
        const lang = langOfRequest(req);
        let source = made?.source || made?.liveSource || null;
        if (!source) { try { source = readU8Text(host, file); } catch { source = null; } }
        if (source && source.trim()) {
          const ev = await bridge.eval(lang, source, evalOpts(req));
          if (ev) {
            const cmd = `pluc --costs-stdout ${slug}.uplc`;
            if (ev.ok === false) {
              failRequest(host, file);
              const lines = formatEngineDiagnostics(ev, file);
              return deliver(host, id, 1, [`$ ${cmd}`, ...lines, "COMPILE FAILED — previous metrics cleared."].join("\n") + "\n");
            }
            const cpu = Number(ev.cpu) || 0, mem = Number(ev.mem) || 0;
            const flat = made?.metrics?.flat || 0;
            const metrics = { flat, cpu, mem, fee: feeFor(flat, cpu, mem, made?.metrics),
              estimate: false, basis: "live CABOL engine" };
            if (made) host.madeByOut.set(`/workspace/${slug}.uplc`,
              { ...made, metrics, verdict: ev.verdict ?? null, trace: ev.trace ?? null });
            setMetrics(host, metrics);
            const verdict = String(ev.verdict || "accept").toUpperCase();
            const log = [`$ ${cmd}`,
              `  result     ${ev.trace ? `${ev.trace}  ` : ""}${verdict}  [live engine]`,
              `  ExBudget   cpu ${fmt(cpu)}   mem ${fmt(mem)}`,
              `  fee score  ${fmt(metrics.fee)} lovelace  (44\u00b7B + 0.0577\u00b7mem + 0.0000721\u00b7cpu)`];
            if (Array.isArray(ev.diagnostics) && ev.diagnostics.length) {
              log.push(...formatEngineDiagnostics(ev, file));
            }
            return deliver(host, id, 0, log.join("\n") + "\n");
          }
        }
        const r = runModel(req, made || null);
        if (r.ok) setMetrics(host, r.metrics);
        else failRequest(host, file);
        return deliver(host, id, r.ok ? 0 : 1, fallbackLog(r.log).join("\n") + "\n");
      }
      if (verb === "check") {
        const source = readU8Text(host, file);
        const lang = langOfRequest(req);
        const cmd = `${TOOL_LANGS[lang].cli} check ${file}`;
        const res = source.trim() ? await bridge.check(lang, source, engineOpts(req)) : null;
        if (res) {
          if (res.ok === false) {
            failRequest(host, file);
            const lines = formatEngineDiagnostics(res, file);
            return deliver(host, id, 1,
              [`$ ${cmd}`, ...lines, `${lines.length} error(s).`, "COMPILE FAILED — previous metrics cleared."].join("\n") + "\n");
          }
          const symbols = Array.isArray(res.symbols)
            ? res.symbols.map(s => typeof s === "string" ? s : (s?.name || "")).filter(Boolean) : [];
          const warnings = Array.isArray(res.diagnostics) && res.diagnostics.length
            ? formatEngineDiagnostics(res, file) : [];
          const log = [`$ ${cmd}`, ...warnings,
            `check: ok — 0 errors${symbols.length ? `, ${symbols.length} symbol(s): ${symbols.join(", ")}` : ""}`];
          return deliver(host, id, 0, log.join("\n") + "\n");
        }
        if (!source.trim()) {
          failRequest(host, file);
          return deliver(host, id, 1,
            fallbackLog([`$ ${cmd}`, `${file}:1: error: empty source — nothing to check`, "1 error(s).", "COMPILE FAILED — previous metrics cleared."]).join("\n") + "\n");
        }
        const lex = fallbackErrors(lang, source);
        if (lex.length) {
          failRequest(host, file);
          return deliver(host, id, 1,
            fallbackLog([`$ ${cmd}`, ...lex.map(e => `${file}:${e.line}: error: ${e.msg}`), `${lex.length} error(s).`, "COMPILE FAILED — previous metrics cleared."]).join("\n") + "\n");
        }
        return deliver(host, id, 0,
          fallbackLog([`$ ${cmd}`, "check: ok — 0 errors"]).join("\n") + "\n");
      }
      if (verb === "test") {
        const source = readU8Text(host, file);
        const lang = langOfRequest(req);
        const cmd = `${TOOL_LANGS[lang].cli} test ${file}`;
        const opts = { unchecked: uncheckedOfRequest(req) };
        if (req?.cases != null) opts.cases = req.cases;
        if (req?.seed != null) opts.seed = req.seed;
        if (req?.maxShrinks != null) opts.maxShrinks = req.maxShrinks;
        for (const token of (Array.isArray(req?.argv) ? req.argv : [])) {
          const m = String(token).match(/^--cases=(\d+)$/) || String(token).match(/^--seed=(-?\d+)$/);
          if (m) { if (String(token).startsWith("--cases")) opts.cases = Number(m[1]); else opts.seed = Number(m[1]); }
        }
        const res = source.trim() ? await bridge.test(lang, source, opts) : null;
        if (res) {
          const log = [`$ ${cmd}`];
          if (res.ok === false && (res.error || !Array.isArray(res.results))) {
            log.push(...formatEngineDiagnostics(
              { diagnostics: res.diagnostics, error: res.error }, file));
          }
          if (Array.isArray(res.results)) {
            for (const r of res.results) {
              log.push(`  ${String(r.status || "").toUpperCase()} ${r.name || "(unnamed)"}${r.detail ? ` — ${r.detail}` : ""}`);
            }
          }
          const passed = Number(res.passed) || 0, failed = Number(res.failed) || 0;
          log.push(`test: ${passed} passed, ${failed} failed` +
            (res.seed != null ? ` (seed ${res.seed})` : ""));
          const cex = res.counterexample;
          if (cex) {
            const assigns = Array.isArray(cex.assignments)
              ? cex.assignments.map(a => `${a.field}=${a.value}`).join(" ") : "";
            log.push(`  counterexample (shrunk ${cex.shrunkSteps ?? "?"} steps)${assigns ? `: ${assigns}` : ""}` +
              (cex.detail ? ` — ${cex.detail}` : ""));
          }
          const failedRun = res.ok === false || failed > 0;
          return deliver(host, id, failedRun ? 1 : 0, log.join("\n") + "\n");
        }
        return deliver(host, id, 1,
          fallbackLog([`$ ${cmd}`, "test: live CABOL engine unavailable — inline tests not run."]).join("\n") + "\n");
      }
      if (verb === "cost") {
        const source = readU8Text(host, file);
        const lang = langOfRequest(req);
        if (source.trim()) {
          const live0 = await liveCompile(req, source);
          if (live0 && !live0.ok && live0.backendInternal)
            fallbackReason = "engine internal error (BE-INTERNAL)";
          const live = live0 && !live0.ok && live0.backendInternal ? null : live0;
          if (live && !live.ok) { failRequest(host, file); return deliver(host, id, 1, live.log.join("\n") + "\n"); }
          if (live) {
            setMetrics(host, live.metrics);
            return deliver(host, id, 0,
              `flat_bytes=${live.metrics.flat} cpu=${live.metrics.cpu} mem=${live.metrics.mem}\n`);
          }
        }
        const lex = fallbackErrors(lang, source);
        if (lex.length) {
          failRequest(host, file);
          return deliver(host, id, 1,
            fallbackLog([`$ cost ${file}`, ...lex.map(e => `${file}:${e.line}: error: ${e.msg}`), `${lex.length} error(s).`, "COMPILE FAILED — previous metrics cleared."]).join("\n") + "\n");
        }
        const m = metricsFor({ lang, template: templateOfRequest(req), source, mode: modeOfRequest(req) });
        setMetrics(host, m);
        return deliver(host, id, 0,
          fallbackLog([`$ cost ${file}`, `flat_bytes=~${m.flat} cpu=~${m.cpu} mem=~${m.mem}`]).join("\n") + "\n");
      }
      if (verb === "export") {
        const source = readU8Text(host, file);
        const name = file.split("/").pop();
        const lang = langOfRequest(req), template = templateOfRequest(req), mode = modeOfRequest(req);
        const slug = slugOf(name);
        let uplcText = null, provenance = "browser-preview", deployable = false, reference = null;
        let metrics = null;
        const cached = host.madeByOut.get(`/workspace/${slug}.uplc`);
        if (cached?.uplc?.text) {
          uplcText = cached.uplc.text; provenance = cached.uplc.provenance || "browser-compiled";
          deployable = cached.uplc.deployable !== false; reference = cached.uplc.reference ?? null;
          metrics = cached.metrics || null;
        }
        try {
          const onDisk = readU8Text(host, `/workspace/${slug}.uplc`);
          if (!uplcText) {
            uplcText = onDisk; provenance = cached ? "browser-compiled" : "reference-build";
            deployable = true;
          }
        } catch { /* fall through to live compile / in-memory model */ }
        if (!uplcText && source.trim()) {
          const live = await liveCompile(req, source);
          if (live?.ok) {
            uplcText = live.uplc.text; provenance = live.uplc.provenance;
            deployable = live.uplc.deployable; metrics = live.metrics;
            host.madeByOut.set(`/workspace/${slug}.uplc`, live);
          }
        }
        if (!uplcText) {
          const u = uplcFor({ lang, template, source, mode });
          uplcText = u.text; provenance = u.provenance; deployable = u.deployable; reference = u.reference;
        }
        const m = metrics || metricsFor({ lang, template, source, mode });
        setMetrics(host, m);
        const breakpoints = readBreakpointsFromC(module, handle);
        const bundle = await bundleZipFor({
          name, lang, template, source, uplcText, provenance, deployable, reference,
          metrics: m, mode, breakpoints, scenario: SCENARIO[template],
          pristine: isPristine(lang, template, source),
        });
        const emit = host.download || (typeof document !== "undefined" ? downloadBlob : null);
        if (emit) emit(bundle.zipName, bundle.zip);
        return deliver(host, id, 0, `$ export ${bundle.zipName} (${bundle.zip.length} B)\n`);
      }
      return deliver(host, id, 1, `tool host: unsupported verb ${verb || "(none)"}\n`);
    } catch (error) {
      failRequest(host, file);
      return deliver(host, id, 1, `tool host: ${error?.message || String(error)}\nCOMPILE FAILED — previous metrics cleared.\n`);
    }
  };
  return host;
}
export function readCString(module, ptr) {
  if (!ptr || !module?.HEAPU8) return null;
  const heap = module.HEAPU8;
  let end = ptr;
  while (end < heap.byteLength && heap[end] !== 0) end++;
  if (end === heap.byteLength || ptr < 0) return null;
  return new TextDecoder("utf-8", { fatal: true }).decode(heap.slice(ptr, end));
}
// Polls _turbo_c_tool_request once; returns true when a request was handled.
// While a (possibly async, Worker-backed) request is in flight the C side
// keeps presenting the same pending request, so re-polling must be a no-op
// rather than dispatching duplicates — the caller drives us per frame and
// the result is delivered exactly once by _turbo_c_tool_result.
export async function pollToolRequest(host) {
  if (!host || host._toolInFlight) return false;
  const { module, handle } = host;
  if (typeof module?._turbo_c_tool_request !== "function") return false;
  const ptr = module._turbo_c_tool_request(handle);
  if (!ptr) return false;
  const json = readCString(module, ptr);
  if (!json) return false;
  host._toolInFlight = true;
  try { return await host.handleRequest(json); }
  finally { host._toolInFlight = false; }
}
