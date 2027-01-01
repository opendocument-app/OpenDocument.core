import assert from "node:assert/strict";
import { test } from "node:test";

import { caretAfter, moved } from "../src/editing/session/selection.ts";
import type { MovePosition } from "../src/editing/session/selection.ts";
import { sentLog } from "../src/editing/session/sent-log.ts";
import { touches } from "../src/editing/strokes.ts";
import type { Op } from "../src/odr.ts";

const invert = (op: Op): Op | null =>
  op.op === "deleteRows" ? null : { op: "undo", of: op.name };

function log() {
  const events: string[] = [];
  const names = (ops: Op[]) => ops.map((op) => op.of).join();
  const sent = sentLog(
    invert,
    (ops) => {
      events.push("apply " + names(ops));
      return true;
    },
    (ops) => {
      events.push("moved " + names(ops));
    },
    (before, now) => {
      events.push(
        before.map((op) => op.name) + " now " + now.map((op) => op.name),
      );
    },
  );
  const remember = (transaction: number, name: string) => {
    sent.remember(transaction, [{ op: "edit", name }], () => {
      events.push("back " + name);
    });
  };
  return { sent, events, remember };
}

test("a refusal takes back the newest first, and nothing answered", () => {
  const { sent, events, remember } = log();
  remember(1, "a");
  remember(2, "b");
  remember(3, "c");
  sent.acknowledged(1);
  assert.equal(sent.rollback([1, 2, 3]), true);
  assert.deepEqual(events, ["back c", "moved c", "back b", "moved b"]);
});

test("past another's edit a transaction is taken back by its inverse", () => {
  const { sent, events, remember } = log();
  remember(1, "a");
  remember(1, "b");
  sent.rebase({ transaction: 1, ops: [{ op: "edit", name: "c" }] });
  assert.deepEqual(sent.unanswered(), [{ op: "edit", name: "c" }]);
  assert.equal(sent.rollback([1]), true);
  assert.deepEqual(events, ["a,b now c", "apply c", "moved c"]);
});

test("an op without an inverse cannot be taken back past another's edit", () => {
  const { sent } = log();
  sent.remember(1, [{ op: "deleteRows" }], () => {});
  sent.rebase({ transaction: 1, ops: [{ op: "deleteRows" }] });
  assert.equal(sent.rollback([1]), false);
});

test("an element is put in until its transaction is answered", () => {
  const { sent } = log();
  sent.remember(1, [{ op: "insertRun", id: "7:1" }], () => {});
  sent.remember(2, [{ op: "insertText", id: "7:2" }], () => {});
  assert.equal(sent.inserted("7:1"), true);
  assert.equal(sent.inserted("7:2"), false);
  sent.acknowledged(1);
  assert.equal(sent.inserted("7:1"), false);
});

const ops: Op[] = [{ op: "insertText", id: 1, offset: 2, text: "x" }];
const never = () => false;

test("the edges of a selection do not take in what is typed at them", () => {
  const grows: boolean[] = [];
  const move: MovePosition = (position, _, movesWithInsert) => {
    grows.push(movesWithInsert);
    return position;
  };
  const at = (anchor: number, focus: number) => ({
    ranges: [
      {
        anchor: { element: 1, offset: anchor },
        focus: { element: 1, offset: focus },
      },
    ],
  });
  moved(at(2, 5), ops, move, never);
  moved(at(5, 2), ops, move, never);
  moved(at(2, 2), ops, move, never);
  assert.deepEqual(grows, [true, false, false, true, false, false]);
});

test("a selection goes with its frame, and without a transform", () => {
  const frame = { frame: 1 };
  assert.equal(
    moved(frame, ops, () => null, never),
    null,
  );
  assert.equal(moved(frame, ops, null, never), null);
  assert.equal(moved(frame, [], null, never), frame);
});

test("cells move with their sheet", () => {
  const move: MovePosition = (position) =>
    "row" in position
      ? { ...position, row: position.row + 1, sheet: position.sheet + 1 }
      : position;
  const cell = { column: 0, row: 3 };
  const next = { column: 0, row: 4 };
  assert.deepEqual(
    moved(
      { sheet: 1, ranges: [{ anchor: cell, focus: cell }] },
      ops,
      move,
      never,
    ),
    { sheet: 2, ranges: [{ anchor: next, focus: next }] },
  );
});

test("a caret follows the last op, a plain file's without an element", () => {
  const at = { element: 1, offset: 3 };
  assert.deepEqual(caretAfter(ops), { ranges: [{ anchor: at, focus: at }] });
  const plain = { offset: 4 };
  assert.deepEqual(caretAfter([{ op: "deleteText", offset: 4, text: "ab" }]), {
    ranges: [{ anchor: plain, focus: plain }],
  });
  assert.equal(caretAfter([{ op: "setTextStyle", id: 1 }]), null);
});

test("the eraser reaches a line on its way, not past its ends", () => {
  const from = { x: 0, y: 0 };
  const to = { x: 100, y: 0 };
  assert.ok(touches([{ x: 50, y: 8 }], from, to));
  assert.ok(!touches([{ x: 50, y: 9 }], from, to));
  assert.ok(!touches([{ x: 109, y: 0 }], from, to));
  assert.ok(touches([{ x: 5, y: 5 }], from, from));
});
