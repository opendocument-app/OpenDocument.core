// Plays every case of `out/cases.json` with real key and IME events on a
// page `make.py` rendered, connected to a host that acknowledges each
// transaction. Writes, per case, the save envelope, the transactions and
// what the page shows, for `replay.py`. Usage: node record.cjs [out.json]
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { run } = require("../pagination/browser.cjs");

const HERE = __dirname;
const cases = JSON.parse(fs.readFileSync(path.join(HERE, "out", "cases.json")));
const target = process.argv[2] || path.join(HERE, "recorded.json");

// Text beside the runs: it shows, but no operation names it, so a save loses it.
function stray() {
  const found = [];
  const walker = document.createTreeWalker(
    document.querySelector(".odr-text-flow"),
    NodeFilter.SHOW_TEXT,
  );
  while (walker.nextNode()) {
    const owner = walker.currentNode.parentElement.closest("[data-odr-id]");
    if (
      owner &&
      owner.matches("x-p") &&
      walker.currentNode.data.trim() !== ""
    ) {
      found.push(walker.currentNode.data);
    }
  }
  return found;
}

// What a page shows: per paragraph, its addressed runs joined where they
// look alike, with the marks the replay compares.
function snapshot() {
  const flow = document.querySelector(".odr-text-flow");
  return Array.from(flow.querySelectorAll("x-p")).map((paragraph) => {
    const runs = [];
    for (const run of paragraph.querySelectorAll("x-s[data-odr-id]")) {
      if (run.closest("x-p") !== paragraph || run.textContent === "") {
        continue;
      }
      const style = getComputedStyle(run);
      const shown = {
        text: run.textContent,
        bold: Number(style.fontWeight) >= 600,
        italic: style.fontStyle === "italic",
        link: run.closest("a") !== null,
      };
      const last = runs[runs.length - 1];
      if (
        last &&
        last.bold === shown.bold &&
        last.italic === shown.italic &&
        last.link === shown.link
      ) {
        last.text += shown.text;
      } else {
        runs.push(shown);
      }
    }
    return runs;
  });
}

// The caret, or a selection, at UTF-16 offsets into paragraphs' runs.
function place([paragraph, offset, endParagraph, endOffset]) {
  const paragraphs = document.querySelectorAll(".odr-text-flow x-p");
  const at = (index, wanted) => {
    const owner = paragraphs[index];
    const walker = document.createTreeWalker(owner, NodeFilter.SHOW_TEXT);
    let last = null;
    while (walker.nextNode()) {
      const node = walker.currentNode;
      if (!node.parentElement.closest("x-s[data-odr-id]")) {
        continue;
      }
      if (wanted <= node.data.length) {
        return [node, wanted];
      }
      wanted -= node.data.length;
      last = node;
    }
    return last ? [last, last.data.length] : [owner, 0];
  };
  const [anchor, anchorOffset] = at(paragraph, offset);
  const [focus, focusOffset] =
    endParagraph === undefined
      ? [anchor, anchorOffset]
      : at(endParagraph, endOffset);
  document.querySelector('[contenteditable="true"]').focus();
  window
    .getSelection()
    .setBaseAndExtent(anchor, anchorOffset, focus, focusOffset);
}

run(async ({ page }) => {
  const recorded = {};
  const client = await page.context().newCDPSession(page);
  for (const [name, steps] of Object.entries(cases)) {
    await page.goto(`http://127.0.0.1:8737/out/${name}.html`);
    await page.waitForFunction(() => window.odr && odr.editing);
    await page.evaluate(() => {
      odr.editing.enable();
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
    for (const step of steps) {
      if (step.at || step.select) {
        await page.evaluate(place, step.at || step.select);
      } else if (step.press) {
        await page.keyboard.press(step.press);
      } else if (step.type) {
        await page.keyboard.insertText(step.type);
      } else if (step.compose) {
        for (const text of step.compose) {
          await client.send("Input.imeSetComposition", {
            text,
            selectionStart: text.length,
            selectionEnd: text.length,
          });
        }
        await client.send("Input.insertText", { text: step.commit });
      } else if (step.call) {
        await page.evaluate(
          ([name, argument]) => odr.editing[name](argument),
          [step.call, step.argument],
        );
      }
      // a gesture's transaction goes out at the end of its task
      await page.evaluate(
        () => new Promise((resolve) => setTimeout(resolve, 10)),
      );
    }
    await page.evaluate(
      () => new Promise((resolve) => setTimeout(resolve, 50)),
    );
    recorded[name] = await page.evaluate(
      (snapshotSource) => ({
        envelope: JSON.parse(odr.editing.getOperations()),
        transactions: window.streamed,
        page: new Function(`return (${snapshotSource})()`)(),
      }),
      snapshot.toString(),
    );
    assert.deepEqual(await page.evaluate(stray), [], name);
    console.log(`${name}: ${recorded[name].transactions.length} transactions`);
  }
  fs.writeFileSync(target, JSON.stringify(recorded, null, 1) + "\n");
});
