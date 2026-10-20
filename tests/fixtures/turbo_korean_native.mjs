// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

export const safariKoreanNative = Object.freeze({
  source: "Compact transcription of Safari native getApp accessibility observation, 2026-10-20 after user Done. User physically typed rksk1 in four hosts at http://127.0.0.1:57084/. Expired server prevented POST; on-page log was retained. No replay or automated key was used to produce these native observations.",
  provenance: Object.freeze({
    host: "Safari",
    date: "2026-10-20",
    input: "rksk1 typed physically by the user",
    retainedScope: "Plaintext-only contenteditable beforeinput/input and selected keydown events; other host configurations have final values only.",
    compositionEventsRetained: false,
    trustedEventsObserved: true,
    replayLimit: "This fixture records native observations; replay consumers must not claim synthetic replay events are trusted or hardware input.",
  }),
  expected: "가나1",
  observedFinalValues: Object.freeze({
    plain: "가나1",
    autocorrectOff: "가나1",
    editable: "가나1",
    plaintext: "가나1",
  }),
  events: Object.freeze([
    { seq: 494, type: "beforeinput", inputType: "insertText", data: "ㄱ", value: "", selectionUtf16: [0, 0] },
    { seq: 496, type: "input", inputType: "insertText", data: "ㄱ", value: "ㄱ", selectionUtf16: [1, 1] },
    { seq: 498, type: "keydown", key: "ㄱ", code: "KeyR", keyCode: 229, value: "ㄱ" },
    { seq: 502, type: "beforeinput", inputType: "insertReplacementText", data: null, value: "ㄱ", selectionUtf16: [0, 1] },
    { seq: 504, type: "input", inputType: "insertReplacementText", data: null, value: "가", selectionUtf16: [1, 1] },
    { seq: 506, type: "keydown", key: "ㅏ", code: "KeyK", keyCode: 229, value: "가" },
    { seq: 510, type: "beforeinput", inputType: "insertReplacementText", data: null, value: "가", selectionUtf16: [0, 1] },
    { seq: 512, type: "input", inputType: "insertReplacementText", data: null, value: "간", selectionUtf16: [1, 1] },
    { seq: 514, type: "keydown", key: "ㄴ", code: "KeyS", keyCode: 229, value: "간" },
    { seq: 518, type: "beforeinput", inputType: "insertReplacementText", data: null, value: "간", selectionUtf16: [0, 1] },
    { seq: 520, type: "input", inputType: "insertReplacementText", data: null, value: "가", selectionUtf16: [1, 1] },
    { seq: 522, type: "beforeinput", inputType: "insertText", data: "나", value: "가", selectionUtf16: [1, 1] },
    { seq: 524, type: "input", inputType: "insertText", data: "나", value: "가나", selectionUtf16: [2, 2] },
    { seq: 526, type: "keydown", key: "ㅏ", code: "KeyK", keyCode: 229, value: "가나" },
    { seq: 530, type: "beforeinput", inputType: "insertReplacementText", data: null, value: "가나", selectionUtf16: [1, 2] },
    { seq: 532, type: "input", inputType: "insertReplacementText", data: null, value: "가나", selectionUtf16: [2, 2] },
    { seq: 534, type: "keydown", key: "1", code: "Digit1", keyCode: 49, value: "가나" },
    { seq: 536, type: "beforeinput", inputType: "insertText", data: "1", value: "가나", selectionUtf16: [2, 2] },
    { seq: 538, type: "input", inputType: "insertText", data: "1", value: "가나1", selectionUtf16: [3, 3] },
  ].map(event => Object.freeze({
    host: "plaintext",
    isComposing: false,
    isTrusted: true,
    ...event,
    ...(event.selectionUtf16 ? { selectionUtf16: Object.freeze(event.selectionUtf16) } : {}),
  }))),
});
