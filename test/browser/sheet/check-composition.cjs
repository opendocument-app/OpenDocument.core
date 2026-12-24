// Native composition in the cell editor, driven over the DevTools protocol,
// with `serve` running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

run(async ({ page }) => {
  const cdp = await page.context().newCDPSession(page);
  await page.goto("http://127.0.0.1:8732/composition.html");
  await page.evaluate(() => odrFrontend.home.parts.editing.editAt(0, 0));
  await cdp.send("Input.imeSetComposition", {
    text: "ni",
    selectionStart: 2,
    selectionEnd: 2,
  });
  // the Enter that picks a candidate, as the browser reports it meanwhile
  await cdp.send("Input.dispatchKeyEvent", {
    type: "rawKeyDown",
    key: "Enter",
    code: "Enter",
    windowsVirtualKeyCode: 229,
    nativeVirtualKeyCode: 13,
  });
  assert.equal(
    await page.evaluate(() => sheetEditor() !== null),
    true,
    "the editor stays open",
  );
  await cdp.send("Input.insertText", { text: "你" });
  await page.keyboard.press("Enter");
  assert.equal(await page.evaluate(() => shownRows()), "1 你 b1|2 a2 b2");
  console.log("PASS Enter while composing keeps the cell open");
});
