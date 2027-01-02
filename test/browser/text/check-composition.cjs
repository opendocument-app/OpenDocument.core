// Compositions driven over the DevTools protocol, with `serve` running: a mark
// set on the caret goes on the composed text, and an operation holds that text
// wherever the caret stands.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

const text = (id, content) => `<x-s data-odr-id="${id}">${content}</x-s>`;
const link = (content) => `<a href="#x">${content}</a>`;
const lineBreak = (id) => `<br data-odr-id="${id}"><x-s></x-s>`;
const picture = (id) =>
  `<div data-odr-id="${id}" style="display:inline-block"><img width="9" height="9"
    src="data:image/gif;base64,R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"></div>`;
const field = '<x-s contenteditable="false"><x-s>F</x-s></x-s>';
const paragraph = (content) => `<x-p data-odr-id="20">${content}</x-p>`;
const item = (content) =>
  `<div class="odr-list" role="list" data-odr-list='{"style":"L1","levels":[{"format":"decimal","label":"%1.","start":1}]}'><div
    class="odr-list-item" role="listitem"
    data-odr-count='{"counter":"L1#1","level":0,"format":"decimal","label":"%1.","start":1,"restart":true}'>${paragraph(
      `<x-s class="odr-list-marker">1.</x-s>${content}`,
    )}</div></div>`;

/// A name, the document, where the selection starts and ends as an id and an
/// offset, what a paragraph then shows, and a key ahead of the composition. A
/// line break shows as `/`, a picture as `#`.
const places = [
  ["an empty item", item("<br>"), [20, 1], null, "1.你"],
  [
    "an item with an empty span",
    item("<x-s></x-s><wbr>"),
    [20, 1],
    null,
    "1.你",
  ],
  [
    "the item Enter opens",
    item(`${text(21, "a")}<wbr>`),
    [21, 1],
    null,
    "2.\t你",
    "Enter",
  ],
  [
    "the start of an item",
    item(`${text(21, "a")}<wbr>`),
    [21, 0],
    null,
    "1.你a",
  ],
  [
    "an empty heading",
    paragraph('<x-s class="odr-heading-marker">1 </x-s><br>'),
    [20, 1],
    null,
    "1 你",
  ],
  [
    "an empty table cell",
    `<table data-odr-id="1"><tr><td>${paragraph("<br>")}</td></tr></table>`,
    [20, 0],
    null,
    "你",
  ],
  [
    "an empty text box",
    `<div class="odr-text-frame" data-odr-id="1">${paragraph("<br>")}</div>`,
    [20, 0],
    null,
    "你",
  ],
  [
    "the line Shift+Enter opens",
    paragraph(`${text(21, "a")}<wbr>`),
    [21, 1],
    null,
    "a/你",
    "Shift+Enter",
  ],
  ["before a picture", paragraph(`${picture(22)}<wbr>`), [20, 0], null, "你#"],
  ["after a picture", paragraph(`${picture(22)}<wbr>`), [20, 1], null, "#你"],
  [
    "between two pictures",
    paragraph(`${picture(22)}${picture(23)}<wbr>`),
    [20, 1],
    null,
    "#你#",
  ],
  [
    "between two line breaks",
    paragraph(
      `${text(21, "a")}${lineBreak(22)}${lineBreak(23)}${text(24, "b")}<wbr>`,
    ),
    [20, 3],
    null,
    "a/你/b",
  ],
  [
    "an empty run after a picture",
    paragraph(`${picture(22)}${text(21, "")}<wbr>`),
    [21, 0],
    null,
    "#你",
  ],
  [
    "before a field",
    paragraph(`${field}${text(21, "a")}<wbr>`),
    [20, 0],
    null,
    "你Fa",
  ],
  [
    "the end of a link",
    paragraph(`${link(text(21, "ab"))}${text(22, "c")}<wbr>`),
    [21, 2],
    null,
    "ab你c",
  ],
  [
    "a selection from a link",
    paragraph(`${link(text(21, "ab"))}${text(22, "cd")}<wbr>`),
    [21, 1],
    [22, 1],
    "a你d",
  ],
  [
    "a selection into a link",
    paragraph(`${text(21, "ab")}${link(text(22, "cd"))}<wbr>`),
    [21, 1],
    [22, 1],
    "a你d",
  ],
  [
    "a whole link",
    paragraph(`${link(text(21, "ab"))}<wbr>`),
    [21, 0],
    [21, 2],
    "你",
  ],
];

/// An edit that is no composition finds the page as it was before one, and
/// leaves it so.
async function checkEditWhileComposing(page, cdp, name, edit) {
  await page.goto("http://127.0.0.1:8734/composition.html");
  await page.evaluate(
    (html) => {
      document.getElementById("flow").innerHTML = html;
      odr.editing.committed();
      odr.editing.enable();
      document.body.focus();
      window.getSelection().collapse(byId(21).firstChild, 2);
    },
    paragraph(
      `${link(text(21, "ab") + picture(22) + text(23, "cd"))}${text(24, "e")}<wbr>`,
    ),
  );
  await cdp.send("Input.imeSetComposition", {
    text: "n",
    selectionStart: 1,
    selectionEnd: 1,
  });
  const held = () =>
    page.evaluate(
      () =>
        document.querySelectorAll("a:not([href]),[style*=user-modify]").length,
    );
  assert.equal(await held(), 2, `${name}: held`);
  await page.evaluate(edit);
  assert.equal(await held(), 0, `${name}: released`);
  console.log(`PASS ${name} during a composition`);
}

async function checkPlace(page, cdp, paginated, place) {
  const [name, html, from, to, expected, key] = place;
  const load = async () => {
    await page.goto(
      `http://127.0.0.1:8734/${paginated ? "paginated-" : ""}composition.html`,
    );
    await page.evaluate(
      ([html, paginated]) => {
        const flow = paginated
          ? odrFrontend.home.parts.fragments.source.querySelector(
              ".odr-text-flow",
            )
          : document.getElementById("flow");
        flow.innerHTML = html;
        window.shown = () =>
          Array.from(flow.querySelectorAll("x-p"), (paragraph) => {
            const copy = paragraph.cloneNode(true);
            copy
              .querySelectorAll("br[data-odr-id]")
              .forEach((each) => each.replaceWith("/"));
            copy
              .querySelectorAll("img")
              .forEach((each) => each.replaceWith("#"));
            return copy.textContent;
          });
        if (paginated) {
          odr.pagination.setOptions({ enabled: true });
        }
      },
      [html, paginated],
    );
    await laidOut();
    await page.evaluate(() => {
      odr.editing.committed();
      odr.editing.enable();
      document.body.focus();
    });
  };
  const laidOut = async () => {
    if (paginated) {
      await page.waitForFunction(() => {
        const state = odr.pagination.getState();
        return state.active && state.complete;
      });
    }
  };
  const shown = () => page.evaluate(() => window.shown());

  await load();
  const start = await shown();
  await page.evaluate(
    ([from, to, paginated]) => {
      const point = ([id, offset]) => {
        const element = document.querySelector(
          paginated
            ? `.odr-pagination-body [data-odr-source-id="${id}"]`
            : `[data-odr-id="${id}"]`,
        );
        const inner = element.firstChild;
        return [inner?.nodeType === 3 ? inner : element, offset];
      };
      window
        .getSelection()
        .setBaseAndExtent(...point(from), ...point(to ?? from));
    },
    [from, to, paginated],
  );
  if (key !== undefined) {
    await page.keyboard.press(key);
    await laidOut();
  }
  const before = await shown();
  for (const composed of ["n", "ni"]) {
    await cdp.send("Input.imeSetComposition", {
      text: composed,
      selectionStart: composed.length,
      selectionEnd: composed.length,
    });
  }
  await cdp.send("Input.insertText", { text: "你" });
  await laidOut();
  const after = await shown();
  assert.ok(after.includes(expected), `${name}: ${after}`);
  assert.equal(
    await page.evaluate(() =>
      document.querySelector(
        "a:not([href]),[style*=user-modify],x-s[style*=display],x-s[data-odr-id] > br",
      ),
    ),
    null,
    `${name}: the page is as it was`,
  );
  const ops = await page.evaluate(
    () => JSON.parse(odr.editing.getOperations()).ops,
  );
  await page.evaluate(() => odr.editing.undo());
  assert.deepEqual(await shown(), before, `${name}: one undo`);
  await page.evaluate(() => odr.editing.redo());
  assert.deepEqual(await shown(), after, `${name}: redo`);

  await load();
  assert.deepEqual(await shown(), start);
  await page.evaluate((ops) => {
    odr.editing.connect({ client: 1, revision: 0, submit() {} });
    odr.editing.receive({ type: "transaction", client: 2, revision: 1, ops });
  }, ops);
  assert.deepEqual(await shown(), after, `${name}: the operations`);
  console.log(`PASS composed${paginated ? " in pages" : ""}: ${name}`);
}

/// Another participant splits the paragraph while a composition is in it. That
/// waits for the end of the composition, or where none @p comes for a while.
async function checkWaiting(page, cdp, comes) {
  const name = comes ? "until it ends" : "no longer than a while";
  await page.goto("http://127.0.0.1:8734/composition.html");
  await page.evaluate(async () => {
    flow.innerHTML =
      '<x-p style="display:block" data-odr-id="20"><x-s data-odr-id="21">ab </x-s><x-s data-odr-id="22">cd</x-s><wbr></x-p>';
    odr.editing.committed();
    odr.editing.enable();
    odr.editing.connect({ client: 1, revision: 0, submit() {} });
    await odrFrontend.home.parts.editing.module();
    document.body.focus();
    window.getSelection().collapse(byId(22).firstChild, 1);
  });
  const compose = (text) =>
    cdp.send("Input.imeSetComposition", {
      text,
      selectionStart: text.length,
      selectionEnd: text.length,
    });
  const shown = () =>
    page.evaluate(() =>
      Array.from(flow.querySelectorAll("x-p"), (each) => each.textContent),
    );
  await compose("ni");
  assert.equal(
    await page.evaluate(() =>
      odr.editing.receive({
        type: "transaction",
        client: 2,
        revision: 1,
        ops: [{ op: "splitParagraph", paragraph: 20, after: 21, id: "2:1" }],
      }),
    ),
    true,
  );
  await compose("nih");
  assert.deepEqual(await shown(), ["ab cnihd"], name);
  if (comes) {
    await cdp.send("Input.insertText", { text: "你" });
  }
  await page.waitForFunction(() => flow.querySelectorAll("x-p").length === 2);
  await page.keyboard.type("x");
  assert.deepEqual(await shown(), ["ab ", comes ? "c你xd" : "cnihxd"], name);
  assert.equal(await page.evaluate(() => odr.editing.isConnected()), true);
  console.log(`PASS another's Enter waits ${name}`);
}

/// Another participant brings text back while a composition is in a paragraph
/// the session has not answered yet, which the page then makes again.
async function checkRestoreWaits(page, cdp) {
  await page.goto("http://127.0.0.1:8734/composition.html");
  await page.evaluate(async () => {
    flow.innerHTML =
      '<x-p style="display:block" data-odr-id="20"><x-s data-odr-id="21">ab</x-s><wbr></x-p><x-p style="display:block" data-odr-id="30"><x-s data-odr-id="31">cd</x-s><wbr></x-p>';
    odr.editing.committed();
    odr.editing.enable();
    odr.editing.connect({ client: 1, revision: 0, submit() {} });
    await odrFrontend.home.parts.editing.module();
    odr.editing.receive({
      type: "transaction",
      client: 2,
      revision: 1,
      ops: [{ op: "removeElement", id: 31 }],
    });
    document.body.focus();
    window.getSelection().collapse(byId(21).firstChild, 2);
  });
  const shown = () =>
    page.evaluate(() =>
      Array.from(flow.querySelectorAll("x-p"), (each) => each.textContent),
    );
  await page.keyboard.press("Enter");
  await cdp.send("Input.imeSetComposition", {
    text: "ni",
    selectionStart: 2,
    selectionEnd: 2,
  });
  await page.evaluate(() =>
    odr.editing.receive({
      type: "transaction",
      client: 2,
      revision: 2,
      ops: [{ op: "restoreElement", id: 31 }],
    }),
  );
  assert.deepEqual(await shown(), ["ab", "ni", ""], "it waits");
  await cdp.send("Input.insertText", { text: "你" });
  await page.waitForFunction(() => byId(31) !== null);
  await page.keyboard.type("x");
  assert.deepEqual(await shown(), ["ab", "你x", "cd"]);
  assert.equal(await page.evaluate(() => odr.editing.isConnected()), true);
  console.log("PASS text another brings back waits");
}

/// Another participant moves the slide while a composition is in it.
async function checkSlideWaits(page, cdp) {
  await page.goto("http://127.0.0.1:8734/composition.html");
  await page.evaluate(async () => {
    flow.innerHTML =
      '<div class="odr-pages"><div data-odr-page="1"><x-p data-odr-id="20"><x-s data-odr-id="21">ab</x-s></x-p></div><div data-odr-page="2"></div></div>';
    odr.editing.committed();
    odr.editing.enable();
    odr.editing.connect({ client: 1, revision: 0, submit() {} });
    await odrFrontend.home.parts.editing.module();
    document.body.focus();
    window.getSelection().collapse(byId(21).firstChild, 1);
  });
  await cdp.send("Input.imeSetComposition", {
    text: "ni",
    selectionStart: 2,
    selectionEnd: 2,
  });
  const first = () =>
    page.evaluate(() => flow.querySelector("[data-odr-page]").dataset.odrPage);
  await page.evaluate(() =>
    odr.editing.receive({
      type: "transaction",
      client: 2,
      revision: 1,
      ops: [{ op: "moveSlide", page: 1, from: 0, index: 1 }],
    }),
  );
  assert.equal(await first(), "1", "it waits");
  await cdp.send("Input.insertText", { text: "你" });
  await page.waitForFunction(
    () => flow.querySelector("[data-odr-page]").dataset.odrPage === "2",
  );
  assert.equal(
    await page.evaluate(() => byId(20).textContent),
    "a你b",
    "the text lands where it was composed",
  );
  console.log("PASS another's move of the slide waits");
}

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

    await page.goto("http://127.0.0.1:8734/composition.html");
    await page.evaluate(() => {
      flow.innerHTML =
        '<x-p style="display:block" data-odr-id="20"><x-s data-odr-id="21">abcd</x-s><wbr></x-p>';
      odr.editing.committed();
      odr.editing.enable();
      document.body.focus();
      window.getSelection().collapse(byId(21).firstChild, 2);
    });
    await cdp.send("Input.imeSetComposition", {
      text: "ni",
      selectionStart: 2,
      selectionEnd: 2,
    });
    await cdp.send("Input.insertText", { text: "你" });
    for (const [call, offset] of [
      ["undo", 2],
      ["redo", 3],
    ]) {
      assert.equal(
        await page.evaluate((call) => {
          odr.editing[call]();
          return window.getSelection().anchorOffset;
        }, call),
        offset,
        call,
      );
    }
    console.log("PASS the caret after undo and redo of composed text");

    await checkEditWhileComposing(page, cdp, "a split", () => {
      byId(21).dispatchEvent(
        new InputEvent("beforeinput", {
          inputType: "insertParagraph",
          bubbles: true,
          cancelable: true,
        }),
      );
    });
    await checkEditWhileComposing(page, cdp, "an undo", () => {
      odr.editing.undo();
    });

    for (const paginated of [false, true]) {
      for (const place of places) {
        await checkPlace(page, cdp, paginated, place);
      }
    }
    await checkWaiting(page, cdp, true);
    await checkWaiting(page, cdp, false);
    await checkSlideWaits(page, cdp);
    await checkRestoreWaits(page, cdp);
  },
  { chromiumOnly: true },
);
