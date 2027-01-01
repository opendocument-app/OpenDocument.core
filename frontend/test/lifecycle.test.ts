// Creating and destroying a document, with a root that is no DOM element.

import assert from "node:assert/strict";
import { test } from "node:test";
import { Registry } from "../src/base/lifecycle.ts";
import type { Context } from "../src/base/lifecycle.ts";
import type { Page } from "../src/odr.ts";

function root(...inside: unknown[]) {
  const target = new EventTarget() as unknown as HTMLElement;
  target.contains = (other) => other === target || inside.includes(other);
  Object.defineProperty(target, "classList", {
    value: { contains: () => false, add() {}, remove() {} },
  });
  return target;
}

const api = (members = {}) => members as unknown as Page;

test("a document takes the features defined before and after it", () => {
  const registry = new Registry();
  const log: string[] = [];
  registry.define({ name: "a", install: () => log.push("a") });
  registry.create(root(), api());
  registry.define({ name: "b", install: () => log.push("b") });
  registry.define({ name: "a", install: () => log.push("again") });
  assert.deepEqual(log, ["a", "b"]);
});

test("destroy ends what a feature started, the last first", () => {
  const registry = new Registry();
  const log: string[] = [];
  let context!: Context;
  registry.define({
    name: "a",
    install(given) {
      context = given;
      given.listen(given.root, "click", () => log.push("click"));
      given.timeout(() => log.push("timeout"), 0);
      given.own(() => log.push("first"));
      given.own(() => log.push("second"));
      given.api.setPage = () => true;
    },
  });
  const element = root();
  const members = api({ hostOrigin: "x", onReady: () => log.push("ready") });
  registry.create(element, members);
  element.dispatchEvent(new Event("click"));
  context.destroy();
  context.destroy();
  element.dispatchEvent(new Event("click"));
  context.emit("onReady", null!);
  assert.deepEqual(log, ["click", "second", "first"]);
  assert.deepEqual(Object.keys(members), ["hostOrigin", "onReady", "destroy"]);

  context.own(() => log.push("late"));
  context.listen(element, "click", () => log.push("late click"));
  element.dispatchEvent(new Event("click"));
  assert.equal(log.pop(), "late");
  return new Promise<void>((resolve) => setTimeout(resolve, 5)).then(() =>
    assert.equal(log.length, 3),
  );
});

test("what called the host back goes on after destroy", () => {
  const registry = new Registry();
  let context!: Context;
  let after = 0;
  let calls = 0;
  registry.define({
    name: "a",
    install(given) {
      context = given;
      given.scriptApi.setPage = () => {
        given.emit("onPageChange", null!);
        after = given.scriptApi.getPageCount();
        given.emit("onPageChange", null!);
        return true;
      };
      given.scriptApi.getPageCount = () => 3;
    },
  });
  const members = api({
    onPageChange() {
      ++calls;
      context.destroy();
    },
  });
  registry.create(root(), members);
  members.setPage(1);
  assert.equal(after, 3);
  assert.equal(calls, 1);
  assert.equal(members.setPage, undefined);
});

test("a document destroyed as it is created takes no more features", () => {
  const registry = new Registry();
  const log: string[] = [];
  registry.define({ name: "a", install: (c) => c.emit("onReady", null!) });
  registry.define({ name: "b", install: () => log.push("b") });
  const members = api({
    onReady(this: Page) {
      this.destroy();
    },
  });
  assert.ok(registry.create(root(), members).ended);
  assert.deepEqual(log, []);
});

test("what stopped early is not stopped again", () => {
  const context = new Registry().create(root(), api());
  let count = 0;
  const stop = context.own(() => ++count);
  stop();
  stop();
  context.destroy();
  assert.equal(count, 1);
});

test("every cleanup runs where one throws", () => {
  const context = new Registry().create(root(), api());
  let ran = false;
  context.own(() => (ran = true));
  context.own(() => {
    throw new Error("broken");
  });
  assert.throws(() => context.destroy(), /broken/);
  assert.ok(ran);
});

test("a root holds one document at a time", () => {
  const registry = new Registry();
  const inner = root();
  const outer = root(inner);
  const context = registry.create(inner, api());
  assert.throws(() => registry.create(inner, api()));
  assert.throws(() => registry.create(outer, api()));
  registry.create(root(), api());
  context.destroy();
  registry.create(outer, api());
});

test("a feature that fails leaves no document behind", () => {
  const registry = new Registry();
  let ended = 0;
  let fail = true;
  registry.define({ name: "a", install: (c) => c.own(() => ++ended) });
  registry.define({
    name: "b",
    install() {
      if (fail) throw new Error("broken");
    },
  });
  const element = root();
  assert.throws(() => registry.create(element, api()), /broken/);
  assert.equal(ended, 1);
  fail = false;
  registry.create(element, api());
});

test("a cleanup that throws does not hide why a feature failed", () => {
  const registry = new Registry();
  registry.define({
    name: "a",
    install(context) {
      context.own(() => {
        throw new Error("cleanup");
      });
      throw new Error("install");
    },
  });
  assert.throws(() => registry.create(root(), api()), /install/);
});

test("destroy cancels the frames that did not run yet", () => {
  const registry = new Registry();
  const queued: (() => void)[] = [];
  const canceled: number[] = [];
  Object.assign(globalThis, {
    requestAnimationFrame: (work: () => void) => queued.push(work),
    cancelAnimationFrame: (id: number) => canceled.push(id),
  });
  let context!: Context;
  registry.define({
    name: "a",
    install(given) {
      context = given;
      given.frame(() => {});
      given.frame(() => {});
    },
  });
  registry.create(root(), api());
  queued[0]();
  canceled.length = 0;
  context.destroy();
  assert.deepEqual(canceled, [2]);
});
