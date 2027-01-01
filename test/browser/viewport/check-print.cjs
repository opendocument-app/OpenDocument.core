// What a print shows: the colors of the document, and nothing the screen lays
// over it. Loads the assets itself, so it needs no server.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { run } = require("../pagination/browser.cjs");
const assets = path.resolve(__dirname, "../.frontend");
const read = (name) => fs.readFileSync(path.join(assets, name), "utf8");
const html = (styles, body, scripts = []) =>
  `<!doctype html>${styles.map((name) => `<style>${read(name)}</style>`).join("")}` +
  `<body class="odr-document">${body}` +
  (scripts.length ? ["base.js", ...scripts] : [])
    .map((name) => `<script>${read(name)}</script>`)
    .join("");

run(
  async ({ page }) => {
    const style = (selector, name) =>
      page.evaluate(
        ([selector, name]) =>
          getComputedStyle(document.querySelector(selector))[name],
        [selector, name],
      );
    const both = async (selector, name) => {
      await page.emulateMedia({ media: "screen" });
      const screen = await style(selector, name);
      await page.emulateMedia({ media: "print" });
      return [screen, await style(selector, name)];
    };
    const none = "rgba(0, 0, 0, 0)";

    await page.setContent(
      html(
        ["document.css", "search.css"],
        '<p id="hit" style="color:rgb(1, 2, 3)">a <mark class="highlight current">hit</mark></p>',
      ),
    );
    assert.deepEqual(await both("mark", "backgroundColor"), [
      "rgb(255, 165, 0)",
      none,
    ]);
    assert.equal(await style("mark", "color"), "rgb(1, 2, 3)");
    assert.equal(await style("#hit", "printColorAdjust"), "exact");

    await page.setContent(
      html(
        ["document.css", "spreadsheet.css"],
        `<div class="odr-sheet"><table class="odr-sheet-rows"><tbody><tr class="odr-sheet-pinned">
          <td class="odr-sheet-selected odr-sheet-pinned-cell" style="background-color:rgb(9, 9, 9)">1</td>
        </tr></tbody></table></div><textarea class="odr-sheet-editor"></textarea>`,
      ),
    );
    const [washed, printed] = await both("td", "backgroundImage");
    assert.match(washed, /rgba\(60, 120, 220, 0\.16\)/);
    assert.doesNotMatch(printed, /220/);
    assert.equal(await style("td", "outlineColor"), none);
    assert.equal(await style("td", "backgroundColor"), "rgb(9, 9, 9)");
    assert.equal(await style("body", "backgroundColor"), none);
    assert.equal(await style("textarea", "display"), "none");

    await page.setContent(
      html(
        ["document.css", "spreadsheet.css"],
        `<div class="odr-sheet"><table class="odr-sheet-rows"><tbody><tr>
          <td class="odr-sheet-raised"><x-p>all of a long text</x-p></td>
        </tr></tbody></table></div>`,
      ),
    );
    assert.deepEqual(await both("td x-p", "position"), [
      "absolute",
      "relative",
    ]);

    // as `pdf_file.cpp` writes the glyphs and the text over them
    await page.setContent(
      html(
        ["search.css"],
        `<style>.gl:has(+.ov mark){background:#ff0}.gl:has(+.ov mark.current){background:orange}</style>
        <span class="gl">x</span><span class="ov"><mark class="highlight current">x</mark></span>`,
      ),
    );
    assert.deepEqual(await both(".gl", "backgroundColor"), [
      "rgb(255, 165, 0)",
      none,
    ]);

    await page.setContent(
      html(
        ["document.css"],
        '<x-p id="read">Read aloud.</x-p><x-p id="peer">Selected.</x-p>',
        ["editing.js", "search.js", "read-aloud.js", "viewport.js"],
      ),
    );
    await page.evaluate(() => {
      odr.readAloud.start("start");
      const range = document.createRange();
      range.selectNodeContents(document.querySelector("#peer"));
      odrFrontend.home.parts.remoteMarks.set("peer", {
        color: "red",
        label: "Peer",
        resolve: () => ({ target: range }),
      });
    });
    for (const [selector, name] of [
      ["#read", "odr-read-block"],
      ["#peer", "odr-peer"],
    ]) {
      await page.waitForFunction((name) => CSS.highlights.has(name), name);
      const tint = () =>
        page.evaluate(
          ([selector, name]) =>
            getComputedStyle(
              document.querySelector(selector),
              `::highlight(${name})`,
            ).backgroundColor,
          [selector, name],
        );
      await page.emulateMedia({ media: "screen" });
      assert.notEqual(await tint(), none);
      await page.emulateMedia({ media: "print" });
      assert.equal(await tint(), none);
    }
    assert.deepEqual(await both(".odr-highlight-layer", "display"), [
      "block",
      "none",
    ]);
    // which the reader only makes for a cell, or without `CSS.highlights`
    await page.evaluate(() => {
      const layer = document.createElement("div");
      layer.className = "odr-read-layer";
      document.documentElement.appendChild(layer);
    });
    assert.deepEqual(await both(".odr-read-layer", "display"), [
      "block",
      "none",
    ]);

    // `setContent` keeps the scripts of the page before
    await page.goto("about:blank");
    const slide =
      '<div class="odr-page-outer odr-page" style="width:400px;height:300px">slide</div>';
    await page.setContent(
      html(
        ["document.css"],
        `<div class="odr-pages">${slide.repeat(3)}</div>`,
        ["viewport.js", "presentation.js"],
      ),
    );
    assert.equal(await page.evaluate(() => odr.presentation.start(0)), true);
    assert.deepEqual(await both(".odr-presentation", "display"), [
      "block",
      "none",
    ]);
    const pdf = (await page.pdf()).toString("latin1");
    assert.equal(pdf.match(/\/Type\s*\/Page\b/g).length, 3);
    // one page of a paginated text: its box without the foot margin, and not
    // the text that follows
    await page.goto("about:blank");
    await page.setContent(
      html(
        ["document.css"],
        `<div data-odr-pagination="true"><div class="odr-pagination-original"><div class="odr-text-flow">${"<x-p style='display:block;height:100px'>text</x-p>".repeat(99)}</div></div>
        <template data-odr-page-template="root" data-odr-next-layout="root" data-odr-master-page="">
          <div class="odr-page-outer odr-pagination-page odr-page" style="width:400px;height:300px">
            <div class="odr-pagination-inner" style="margin-bottom:50px"><div class="odr-pagination-body"></div></div>
          </div>
        </template></div>`,
        ["document-view.js", "pagination.js", "viewport.js"],
      ),
    );
    await page.evaluate(() => odr.preparePrint({ page: 30, keep: true }));
    assert.deepEqual(await both(".odr-page-printed", "height"), [
      "300px",
      "250px",
    ]);
    assert.equal(
      await page.evaluate(() => {
        const pages = document.querySelectorAll(".odr-page");
        return Array.from(pages).filter((n) => n.offsetHeight > 0).length;
      }),
      1,
    );
    assert.equal(await style(".odr-pagination-pending", "display"), "none");

    console.log("PASS a print shows the document and nothing laid over it");
  },
  { chromiumOnly: true },
);
