// When a document is laid out to its width again.

import assert from "node:assert/strict";
import { test } from "node:test";
import { Room } from "../src/base/port.ts";

/// A column 300 wide, whose scroll bar takes 15.
function column() {
  const port = { bar: 0, outer: 300 };
  return { port, room: new Room(port, () => port.outer - port.bar) };
}

test("a scroll bar that comes takes from the room", () => {
  const { port, room } = column();
  assert.equal(room.changed, false);
  port.bar = 15;
  assert.equal(room.changed, true);
});

test("one that goes gives nothing back, or it would come again", () => {
  const { port, room } = column();
  port.bar = 15;
  room.take();
  port.bar = 0;
  assert.equal(room.changed, false);
  port.bar = 15;
  assert.equal(room.changed, false);
});

test("the column itself does, whatever its scroll bar does", () => {
  const { port, room } = column();
  port.bar = 15;
  room.take();
  port.outer = 340;
  assert.equal(room.changed, true);
  port.bar = 0;
  assert.equal(room.changed, true);
  port.outer = 260;
  assert.equal(room.changed, true);
});
