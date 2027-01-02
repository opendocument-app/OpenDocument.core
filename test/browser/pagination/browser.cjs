const assert = require("node:assert/strict");
const playwright = require(process.env.PLAYWRIGHT_MODULE || "playwright");

/// The engine `BROWSER` names: chromium, firefox or webkit.
const engine = playwright[process.env.BROWSER || "chromium"];
const isChromium = engine === playwright.chromium;

async function check(task, { width = 1100, chromiumOnly = false } = {}) {
  if (chromiumOnly && !isChromium) {
    console.log("skipped, needs Chromium");
    return;
  }
  const browser = await engine.launch({
    headless: true,
    executablePath: process.env.BROWSER_EXECUTABLE || undefined,
  });
  try {
    const page = await browser.newPage({ viewport: { width, height: 1000 } });
    const errors = [];
    page.on("pageerror", (error) => errors.push(error.message));
    await task({ page, isChromium });
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
}

exports.engine = engine;
exports.isChromium = isChromium;

exports.run = (task, options) =>
  check(task, options).catch((error) => {
    console.error(error);
    process.exitCode = 1;
  });
