# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.
"""Independent D01 value model for printable ASCII and LF, using stdlib only.

Each content API call is one transaction/Undo unit. A tuple of edits uses
sequential coordinates and commits only its final bytes. Net-no-op returns the
original value, including its view, clipboard, revision and redo. History
restores content identity, then clamps the current view; it does not record
caret history. Horizontal selection collapse consumes the first movement.

IDs are model-local labels, not assumed production counters. Limits are
harness refusal budgets, not an oracle for production history eviction.
App transaction mapping, shared views and Unicode/CRLF/tabs are deferred.
See docs/handoff/2026-10-03-turbo-testing-model.md.
"""
from __future__ import annotations

from dataclasses import dataclass, field, replace

MAX_BYTES = 4096
MAX_EDITS = 64
MAX_HISTORY = 128
MAX_VERSIONS = 256
MAX_ID = (1 << 64) - 1


class ModelRefusal(ValueError):
    """Invalid, stale or over-budget request; the input value is unchanged."""


def _number(value, maximum=MAX_ID, minimum=0):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ModelRefusal("integer request outside its bounds")
    return value


def _text(value, maximum=MAX_BYTES):
    if type(value) is not bytes or len(value) > maximum:
        raise ModelRefusal("text type or byte budget")
    if any(byte != 10 and not 32 <= byte <= 126 for byte in value):
        raise ModelRefusal("text is outside printable ASCII/LF")
    return value


def _flag(value):
    if type(value) is not bool:
        raise ModelRefusal("boolean request required")
    return value


@dataclass(frozen=True)
class Edit:
    start: int
    end: int
    insert: bytes


@dataclass(frozen=True)
class Version:
    text: bytes
    state_id: int


@dataclass(frozen=True)
class Snapshot:
    text: bytes
    document_id: int
    generation: int
    revision: int
    state_id: int
    cursor: int
    anchor: int
    clipboard: bytes
    _origin: object = field(repr=False)


@dataclass(frozen=True)
class SaveTicket:
    request_id: int
    snapshot: Snapshot


@dataclass(frozen=True)
class Document:
    text: bytes = b""
    document_id: int = 1
    generation: int = 1
    revision: int = 0
    state_id: int = 0
    cursor: int = 0
    anchor: int = 0
    clipboard: bytes = b""
    preferred_column: int | None = None
    max_bytes: int = MAX_BYTES
    max_history: int = MAX_HISTORY
    _saved_state_id: int | None = None
    _issued_state: int | None = None
    _undo: tuple[Version, ...] = ()
    _redo: tuple[Version, ...] = ()
    _known: tuple[Version, ...] = ()
    _last_save_request: int = 0
    _pending_save: SaveTicket | None = None
    _origin: object = field(default_factory=object, repr=False)

    def __post_init__(self):
        _number(self.max_bytes, MAX_BYTES)
        _number(self.max_history, MAX_HISTORY)
        _text(self.text, self.max_bytes)
        _text(self.clipboard)
        _number(self.document_id, minimum=1)
        _number(self.generation, minimum=1)
        _number(self.revision)
        _number(self.state_id)
        _number(self.cursor, len(self.text))
        _number(self.anchor, len(self.text))
        if self.preferred_column is not None:
            _number(self.preferred_column, MAX_BYTES)
        if self._saved_state_id is None:
            object.__setattr__(self, "_saved_state_id", self.state_id)
        if self._issued_state is None:
            object.__setattr__(self, "_issued_state", self.state_id)
        if not self._known:
            object.__setattr__(self, "_known", (self._version,))

    @classmethod
    def create(cls, text=b"", *, document_id=1, generation=1, revision=0,
               state_id=0, max_bytes=MAX_BYTES, max_history=MAX_HISTORY):
        return cls(text=text, document_id=document_id, generation=generation,
                   revision=revision, state_id=state_id, max_bytes=max_bytes,
                   max_history=max_history)

    @property
    def _version(self):
        return Version(self.text, self.state_id)

    @property
    def selection(self):
        return min(self.cursor, self.anchor), max(self.cursor, self.anchor)

    @property
    def dirty(self):
        return self.state_id != self._saved_state_id

    @property
    def can_undo(self):
        return bool(self._undo)

    @property
    def can_redo(self):
        return bool(self._redo)

    def snapshot(self):
        return Snapshot(self.text, self.document_id, self.generation,
                        self.revision, self.state_id, self.cursor, self.anchor,
                        self.clipboard, self._origin)

    def _apply(self, edits, base_revision, cursor, anchor):
        if base_revision is not None:
            if _number(base_revision) != self.revision:
                raise ModelRefusal("stale base revision")
        if type(edits) is not tuple or len(edits) > MAX_EDITS:
            raise ModelRefusal("bounded tuple of edits required")
        text = self.text
        for edit in edits:
            if type(edit) is not Edit:
                raise ModelRefusal("edit record required")
            start = _number(edit.start, len(text))
            end = _number(edit.end, len(text), start)
            inserted = _text(edit.insert)
            if len(text) - (end - start) + len(inserted) > self.max_bytes:
                raise ModelRefusal("document byte budget")
            text = text[:start] + inserted + text[end:]
        if text == self.text:
            return self
        if len(self._undo) >= self.max_history or len(self._known) >= MAX_VERSIONS:
            raise ModelRefusal("retained model history budget")
        if self.revision == MAX_ID or self._issued_state == MAX_ID:
            raise ModelRefusal("revision or state label exhausted")
        next_state = self._issued_state + 1
        return replace(self, text=text, revision=self.revision + 1,
                       state_id=next_state, _issued_state=next_state,
                       cursor=min(cursor, len(text)), anchor=min(anchor, len(text)),
                       preferred_column=None, _undo=self._undo + (self._version,),
                       _redo=(), _known=self._known + (Version(text, next_state),))

    def transaction(self, edits, *, base_revision=None):
        """One whole-batch Undo unit; clamp existing positions without rebasing."""
        return self._apply(edits, base_revision, self.cursor, self.anchor)

    def insert(self, text):
        inserted = _text(text)
        start, end = self.selection
        caret = start + len(inserted)
        return self._apply((Edit(start, end, inserted),), None, caret, caret)

    def delete_forward(self):
        start, end = self.selection
        if start == end:
            if end == len(self.text):
                return self
            end += 1
        return self._apply((Edit(start, end, b""),), None, start, start)

    def backspace(self):
        start, end = self.selection
        if start == end:
            if not start:
                return self
            start -= 1
        return self._apply((Edit(start, end, b""),), None, start, start)

    def move_to(self, position, *, extend=False):
        target = _number(position, len(self.text))
        _flag(extend)
        return replace(self, cursor=target, anchor=self.anchor if extend else target,
                       preferred_column=None)

    def select(self, anchor, cursor):
        return replace(self, anchor=_number(anchor, len(self.text)),
                       cursor=_number(cursor, len(self.text)), preferred_column=None)

    def navigate(self, direction, *, extend=False, count=1):
        commands = ("left", "right", "up", "down", "home", "end",
                    "document_start", "document_end")
        if type(direction) is not str or direction not in commands:
            raise ModelRefusal("unknown navigation command")
        _flag(extend)
        _number(count, MAX_BYTES)
        if not count:
            return self
        rows = self.text.split(b"\n")
        row = self.text[:self.cursor].count(b"\n")
        start = sum(len(line) + 1 for line in rows[:row])
        column = self.cursor - start
        preferred = None
        if direction in ("left", "right"):
            sign = -1 if direction == "left" else 1
            origin = self.cursor
            if self.cursor != self.anchor and not extend:
                origin = self.selection[0 if sign < 0 else 1]
                count -= 1
            target = min(max(origin + sign * count, 0), len(self.text))
        elif direction in ("up", "down"):
            preferred = column if self.preferred_column is None else self.preferred_column
            sign = -1 if direction == "up" else 1
            destination = min(max(row + sign * count, 0), len(rows) - 1)
            target = sum(len(line) + 1 for line in rows[:destination])
            target += min(preferred, len(rows[destination]))
        elif direction == "home":
            target = start
        elif direction == "end":
            target = start + len(rows[row])
        else:
            target = 0 if direction == "document_start" else len(self.text)
        return replace(self, cursor=target, anchor=self.anchor if extend else target,
                       preferred_column=preferred)

    def copy(self):
        start, end = self.selection
        return self if start == end else replace(self, clipboard=self.text[start:end])

    def cut(self):
        start, end = self.selection
        if start == end:
            return self
        clipboard = self.text[start:end]
        edited = self._apply((Edit(start, end, b""),), None, start, start)
        return replace(edited, clipboard=clipboard)

    def paste(self):
        return self.insert(self.clipboard) if self.clipboard else self

    def _history(self, redo):
        available = self._redo if redo else self._undo
        if not available:
            raise ModelRefusal("history unavailable")
        if self.revision == MAX_ID:
            raise ModelRefusal("revision exhausted")
        target = available[-1]
        undo = self._undo + (self._version,) if redo else self._undo[:-1]
        forward = self._redo[:-1] if redo else self._redo + (self._version,)
        return replace(self, text=target.text, state_id=target.state_id,
                       revision=self.revision + 1, _undo=undo, _redo=forward,
                       cursor=min(self.cursor, len(target.text)),
                       anchor=min(self.anchor, len(target.text)), preferred_column=None)

    def undo(self):
        return self._history(False)

    def redo(self):
        return self._history(True)

    def _validate_snapshot(self, snapshot):
        if type(snapshot) is not Snapshot:
            raise ModelRefusal("owned model snapshot required")
        _text(snapshot.text)
        _text(snapshot.clipboard)
        _number(snapshot.document_id, minimum=1)
        _number(snapshot.generation, minimum=1)
        _number(snapshot.state_id)
        _number(snapshot.revision)
        _number(snapshot.cursor, len(snapshot.text))
        _number(snapshot.anchor, len(snapshot.text))
        if (snapshot._origin is not self._origin or
                snapshot.document_id != self.document_id or
                snapshot.generation != self.generation or
                Version(snapshot.text, snapshot.state_id) not in self._known):
            raise ModelRefusal("stale or foreign save identity")

    def begin_save(self, snapshot, request_id):
        request = _number(request_id, minimum=1)
        self._validate_snapshot(snapshot)
        if request <= self._last_save_request:
            raise ModelRefusal("stale save request")
        ticket = SaveTicket(request, snapshot)
        return replace(self, _last_save_request=request, _pending_save=ticket), ticket

    def complete_save(self, ticket, *, succeeded):
        _flag(succeeded)
        if type(ticket) is not SaveTicket or self._pending_save is None:
            raise ModelRefusal("superseded or consumed save decision")
        _number(ticket.request_id, minimum=1)
        self._validate_snapshot(ticket.snapshot)
        if ticket != self._pending_save:
            raise ModelRefusal("superseded or consumed save decision")
        saved = ticket.snapshot.state_id if succeeded else self._saved_state_id
        return replace(self, _saved_state_id=saved, _pending_save=None)
