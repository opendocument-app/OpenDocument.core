// A mark set on the caret goes on text composed there, driven over the DevTools
// protocol, with `serve` running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

run(
  async ({ page }) => {
    const cdp = await page.context().newCDPSession(page);
    for (const [name, html, before, after] of [
      ["after a word", '<x-s data-odr-id="21">ab </x-s><wbr>', "ab ", ""],
      ["in an empty paragraph", "<br>", "", ""],
      [
        "between words",
        '<x-s data-odr-id="21">ab  cd</x-s><wbr>',
        "ab ",
        " cd",
      ],
    ]) {
      await page.goto("http://127.0.0.1:8734/composition.html");
      await page.evaluate(
        ([html, offset]) => {
          flow.innerHTML = `<x-p style="display:block" data-odr-id="20">${html}</x-p>`;
          odr.editing.committed();
          odr.editing.enable();
          document.body.focus();
          const run = byId(21);
          window
            .getSelection()
            .collapse(run ? run.firstChild : byId(20), offset);
          odr.editing.format({ bold: true });
        },
        [html, before.length],
      );
      await cdp.send("Input.imeSetComposition", {
        text: "ni",
        selectionStart: 2,
        selectionEnd: 2,
      });
      await cdp.send("Input.insertText", { text: "你" });
      const state = () =>
        page.evaluate(() => ({
          text: byId(20).textContent,
          bold: Array.from(byId(20).querySelectorAll("x-s"))
            .filter((run) => run.style.fontWeight === "bold")
            .map((run) => run.textContent)
            .join(),
        }));
      assert.deepEqual(
        await state(),
        { text: `${before}你${after}`, bold: "你" },
        name,
      );
      await page.keyboard.type("x");
      assert.deepEqual(
        await state(),
        { text: `${before}你x${after}`, bold: "你x" },
        name,
      );
      await page.evaluate(() => {
        while (odr.editing.undo());
      });
      assert.equal((await state()).text, before + after, name);
      console.log(`PASS a mark on composed text ${name}`);
    }

    await page.goto("http://127.0.0.1:8734/composition.html");
    await page.evaluate(() => {
      flow.innerHTML =
        '<x-p style="display:block" data-odr-id="20"><x-s data-odr-id="21">ab </x-s><wbr></x-p>';
      odr.editing.committed();
      odr.editing.enable();
      document.body.focus();
      window.getSelection().collapse(byId(21).firstChild, 3);
      odr.editing.format({ bold: true });
    });
    await cdp.send("Input.imeSetComposition", {
      text: "ni",
      selectionStart: 2,
      selectionEnd: 2,
    });
    await page.evaluate(() => odr.editing.committed());
    await cdp.send("Input.insertText", { text: "ni" });
    assert.equal(
      await page.evaluate(() =>
        Array.from(document.querySelectorAll("x-s[data-odr-id]"))
          .filter((run) => run.style.fontWeight === "bold")
          .map((run) => run.textContent)
          .join(),
      ),
      "ni",
    );
    console.log("PASS a mark on text composed across a save");
  },
  { chromiumOnly: true },
);
