// A connected page against make-demo.py's core-rendered HTML: native typing,
// Enter, Backspace, a mark, undo and redo, each streamed as a transaction the
// host acknowledges. Writes what went out and what the page shows, for
// replay-stream.py to apply through a core edit session.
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
  await doc.waitForFunction(() => window.odr && odr.documentView);
  await doc.evaluate(() => {
    window.streamed = [];
    let revision = 0;
    odr.editing.connect({
      client: 1,
      revision: 0,
      submit(message) {
        window.streamed.push(message);
        // a session that takes everything, answering after the task
        setTimeout(() =>
          odr.editing.receive({ type: "ack", id: message.id, revision: ++revision }),
        );
      },
    });
  });
  const caretAt = (paragraph, offset) =>
    doc.evaluate(
      ([paragraph, offset]) => {
        const run = odr.documentView.source.querySelectorAll("x-p")[paragraph]
          .querySelector("x-s[data-odr-id]");
        document.body.focus();
        odr.documentView.restore({
          anchor: { element: run, offset },
          focus: { element: run, offset },
        });
      },
      [paragraph, offset],
    );
  const settle = () => doc.evaluate(() => new Promise((r) => setTimeout(r, 20)));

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
    const run = odr.documentView.source.querySelectorAll("x-p")[0]
      .querySelector("x-s[data-odr-id]");
    odr.documentView.restore({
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

  const snapshot = await doc.evaluate(() => ({
    transactions: window.streamed,
    revision: odr.editing.revision(),
    paragraphs: Array.from(odr.documentView.source.querySelectorAll("x-p")).map(
      (p) => p.textContent,
    ),
    runs: Array.from(
      odr.documentView.source.querySelectorAll("x-s[data-odr-id]"),
    ).map((run) => ({
      text: run.textContent,
      bold: getComputedStyle(run).fontWeight === "700",
    })),
  }));
  assert.equal(snapshot.revision, snapshot.transactions.length);
  assert(snapshot.transactions.some((t) => t.ops.some((op) => op.op === "splitParagraph")));
  assert(snapshot.transactions.some((t) => t.ops.some((op) => op.op === "mergeParagraph")));
  fs.writeFileSync(process.argv[2], JSON.stringify(snapshot));
  console.log(
    "PASS " + snapshot.transactions.length + " transactions streamed and acknowledged",
  );
});
