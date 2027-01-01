// Native composition in the plain-text editor, driven over the DevTools
// protocol, with `serve` running.
const assert = require("node:assert/strict");
const { run } = require("../pagination/browser.cjs");

const START = "hello world\n\nthird line";

run(
  async ({ page }) => {
    const cdp = await page.context().newCDPSession(page);
    const compose = (text, more = {}) =>
      cdp.send("Input.imeSetComposition", {
        text,
        selectionStart: text.length,
        selectionEnd: text.length,
        ...more,
      });
    const commit = (text) => cdp.send("Input.insertText", { text });
    const text = () =>
      page.evaluate(() =>
        Array.from(
          document.querySelectorAll(".odr-text-lines > div"),
          (line) => line.textContent,
        ).join("\n"),
      );
    const ops = () =>
      page.evaluate(() => JSON.parse(odr.editing.getOperations()).ops);
    const select = (from, to = from) =>
      page.evaluate(
        ([from, to]) => {
          const lines = document.querySelectorAll(".odr-text-lines > div");
          const point = ([line, offset]) => {
            const node = lines[line].firstChild;
            return node.nodeType === 3 ? [node, offset] : [lines[line], 0];
          };
          document.querySelector(".odr-text-body").focus();
          window.getSelection().setBaseAndExtent(...point(from), ...point(to));
        },
        [from, to],
      );
    const open = async () => {
      await page.goto("http://127.0.0.1:8739/fixture.html");
      await page.evaluate(() => {
        window.refusals = [];
        odr.onEditRefused = (event) => refusals.push(event.reason);
        window.changes = [];
        odr.onEditChange = (event) => changes.push(event);
        odr.editing.enable();
      });
    };
    const holds = async (expected, message) => {
      assert.equal(await text(), expected, message);
      assert.deepEqual(
        await ops(),
        [{ op: "setContent", from: START, text: expected }],
        message,
      );
      assert.deepEqual(await page.evaluate(() => refusals), [], message);
    };
    const check = async (name, task) => {
      await open();
      await task();
      console.log("PASS " + name);
    };

    await check("a composition is recorded, and is one undo", async () => {
      await select([0, 5]);
      await compose("n");
      await compose("ni");
      await commit("你");
      await holds("hello你 world\n\nthird line");
      await page.keyboard.type("Q");
      await holds("hello你Q world\n\nthird line");
      await page.evaluate(() => (odr.editing.undo(), odr.editing.undo()));
      assert.equal(await text(), START);
      assert.deepEqual(await ops(), []);
      await page.keyboard.type("Z");
      await holds("helloZ world\n\nthird line", "the caret went back too");
      await page.evaluate(() => odr.editing.undo());
    });

    await check("into an empty line, and given up there", async () => {
      await select([1, 0]);
      await compose("a");
      await compose("");
      await commit("");
      assert.equal(await text(), START);
      assert.deepEqual(await ops(), []);
      await compose("é");
      await commit("é");
      await holds("hello world\né\nthird line");
    });

    await check("over a selection of several lines", async () => {
      await select([0, 5], [2, 5]);
      await compose("x");
      await commit("xy");
      await holds("helloxy line");
      await page.evaluate(() => odr.editing.undo());
      assert.equal(await text(), START, "one undo");
    });

    await check("over a word, as a keyboard corrects one", async () => {
      await select([0, 5]);
      await compose("hallo", { replacementStart: 0, replacementEnd: 5 });
      await commit("hallo");
      await holds("hallo world\n\nthird line");
    });

    await check("a pair of surrogates stays whole", async () => {
      await select([0, 5]);
      await compose("😀");
      await commit("😀");
      await select([0, 7]);
      await compose("😁", { replacementStart: 5, replacementEnd: 7 });
      await commit("😁");
      await holds("hello😁 world\n\nthird line");
    });

    await check("a save during one carries it, and it goes on", async () => {
      await select([0, 5]);
      await compose("ab");
      await holds("helloab world\n\nthird line");
      await page.evaluate(() => odr.editing.committed());
      await commit("abc");
      assert.deepEqual(await ops(), [
        {
          op: "setContent",
          from: "helloab world\n\nthird line",
          text: "helloabc world\n\nthird line",
        },
      ]);
    });

    await check("undo after a save during one over a selection", async () => {
      await select([0, 0], [0, 5]);
      await compose("a");
      await page.evaluate(() => odr.editing.committed());
      await commit("ab");
      assert.equal(await page.evaluate(() => odr.editing.undo()), true);
      assert.equal(await text(), "a world\n\nthird line");
      assert.equal(await page.evaluate(() => odr.editing.undo()), false);
    });

    await check("switched off during one, it is kept", async () => {
      await select([0, 5]);
      await compose("ab");
      await page.evaluate(() => odr.editing.disable());
      await holds("helloab world\n\nthird line");
    });

    const undoAll = async () => {
      while (await page.evaluate(() => odr.editing.undo()));
      assert.equal(await text(), START);
      assert.deepEqual(await ops(), []);
    };
    await check("a key before it ends", async () => {
      await select([0, 5]);
      await compose("ab");
      assert.equal(
        await page.evaluate(() => changes.pop().canUndo),
        true,
        "the host hears of it",
      );
      await page.keyboard.type("Z");
      await holds("helloabZ world\n\nthird line");
      await undoAll();
    });

    await check("Enter before it ends", async () => {
      await select([0, 5]);
      await compose("ab");
      await page.keyboard.press("Enter");
      await holds("helloab\n world\n\nthird line");
      await undoAll();
    });

    await check("a paste before it ends", async () => {
      await select([0, 5]);
      await compose("ab");
      await page.evaluate(() => {
        const data = new DataTransfer();
        data.setData("text/plain", "P");
        document.querySelector(".odr-text-body").dispatchEvent(
          new ClipboardEvent("paste", {
            clipboardData: data,
            bubbles: true,
            cancelable: true,
          }),
        );
      });
      await holds("helloabP world\n\nthird line");
      await undoAll();
    });

    await check(
      "the caret it tells of is in what the session holds",
      async () => {
        await page.evaluate(() => {
          window.told = [];
          window.revision = 0;
          odr.editing.connect({
            client: 2,
            revision: 0,
            submit(message) {
              if (message.type === "presence") {
                told.push(message.selection.ranges[0].focus.offset);
              } else {
                setTimeout(() =>
                  odr.editing.receive({
                    type: "ack",
                    id: message.id,
                    revision: ++revision,
                  }),
                );
              }
            },
          });
        });
        const tells = async (offset) => {
          await page.waitForTimeout(100);
          assert.equal(
            await page.evaluate(() => told[told.length - 1]),
            offset,
          );
        };
        await select([2, 10]);
        await tells(START.length);
        await compose("ab");
        await tells(START.length);
        await commit("ab");
        await tells(START.length + 2);
      },
    );

    await open();
    if (await page.evaluate(() => typeof createOdrPage === "undefined")) {
      console.log("SKIP a connected page: no odr-page.js");
      return;
    }
    await check("a connected page and its session hold one text", async () => {
      await page.evaluate(async (start) => {
        const apply = (ops) =>
          ops.forEach((op) => {
            const inserts = op.op === "insertText";
            const end = op.offset + (inserts ? 0 : op.text.length);
            if (!inserts && session.slice(op.offset, end) !== op.text)
              throw new Error("diverged");
            session =
              session.slice(0, op.offset) +
              (inserts ? op.text : "") +
              session.slice(end);
          });
        window.session = start;
        window.revision = 0;
        // what others typed, all at the start of the text
        window.pushed = [];
        window.answer = () => {
          while (waiting.length > 0) {
            const message = waiting.shift();
            const ahead = pushed
              .filter((each) => each.revision > message.base)
              .reduce((sum, each) => sum + each.length, 0);
            apply(
              message.ops.map((op) => ({ ...op, offset: op.offset + ahead })),
            );
            odr.editing.receive({
              type: "ack",
              id: message.id,
              revision: ++revision,
            });
          }
        };
        window.push = (ops) => {
          apply(ops);
          pushed.push({ revision: ++revision, length: ops[0].text.length });
          return odr.editing.receive({
            type: "transaction",
            client: 9,
            revision,
            ops,
          });
        };
        window.waiting = [];
        await odrFrontend.home.parts.editing.module();
        odr.editing.connect({
          client: 2,
          revision: 0,
          submit: (message) =>
            message.type === "transaction" && waiting.push(message),
        });
      }, START);
      const settled = () => page.waitForTimeout(100);
      await select([2, 5]);
      await compose("ab");
      // the session has nothing of the composition yet
      assert.equal(
        await page.evaluate(() =>
          push([{ op: "insertText", offset: 0, text: ">>" }]),
        ),
        true,
      );
      await settled();
      await compose("abc");
      await commit("abc");
      await page.keyboard.type("!");
      await settled();
      const session = () =>
        page.evaluate(async () => {
          // an answer lets the next transaction out
          for (let i = 0; i < 5; ++i) {
            answer();
            await new Promise((resolve) => setTimeout(resolve, 50));
          }
          return session;
        });
      assert.equal(await session(), await text());
      assert.match(await text(), /^>>hello world\n\nthirdabc! line$/);
      assert.equal(await page.evaluate(() => odr.editing.isConnected()), true);
    });
  },
  { chromiumOnly: true },
);
