// Runs the check pages headless and fails on a failed check:
//   node test/browser/run.cjs [directory...]
// Playwright and the browser are picked as in `pagination/browser.cjs`.
"use strict";

const { spawn } = require("node:child_process");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { engine } = require("./pagination/browser.cjs");

/// A page is done once it waits for nothing and its count stands still this
/// long.
const QUIET = 1500;
/// `pagination/position.html` alone takes most of a minute.
const TIMEOUT = 180000;
const SERVE_TIMEOUT = 30000;

function serve(directory) {
  const child = spawn("python3", ["-u", path.join(directory, "serve")], {
    stdio: ["ignore", "pipe", "pipe"],
  });
  const pages = [];
  return new Promise((resolve, reject) => {
    let errors = "";
    child.stderr.on("data", (data) => (errors += data));
    child.on("error", reject);
    child.on("exit", () => reject(new Error(`${directory}: ${errors}`)));
    let settled = setTimeout(() => {
      child.kill();
      reject(new Error(`${directory}: serves no page`));
    }, SERVE_TIMEOUT);
    child.stdout.on("data", (data) => {
      pages.push(...String(data).split("\n").filter(Boolean));
      clearTimeout(settled);
      settled = setTimeout(() => resolve({ child, pages }), 300);
    });
  });
}

function runScript(script) {
  return new Promise((resolve) => {
    // where `check-stream.cjs` writes what it sent
    const out = path.join(os.tmpdir(), path.basename(script) + ".json");
    spawn(process.execPath, [script, out], { stdio: "inherit" }).on(
      "exit",
      resolve,
    );
  });
}

/// Null for a page that is only looked at, or driven by a `check*.cjs`.
async function check(browser, url) {
  const page = await browser.newPage({
    viewport: { width: 1280, height: 900 },
  });
  try {
    await page.goto(url);
    // the pagination pages report on their own
    const own = await page.evaluate(
      () => document.getElementById("results") !== null,
    );
    if (own) {
      // WebKit draws no frame in an iframe out of view
      await page.setViewportSize({ width: 1280, height: 4000 });
      await page.waitForSelector("body[data-test-result]", {
        state: "attached",
        timeout: TIMEOUT,
      });
      return await page.evaluate(() => ({
        summary: document.body.getAttribute("data-test-result"),
        failures: document
          .getElementById("results")
          .textContent.split("\n")
          .filter((line) => line.startsWith("FAIL"))
          .map((line) => line.slice(5)),
        passed: document.body.getAttribute("data-test-result") === "pass",
      }));
    }
    if ((await page.locator("#report").count()) === 0) {
      return null;
    }
    const end = Date.now() + TIMEOUT;
    let done = false;
    let last = null;
    let since = Date.now();
    while (Date.now() < end) {
      const now = await page.evaluate(() => {
        const summary = document.getElementById("summary");
        return {
          summary: summary === null ? null : summary.textContent,
          waiting: window.waiting > 0,
        };
      });
      if (now.summary !== last || now.waiting) {
        last = now.summary;
        since = Date.now();
      } else if (last !== null && Date.now() - since > QUIET) {
        done = true;
        break;
      }
      await page.waitForTimeout(100);
    }
    const failures = await page.evaluate(() =>
      Array.from(
        document.querySelectorAll("#report .fail"),
        (line) => line.textContent,
      ),
    );
    if (!done) {
      failures.push(`not done after ${TIMEOUT / 1000} s`);
    }
    return { summary: last, failures, passed: failures.length === 0 };
  } catch (error) {
    return { summary: null, failures: [error.message], passed: false };
  } finally {
    await page.close();
  }
}

async function main() {
  const names = process.argv.slice(2);
  const directories = (
    names.length > 0
      ? names
      : fs.readdirSync(__dirname).filter(
          (name) =>
            // `corpus` serves no check page
            name !== "corpus" &&
            fs.existsSync(path.join(__dirname, name, "serve")),
        )
  ).map((name) => path.join(__dirname, name));
  const browser = await engine.launch({
    executablePath: process.env.BROWSER_EXECUTABLE || undefined,
  });
  let failed = false;
  try {
    for (const directory of directories) {
      const { child, pages } = await serve(directory);
      try {
        for (const url of pages) {
          const name = path.basename(directory) + new URL(url).pathname;
          const result = await check(browser, url);
          if (result === null) {
            continue;
          }
          const { summary, failures, passed } = result;
          console.log(`${name}: ${summary === null ? "no report" : summary}`);
          failures.forEach((failure) => console.log(`  FAIL ${failure}`));
          failed = failed || !passed;
        }
        const scripts = fs
          .readdirSync(directory)
          .filter((name) => /^check.*\.cjs$/.test(name));
        const demo = fs.existsSync(path.join(directory, "demo-document.html"));
        for (const script of scripts) {
          if (
            !demo &&
            fs
              .readFileSync(path.join(directory, script), "utf8")
              .includes("/demo.html")
          ) {
            console.log(
              `${path.basename(directory)}/${script}: skipped, make-demo.py has not run`,
            );
            continue;
          }
          const status = await runScript(path.join(directory, script));
          console.log(
            `${path.basename(directory)}/${script}: ${status === 0 ? "ok" : "failed"}`,
          );
          failed = failed || status !== 0;
        }
      } finally {
        child.removeAllListeners("exit");
        child.kill();
      }
    }
  } finally {
    await browser.close();
  }
  process.exitCode = failed ? 1 : 0;
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
