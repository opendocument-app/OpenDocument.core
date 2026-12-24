const assert = require("node:assert/strict");
const { chromium, firefox } = require(
  process.env.PLAYWRIGHT_MODULE || "playwright",
);
(async () => {
  const engine = process.env.BROWSER === "firefox" ? firefox : chromium;
  const browser = await engine.launch({
    headless: true,
    executablePath: process.env.BROWSER_EXECUTABLE || undefined,
  });
  try {
    const page = await browser.newPage();
    const errors = [];
    page.on("pageerror", (error) => errors.push(error.message));
    await page.goto("http://127.0.0.1:8756/fixture.html");
    await page.waitForFunction(() => window.odr && odr.editing.isEnabled());
    const initial = await page.evaluate(
      () => document.querySelector('[data-odr-id="2"]').textContent,
    );
    async function select(start, end = start) {
      await page.evaluate(
        ([start, end]) => {
          const run = document.querySelector('[data-odr-id="1"]');
          document.body.focus();
          odrFrontend.home.parts.documentView.restore({
            anchor: { element: run, offset: start },
            focus: { element: run, offset: end },
          });
        },
        [start, end],
      );
    }
    async function text() {
      const state = await page.evaluate(() => ({
        source:
          odrFrontend.home.parts.documentView.source.querySelector("x-p")
            .textContent,
        shown: Array.from(
          document.querySelectorAll('#projection [data-odr-source-id="1"]'),
        )
          .map((n) => n.textContent)
          .join(""),
      }));
      assert.equal(state.shown, state.source);
      return state.source;
    }
    assert.equal(await text(), initial);
    await select(8);
    await page.keyboard.type("X");
    assert.equal(await text(), initial.slice(0, 8) + "X" + initial.slice(8));
    const ops = await page.evaluate(() => JSON.parse(odr.generateDiff()).ops);
    assert.equal(ops.length, 1);
    assert.equal(ops[0].op, "insertText");
    assert.equal(ops[0].offset, 8);
    assert.equal(ops[0].text, "X");
    await page.evaluate(() => odr.editing.undo());
    assert.equal(await text(), initial);
    await page.evaluate(() => odr.editing.redo());
    assert.equal(await text(), initial.slice(0, 8) + "X" + initial.slice(8));
    await page.evaluate(() => odr.editing.undo());
    console.log(
      "PASS continuation typing exports source text; undo/redo restore it",
    );
    await select(14, 3);
    await page.keyboard.type("Y");
    assert.equal(await text(), initial.slice(0, 3) + "Y" + initial.slice(14));
    await page.evaluate(() => odr.editing.undo());
    assert.equal(await text(), initial);
    assert.deepEqual(
      await page.evaluate(() => {
        const s = odrFrontend.home.parts.documentView.capture();
        return [s.anchor.offset, s.focus.offset];
      }),
      [14, 3],
    );
    console.log(
      "PASS backward selection across fragments and logical undo selection",
    );
    await select(10);
    await page.keyboard.press("Backspace");
    assert.equal(await text(), initial.slice(0, 8) + initial.slice(10));
    await page.evaluate(() => odr.editing.undo());
    await select(12);
    await page.keyboard.press("Enter");
    assert.equal(
      await page.evaluate(
        () =>
          odrFrontend.home.parts.documentView.source.querySelectorAll("x-p")
            .length,
      ),
      3,
    );
    await page.keyboard.press("Backspace");
    assert.equal(await text(), initial);
    await select(3, 14);
    assert.equal(
      await page.evaluate(() => odr.editing.format({ italic: true })),
      true,
    );
    assert.equal(await text(), initial);
    await page.evaluate(() => odr.editing.undo());
    console.log(
      "PASS Unicode deletion, paragraph split/merge and cross-fragment formatting",
    );
    if (engine === chromium) {
      const client = await page.context().newCDPSession(page);
      await select(5, 12);
      await client.send("Input.imeSetComposition", {
        text: "漢",
        selectionStart: 1,
        selectionEnd: 1,
      });
      assert.equal(
        await text(),
        initial.slice(0, 5) + "漢" + initial.slice(12),
      );
      await client.send("Input.insertText", { text: "漢" });
      await page.evaluate(() => odr.editing.undo());
      assert.equal(await text(), initial);
      assert.equal(
        await page.evaluate(() =>
          odrFrontend.home.parts.documentView.isComposing(),
        ),
        false,
      );
      console.log(
        "PASS native composition replaces a split selection as one undo gesture",
      );
      for (const mode of [
        "paragraph-start",
        "paragraph-end",
        "empty-run",
        "empty-paragraph",
      ]) {
        await page.reload();
        await page.evaluate((mode) => {
          const paragraph =
            odrFrontend.home.parts.documentView.source.querySelector("x-p");
          if (mode === "empty-run")
            paragraph.querySelector("x-s").textContent = "";
          if (mode === "empty-paragraph") paragraph.innerHTML = "<br>";
        }, mode);
        await page.evaluate((mode) => {
          const paragraph = document.querySelector("#projection x-p");
          document.body.focus();
          const offset =
            mode === "paragraph-end" ? paragraph.childNodes.length : 0;
          getSelection().setBaseAndExtent(paragraph, offset, paragraph, offset);
        }, mode);
        const before = mode.startsWith("empty") ? "" : initial;
        const offset = mode === "paragraph-end" ? 8 : 0;
        const after = before.slice(0, offset) + "漢" + before.slice(offset);
        await client.send("Input.imeSetComposition", {
          text: "漢",
          selectionStart: 1,
          selectionEnd: 1,
        });
        await client.send("Input.insertText", { text: "漢" });
        assert.equal(await text(), after);
        const ops = await page.evaluate(
          () => JSON.parse(odr.generateDiff()).ops,
        );
        assert.equal(ops.length, 1);
        if (mode === "empty-paragraph") {
          assert.equal(ops[0].op, "insertRun");
          assert.equal(ops[0].text, after);
        } else {
          assert.equal(ops[0].op, "insertText");
          assert.equal(ops[0].offset, offset);
          assert.equal(ops[0].text, "漢");
        }
        await page.evaluate(() => odr.editing.undo());
        assert.equal(await text(), before);
        await page.evaluate(() => odr.editing.redo());
        assert.equal(await text(), after);
        console.log("PASS native composition at " + mode);
      }
      // three runs; the one in the middle replaced, erased and emptied
      for (const mode of ["whole-run", "whole-run-erased", "emptied-run"]) {
        await page.reload();
        await page.evaluate((mode) => {
          odrFrontend.home.parts.documentView.source.querySelector(
            "x-p",
          ).innerHTML =
            '<x-s data-odr-id="2">one</x-s><x-s data-odr-id="5">' +
            (mode === "emptied-run" ? "" : "two") +
            '</x-s><x-s data-odr-id="6">six</x-s>';
        }, mode);
        await page.evaluate(() => {
          const run = document.querySelector('[data-odr-source-id="5"]');
          document.body.focus();
          getSelection().setBaseAndExtent(run, 0, run, run.childNodes.length);
        });
        for (const text of mode === "whole-run-erased" ? ["漢", ""] : ["漢"]) {
          await client.send("Input.imeSetComposition", {
            text,
            selectionStart: text.length,
            selectionEnd: text.length,
          });
        }
        const committed = mode === "whole-run-erased" ? "" : "漢";
        await client.send("Input.insertText", { text: committed });
        assert.equal(await text(), "one" + committed + "six");
        const ops = await page.evaluate(
          () => JSON.parse(odr.generateDiff()).ops,
        );
        assert.deepEqual(
          [...new Set(ops.map((op) => op.id))],
          [mode === "emptied-run" ? 2 : 5],
        );
        console.log("PASS native composition: " + mode);
      }
    }
    // WebKit commits in two steps and takes the line away in between
    await page.reload();
    await page.evaluate(() => {
      const shown = () =>
        document.querySelector('#projection [data-odr-source-id="4"]');
      const send = (type, inputType, data, cancelable) => {
        const event = new InputEvent(type, {
          data,
          cancelable,
          bubbles: true,
          isComposing: true,
        });
        Object.defineProperty(event, "inputType", { value: inputType });
        document.body.dispatchEvent(event);
        return event.defaultPrevented;
      };
      const select = () =>
        getSelection().setBaseAndExtent(shown(), 0, shown(), 1);
      document.body.focus();
      select();
      document.body.dispatchEvent(
        new CompositionEvent("compositionstart", { bubbles: true }),
      );
      send("beforeinput", "insertCompositionText", "qu", false);
      shown().textContent = "qu";
      send("input", "insertCompositionText", "qu", false);
      select();
      send("beforeinput", "deleteCompositionText", null, false);
      shown().closest("x-p").remove();
      send("input", "deleteCompositionText", null, false);
      window.taken = send("beforeinput", "insertFromComposition", "qux", true);
      document.body.dispatchEvent(
        new CompositionEvent("compositionend", { bubbles: true }),
      );
    });
    assert.deepEqual(
      await page.evaluate(() => [
        window.taken,
        Array.from(
          document.querySelectorAll('#projection [data-odr-source-id="4"]'),
          (n) => n.textContent,
        ).join(""),
        JSON.parse(odr.generateDiff()).ops,
      ]),
      // the first fragment held "Second p"
      [
        true,
        "quxaragraph",
        [
          {
            op: "setText",
            id: 4,
            from: "Second paragraph",
            text: "quxaragraph",
          },
        ],
      ],
    );
    await page.evaluate(() => odr.editing.undo());
    assert.equal(
      await page.evaluate(
        () =>
          odrFrontend.home.parts.documentView.source.querySelector(
            '[data-odr-id="4"]',
          ).textContent,
      ),
      "Second paragraph",
    );
    console.log("PASS a commit in two steps keeps its line and is one undo");
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
