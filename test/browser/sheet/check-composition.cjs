// Native composition in the cell editor and on a selected cell, driven over
// the DevTools protocol, with `serve` running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

run(
  async ({ page }) => {
    const cdp = await page.context().newCDPSession(page);
    const compose = (text) =>
      cdp.send("Input.imeSetComposition", {
        text,
        selectionStart: text.length,
        selectionEnd: text.length,
      });
    const commit = (text) => cdp.send("Input.insertText", { text });
    // a key the input method takes, as the browser reports it meanwhile
    const taken = (key, code = key) =>
      cdp.send("Input.dispatchKeyEvent", {
        type: "rawKeyDown",
        key,
        code,
        windowsVirtualKeyCode: 229,
      });
    const settle = () =>
      page.evaluate(() => new Promise((resolve) => setTimeout(resolve, 20)));
    const cell = (column, row) =>
      page.locator(".odr-sheet-rows tr").nth(row).locator("td").nth(column);
    const isOpen = () => page.evaluate(() => editor() !== null);
    const shown = () => page.evaluate(() => shownRows());
    const ops = () => page.evaluate(() => ops().length);
    const pinned = () =>
      page.evaluate(() => {
        const at = odr.sheet.pinned();
        return at && [at.column, at.row];
      });
    const load = async () => {
      await page.goto("http://127.0.0.1:8732/composition.html");
      await settle();
    };
    const select = async (column, row) => {
      await cell(column, row).click();
    };

    await load();
    await page.evaluate(() => odrFrontend.home.parts.editing.editAt(0, 0));
    await compose("ni");
    await taken("Enter");
    assert.equal(await isOpen(), true, "the editor stays open");
    await commit("你");
    await page.keyboard.press("Enter");
    assert.equal(await shown(), "1 你 b1|2 a2 b2");
    console.log("PASS Enter while composing keeps the cell open");

    await load();
    await select(0, 0);
    await taken("Process", "KeyK");
    await compose("k");
    assert.equal(await isOpen(), true, "a composition opens the editor");
    await compose("か");
    await taken("Enter");
    assert.equal(await isOpen(), true, "its Enter does not commit");
    await commit("か");
    assert.equal(await page.evaluate(() => editor().value), "か");
    await page.keyboard.press("Enter");
    assert.equal(await shown(), "1 か b1|2 a2 b2");
    assert.equal(await ops(), 1);
    await compose("ni");
    await commit("你");
    await page.keyboard.press("Tab");
    assert.equal(await shown(), "1 か b1|2 你 b2");
    assert.deepEqual(await pinned(), [1, 1]);
    console.log("PASS a composition replaces the selected cell");

    await load();
    await select(0, 0);
    // Chrome on macOS names the letter
    await taken("k", "KeyK");
    assert.equal(await isOpen(), false, "the key is the input method's");
    await compose("か");
    await commit("か");
    assert.equal(await page.evaluate(() => editor().value), "か");
    await page.keyboard.press("Escape");
    await page.evaluate(() => document.execCommand("insertLineBreak"));
    assert.equal(await isOpen(), false, "a line break opens nothing");
    console.log("PASS keys that are not the sheet's");

    await load();
    await select(0, 0);
    await compose("k");
    await taken("Escape");
    await compose("");
    await settle();
    assert.equal(await isOpen(), false, "a cancelled one closes the editor");
    assert.equal(await shown(), "1 a1 b1|2 a2 b2");
    await page.keyboard.press("Enter");
    await page.keyboard.press("Enter");
    assert.equal(await ops(), 0);
    await select(0, 0);
    await compose("k");
    await commit("か");
    await page.keyboard.press("Escape");
    assert.equal(await shown(), "1 a1 b1|2 a2 b2");
    assert.equal(await ops(), 0);
    console.log("PASS Escape leaves the cell as it was");

    await select(0, 0);
    await page.keyboard.press("ArrowRight");
    await page.keyboard.press("ArrowDown");
    assert.deepEqual(await pinned(), [1, 1]);
    await page.keyboard.press("Tab");
    await page.keyboard.press("Shift+Tab");
    assert.deepEqual(await pinned(), [1, 1]);
    await page.keyboard.press("x");
    await page.keyboard.press("Enter");
    await page.keyboard.press("ControlOrMeta+z");
    assert.equal(await shown(), "1 a1 b1|2 a2 b2");
    // an empty cell of the grid, whose column and row are made for it
    assert.equal(await page.evaluate(() => odr.goToCell(3, 3)), true);
    await settle();
    await compose("か");
    await compose("");
    await settle();
    assert.equal(await shown(), "1 a1 b1|2 a2 b2");
    await compose("か");
    await commit("か");
    await page.keyboard.press("Enter");
    assert.equal(await shown(), "1 a1 b1  |2 a2 b2  |3    |4    か");
    console.log("PASS the keys of the sheet, and its empty grid");

    await load();
    await page.evaluate(() => {
      document
        .querySelector(".odr-sheet-rows")
        .insertAdjacentHTML("beforebegin", "<input id='host'>");
      document.querySelector("td").setAttribute("data-odr-lock", "rich");
    });
    const waits = () =>
      page.evaluate(
        () =>
          document.activeElement.className === "odr-sheet-waiting" &&
          document.activeElement.getAttribute("aria-label"),
      );
    await select(1, 1);
    assert.equal(await waits(), "B2");
    await select(1, 1);
    assert.equal(await waits(), "B2", "also on a second click");
    await select(0, 0);
    assert.equal(await waits(), false, "not on a locked cell");
    await page.keyboard.press("F2");
    await page.locator("#host").focus();
    await page.evaluate(() => odr.goToCell(1, 0));
    await settle();
    assert.equal(
      await page.evaluate(() => document.activeElement.id),
      "host",
      "the host keeps its focus",
    );
    await select(1, 0);
    await page.keyboard.press("F2");
    await page.locator("#host").click();
    await settle();
    assert.equal(
      await page.evaluate(() => document.activeElement.id),
      "host",
      "also as it takes it from an open editor",
    );
    await select(1, 0);
    await page.evaluate(() => odr.editing.disable());
    await settle();
    assert.equal(await page.locator(".odr-sheet-waiting").count(), 0);
    console.log("PASS the field takes no focus it should not");
  },
  { chromiumOnly: true },
);
