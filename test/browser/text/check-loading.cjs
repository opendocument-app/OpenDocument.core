// A page used while its scripts still arrive throws nothing, with `serve`
// running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

run(async ({ page }) => {
  const errors = [];
  page.on("pageerror", (error) => errors.push(error.message));
  let release;
  const held = new Promise((resolve) => (release = resolve));
  await page.route("**/document.js", async (route) => {
    await held;
    await route.continue();
  });
  await page.goto("http://127.0.0.1:8734/composition.html", { waitUntil: "commit" });
  await page.waitForFunction(() => window.odr?.documentEditor?.typeOver);
  await page.evaluate(() => {
    odr.editing.enable();
    window.getSelection().selectAllChildren(document.querySelector("x-p"));
  });
  await page.keyboard.press("Tab");
  await page.keyboard.press("Escape");
  await page.waitForTimeout(100);
  release();
  await page.waitForFunction(() => document.body.isContentEditable);
  assert.deepEqual(errors, []);
  console.log("PASS a page used while it loads");
});
