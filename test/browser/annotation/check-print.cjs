// A turned page and a blank one print on a sheet of their own shape, driven
// over the DevTools protocol, with `serve` running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

run(
  async ({ page }) => {
    await page.goto("http://127.0.0.1:8733/single.html");
    const sheets = async () => {
      const pdf = (await page.pdf({ preferCSSPageSize: true })).toString(
        "latin1",
      );
      return [...pdf.matchAll(/\/MediaBox\s*\[0 0 ([\d.]+) ([\d.]+)\]/g)].map(
        (box) => `${Math.round(box[1])}x${Math.round(box[2])}`,
      );
    };
    assert.deepEqual(await sheets(), ["300x450", "300x450", "300x450"]);
    await page.evaluate(() => {
      odr.annotation.rotatePage(0);
      odr.annotation.insertPage(1);
    });
    assert.deepEqual(await sheets(), [
      "450x300",
      "450x300",
      "300x450",
      "300x450",
    ]);
    console.log("PASS a turned page and a blank one print whole");
  },
  { chromiumOnly: true },
);
