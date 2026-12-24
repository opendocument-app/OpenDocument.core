// A connected page against make-demo.py's core-rendered HTML: native typing,
// Enter, Backspace, a mark, undo and redo, each streamed as a transaction the
// host acknowledges, and one of another participant's pushed in. Writes what
// went out and what the page shows, for replay-stream.py to apply through a
// core edit session.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const { run } = require("./browser.cjs");
run(async ({ page }) => {
  await page.goto("http://127.0.0.1:8735/demo.html");
  await page.waitForFunction(() => !document.getElementById("split").disabled);
  await page.click("#edit");
  const doc = page
    .frames()
    .find((frame) => frame.url().includes("demo-document"));
  await doc.waitForFunction(
    () => window.odr && odrFrontend.home.parts.documentView,
  );
  await doc.evaluate(() => {
    window.streamed = [];
    let revision = 0;
    odr.editing.connect({
      client: 1,
      revision: 0,
      submit(message) {
        if (message.type === "presence") {
          return;
        }
        window.streamed.push(message);
        // a session that takes everything, answering after the task
        setTimeout(() =>
          odr.editing.receive({
            type: "ack",
            id: message.id,
            revision: ++revision,
          }),
        );
      },
    });
  });
  const caretAt = (paragraph, offset) =>
    doc.evaluate(
      ([paragraph, offset]) => {
        const run = odrFrontend.home.parts.documentView.source
          .querySelectorAll("x-p")
          [paragraph].querySelector("x-s[data-odr-id]");
        document.body.focus();
        odrFrontend.home.parts.documentView.restore({
          anchor: { element: run, offset },
          focus: { element: run, offset },
        });
      },
      [paragraph, offset],
    );
  const settle = () =>
    doc.evaluate(() => new Promise((r) => setTimeout(r, 20)));

  await caretAt(0, 2);
  await page.keyboard.insertText("😀 ");
  await page.keyboard.insertText("x");
  await settle();
  await caretAt(1, 30);
  await page.keyboard.press("Enter");
  await page.keyboard.insertText("New opening. ");
  await settle();
  await caretAt(2, 0);
  await page.keyboard.press("Backspace");
  await settle();
  await doc.evaluate(() => {
    const run = odrFrontend.home.parts.documentView.source
      .querySelectorAll("x-p")[0]
      .querySelector("x-s[data-odr-id]");
    odrFrontend.home.parts.documentView.restore({
      anchor: { element: run, offset: 0 },
      focus: { element: run, offset: 1 },
    });
    if (!odr.editing.format({ bold: true })) throw new Error("format refused");
  });
  await settle();
  await doc.evaluate(() => odr.editing.undo());
  await settle();
  await doc.evaluate(() => odr.editing.redo());
  await settle();
  await caretAt(0, 0);
  await page.keyboard.press("Delete");
  await settle();
  await doc.evaluate(() => odr.editing.undo());
  await settle();

  // another participant's transaction, pushed while nothing is unanswered
  const pushed = await doc.evaluate(() => {
    const run = odrFrontend.home.parts.documentView.source.querySelector(
      "x-p x-s[data-odr-id]",
    );
    const name = run.getAttribute("data-odr-id");
    const id = /^[0-9]+$/.test(name) ? Number(name) : name;
    const message = {
      type: "transaction",
      revision: odr.editing.revision() + 1,
      ops: [{ op: "insertText", id: id, offset: 0, text: "@" }],
    };
    const taken = odr.editing.receive(message);
    window.streamed.push({
      type: "transaction",
      base: message.revision - 1,
      version: 3,
      ops: message.ops,
    });
    return {
      taken,
      source: run.textContent,
      shown: Array.from(
        document.querySelectorAll('[data-odr-source-id="' + name + '"]'),
      )
        .map((node) => node.textContent)
        .join(""),
    };
  });
  assert(pushed.taken, "the page takes a pushed transaction");
  assert(pushed.source.startsWith("@"), pushed.source);
  assert.equal(pushed.shown, pushed.source);

  const snapshot = await doc.evaluate(() => ({
    transactions: window.streamed,
    revision: odr.editing.revision(),
    paragraphs: Array.from(
      odrFrontend.home.parts.documentView.source.querySelectorAll("x-p"),
    ).map((p) => p.textContent),
    runs: Array.from(
      odrFrontend.home.parts.documentView.source.querySelectorAll(
        "x-s[data-odr-id]",
      ),
    ).map((run) => ({
      text: run.textContent,
      bold: getComputedStyle(run).fontWeight === "700",
    })),
  }));
  assert.equal(snapshot.revision, snapshot.transactions.length);
  assert(
    snapshot.transactions.some((t) =>
      t.ops.some((op) => op.op === "splitParagraph"),
    ),
  );
  assert(
    snapshot.transactions.some((t) =>
      t.ops.some((op) => op.op === "mergeParagraph"),
    ),
  );
  fs.writeFileSync(process.argv[2], JSON.stringify(snapshot));
  console.log(
    "PASS " +
      snapshot.transactions.length +
      " transactions streamed and acknowledged",
  );
});
