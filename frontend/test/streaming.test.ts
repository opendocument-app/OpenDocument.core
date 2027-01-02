import assert from "node:assert/strict";
import { test } from "node:test";

import "./base.ts";
import { caretAfter, moved } from "../src/editing/session/selection.ts";
import type { MovePosition } from "../src/editing/session/selection.ts";
import { sentLog } from "../src/editing/session/sent-log.ts";
import { Streaming } from "../src/editing/session/streaming.ts";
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
      const name = ops.map((op) => op.name).join();
      events.push("apply " + name);
      sent.applied(() => {
        events.push("back again " + name);
      });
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
  const own = new Map<number, Op[]>();
  const remember = (transaction: number, name: string) => {
    const op = { op: "edit", name };
    own.set(transaction, (own.get(transaction) ?? []).concat(op));
    sent.remember(transaction, [op], () => {
      events.push("back " + name);
    });
  };
  /// Another's edit lands, @p before each transaction as named there.
  const lands = (name: string, before: Record<number, string>) => {
    for (const transaction of Object.keys(before).map(Number)) {
      sent.rebase({
        transaction,
        ops: own.get(transaction) ?? [{ op: "deleteRows" }],
        remote: [{ op: "edit", name: before[transaction] }],
      });
    }
    sent.applied(() => {
      events.push("back " + name);
    });
  };
  return { sent, events, remember, lands };
}

test("a refusal takes back the newest first, and nothing answered", () => {
  const { sent, events, remember } = log();
  remember(1, "a");
  remember(2, "b");
  remember(3, "c");
  sent.acknowledged(1);
  assert.equal(sent.rollback(2), true);
  assert.deepEqual(events, ["back c", "back b", "moved c,b"]);
});

test("the page takes another's edit again without what it takes back", () => {
  const { sent, events, remember, lands } = log();
  remember(1, "a");
  remember(1, "b");
  remember(2, "c");
  lands("x", { 1: "x1", 2: "x2" });
  sent.acknowledged(1);
  lands("y", { 2: "y2" });
  remember(3, "d");
  events.length = 0;
  assert.equal(sent.rollback(2), true);
  assert.deepEqual(events, [
    "back d",
    "back y",
    "back x",
    "back c",
    "apply x2",
    "apply y2",
    "moved d,c",
  ]);
});

test("a refusal leaves what is before it", () => {
  const { sent, events, remember, lands } = log();
  remember(1, "a");
  remember(2, "b");
  lands("x", { 1: "x1", 2: "x2" });
  events.length = 0;
  sent.rollback(2);
  assert.deepEqual(events, ["back x", "back b", "apply x2", "moved b"]);
  events.length = 0;
  sent.rollback(1);
  assert.deepEqual(events, ["back again x2", "back a", "apply x1", "moved a"]);
});

test("an op without an inverse is taken back past another's edit", () => {
  const { sent, events, lands } = log();
  sent.remember(1, [{ op: "deleteRows" }], () => {
    events.push("back rows");
  });
  lands("x", { 1: "x1" });
  events.length = 0;
  assert.equal(sent.drop(1), null);
  assert.equal(sent.rollback(1), true);
  assert.deepEqual(events, ["back x", "back rows", "apply x1"]);
});

test("another's edit goes ahead of what is unanswered", () => {
  const { sent, events, remember, lands } = log();
  remember(1, "a");
  remember(2, "b");
  lands("x", { 1: "x1", 2: "x2" });
  sent.rebase({
    transaction: 1,
    ops: [{ op: "edit", name: "a1" }],
    remote: [{ op: "edit", name: "y1" }],
  });
  events.length = 0;
  assert.deepEqual(sent.reorder(), { taken: true, lost: null });
  assert.deepEqual(events, [
    "back x",
    "back b",
    "back a",
    "apply x1",
    "apply y1",
    "apply a1",
    "apply b",
  ]);
  events.length = 0;
  sent.rollback(2);
  assert.deepEqual(events, ["back again b", "moved b"]);
  events.length = 0;
  sent.rollback(1);
  assert.deepEqual(events, ["back again a1", "moved a1"]);
});

test("what does not go after another's edit is gone", () => {
  const takes = new Set(["x", "a"]);
  const sent = sentLog(
    invert,
    ([op]) => takes.has(op.name),
    () => {},
  );
  ["a", "b", "c"].forEach((name, i) => {
    const op = { op: "edit", name };
    sent.remember(i + 1, [op], () => {});
    sent.rebase({
      transaction: i + 1,
      ops: [op],
      remote: [{ op: "", name: "x" }],
    });
  });
  assert.deepEqual(sent.reorder(), { taken: true, lost: 2 });
  assert.deepEqual(sent.unanswered(), [{ op: "edit", name: "a" }]);
});

test("only what leaves the elements in place is dropped on its own", () => {
  const dropped = (op: string) => {
    const same = (each: Op) => each;
    const sent = sentLog(
      same,
      () => true,
      () => {},
    );
    sent.remember(1, [{ op }], () => {});
    return sent.drop(1) !== null;
  };
  assert.ok(["insertText", "setCell", "setParagraphStyle"].every(dropped));
  assert.ok(!["restoreElement", "setParagraphList"].some(dropped));
});

test("the ops of a transaction are what they became", () => {
  const { sent, events, remember } = log();
  remember(1, "a");
  remember(1, "b");
  const now: Op[] = [{ op: "edit", name: "c" }];
  sent.rebase({ transaction: 1, ops: now, remote: [] });
  assert.deepEqual(sent.unanswered(), now);
  assert.deepEqual(events, ["a,b now c"]);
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

test("a host may end the connection where it hears of a lost edit", () => {
  const sent = { id: 2, ops: [{ op: "setText" }] };
  const outbox = {
    session: {
      transform: () => ({ ops: [{ op: "setText" }] }),
      inFlight: { id: 1, ops: [{ op: "setText" }] } as object | null,
      queue: [sent],
      refused: [] as number[],
    } as object | null,
    flush() {},
    unanswered: () => [{ id: 1, ops: [{ op: "setText" }] }, sent],
    send: () => assert.ok(outbox.session !== null),
  };
  const heard: unknown[] = [];
  const streaming = new Streaming({
    outbox,
    editor: {
      drop: () => [{ op: "setText" }],
      applyRemote: () => false,
      reorder: () => ({ taken: true, lost: 2 }),
    },
    presence: { movePeers() {} },
    callbacks: {
      refuse(reason: string) {
        heard.push(reason);
        outbox.session = null;
      },
    },
    changed() {},
  } as unknown as ConstructorParameters<typeof Streaming>[0]);
  assert.equal(streaming.receive({ type: "refuse", id: 1 }), true);
  assert.deepEqual(heard, ["EditConflict"]);
});
