// Under a pinch zoom the current page is the one on screen. Loads the assets
// itself, so it needs no server.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const { run } = require("../pagination/browser.cjs");
const assets = path.resolve(__dirname, "../.frontend");
const script = (name) =>
  `<script>${fs.readFileSync(path.join(assets, name), "utf8")}</script>`;

run(
  async ({ page }) => {
    // six slides of 180px, five of which the window of 1000px shows
    await page.setContent(
      `<!doctype html><meta name="viewport" content="width=device-width,minimum-scale=0.25">
      <style>body{margin:0}.odr-page{height:180px;margin-bottom:20px}</style>
      <body class="odr-document"><div class="odr-pages">${[0, 1, 2, 3, 4, 5]
        .map((i) => `<div class="odr-page" id="p${i}">slide ${i}</div>`)
        .join("")}</div><div style="height:2000px"></div>
      <script>var changes = []; window.odr = { onPageChange: function (detail) { changes.push(detail.page); } };</script>` +
        script("base.js") +
        script("viewport.js"),
    );
    const client = await page.context().newCDPSession(page);
    const current = () => page.evaluate(() => odr.getPage());
    const view = () =>
      page.evaluate(() => ({
        top: visualViewport.offsetTop,
        scale: visualViewport.scale,
        scrollY,
      }));
    assert.equal(await current(), 0);

    await client.send("Input.synthesizePinchGesture", {
      x: 300,
      y: 700,
      scaleFactor: 4,
      // a touch one does nothing in headless linux
      gestureSourceType: "mouse",
    });
    const zoomed = await view();
    assert.ok(zoomed.scale > 2 && zoomed.top > 400, JSON.stringify(zoomed));
    assert.equal(zoomed.scrollY, 0);
    const middle = await page.evaluate(() => {
      const at = visualViewport.offsetTop + visualViewport.height / 2;
      return Array.from(document.querySelectorAll(".odr-page")).findIndex(
        (page) => page.getBoundingClientRect().bottom > at,
      );
    });
    const zoomedTo = await current();
    assert.ok(zoomedTo >= 2 && Math.abs(zoomedTo - middle) <= 1, `${zoomedTo}`);
    await page.waitForFunction((page) => changes.at(-1) === page, zoomedTo);

    // a turn lands on screen, so that the next one starts from there
    for (const index of [1, 2, 3]) {
      await page.evaluate((index) => odr.setPage(index), index);
      await page.waitForTimeout(800);
      assert.equal(await current(), index, JSON.stringify(await view()));
    }
    console.log("PASS the current page is the one zoomed in on");

    // a page wider than a phone makes its web view higher, which only the
    // visual viewport tells
    const phone = await page
      .context()
      .browser()
      .newPage({ viewport: { width: 400, height: 800 }, isMobile: true });
    await phone.setContent(
      `<!doctype html><meta name="viewport" content="width=device-width,minimum-scale=0.25">
      <style>body{margin:0}.odr-page{width:400px;height:300px}</style>
      <body><div class="odr-pages"><div class="odr-page"></div></div>` +
        script("base.js") +
        script("viewport.js"),
    );
    const heights = () =>
      phone.evaluate(() => [
        innerHeight,
        parseFloat(
          getComputedStyle(document.body).getPropertyValue("--odr-view-height"),
        ),
      ]);
    // past the frames that state it on opening
    await phone.waitForTimeout(300);
    assert.deepEqual(await heights(), [800, 800]);
    await phone.evaluate(() => {
      window.resizes = 0;
      addEventListener("resize", () => ++resizes);
      document.querySelector(".odr-page").style.width = "1200px";
    });
    const phoneClient = await phone.context().newCDPSession(phone);
    await phoneClient.send("Input.synthesizePinchGesture", {
      x: 200,
      y: 400,
      scaleFactor: 1.5,
    });
    await phone.waitForTimeout(300);
    assert.deepEqual(await heights(), [2400, 2400]);
    assert.equal(await phone.evaluate(() => resizes), 0);
    console.log(
      "PASS the page is centred in a web view a wide page made higher",
    );
  },
  { chromiumOnly: true },
);
