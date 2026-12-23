// The sheet's editor, attached to `odr.editing`: the cell overlay, the locks,
// the `setCell` and `setCellStyle` ops. The mode itself is `editing.js`.
// Every sheet of the page gets an editor of `sheet.js` to itself. One
// history holds the steps of all of them in the order taken, because an op on
// one sheet can move what a formula on another names
// (`spreadsheet-editing.md`).

import type { CellSelection, ElementId, SheetOptions } from "../../page-api";
import { odr } from "../odr.ts";
import type { Op, Stroke, Strokes } from "../odr.ts";
import { bindEditor } from "./sheet.ts";
import type { ErasedStroke, Shared, SheetEditor } from "./sheet.ts";

/// What a host's sheet gesture asks for.
interface SheetRequest {
  sheet?: number;
  index?: number;
  name?: string;
}

type CallName = Exclude<keyof SheetEditor, "sheet">;
type EditorCalls = {
  [K in CallName]: (
    ...args: Parameters<SheetEditor[K]>
  ) => ReturnType<SheetEditor[K]>;
};

let tables: NodeListOf<HTMLElement>;

let shared: Shared;
let editors: SheetEditor[];
const editorOfTable = new WeakMap<HTMLElement, SheetEditor>();

let template: HTMLTemplateElement | null;
/// What a host set on every sheet, for one that comes later.
const sheetOptions: Partial<SheetOptions> = {};
/// The next `data-odr-sheet`, which a sheet keeps wherever it moves.
let nextId: number;

/// Takes the sheets as the page holds them now: an op names a sheet by its
/// position at that time.
function followSheets() {
  odr.followSheets();
  editors = odr.sheets!.map((api, index) => {
    let editor = editorOfTable.get(api.table);
    if (editor === undefined) {
      editor = bindEditor(api.table, shared);
      editorOfTable.set(api.table, editor);
      editor.setOptions(sheetOptions);
      if (odr.editing.isEnabled()) {
        editor.enable();
      }
    }
    editor.place(index);
    return editor;
  });
}

function takeSheet(table: HTMLElement) {
  odr.sheetFor(table)!.pin(null);
  table.remove();
  followSheets();
}

/// Puts @p table at @p index among the other sheets.
function placeSheet(table: HTMLElement, index: number) {
  const others = editors
    .map((editor) => editor.sheet.table)
    .filter((other) => other !== table);
  const last = others[others.length - 1];
  last.parentNode!.insertBefore(
    table,
    index < others.length ? others[index] : last.nextSibling,
  );
  followSheets();
}

/// Runs @p apply as the step that @p op is.
function sheetStep(op: Op, apply: () => void, revert: () => void) {
  apply();
  shared.record({
    sheet: op.sheet === undefined ? op.index : op.sheet,
    table: null,
    replay(move) {
      editors.forEach((editor) => {
        editor.close();
      });
      move();
      odr.editing.changed();
    },
    ops: [op],
    undo: revert,
    redo: apply,
  });
  odr.editing.changed();
}

function isIndex(value: number, end: number) {
  return Number.isInteger(value) && value >= 0 && value < end;
}

/// @p name where a new sheet can take it, as `Spreadsheet::insert_sheet`
/// decides it; a free one where it is empty, else null.
function sheetName(name?: string) {
  const taken = odr.editing.sheetNames().map((other) => other.toLowerCase());
  if (name === undefined || name === "") {
    let number = taken.length + 1;
    while (taken.indexOf(`sheet${number}`) !== -1) {
      number += 1;
    }
    return `Sheet${number}`;
  }
  return typeof name === "string" &&
    !/[[\]*?:/\\]|^'|'$/.test(name) &&
    Array.from(name).length <= 31 &&
    taken.indexOf(name.toLowerCase()) === -1
    ? name
    : null;
}

/// Runs a sheet op; null where the page or the workbook cannot take it, else
/// the sheet it was about.
function runSheetOp(op: Op) {
  if (template === null) {
    return null;
  }
  let table: HTMLElement;
  if (op.op === "insertSheet") {
    const name = sheetName(op.name);
    if (name === null || !isIndex(op.index, editors.length + 1)) {
      return null;
    }
    table = document
      .importNode(template.content, true)
      .querySelector<HTMLElement>(".odr-sheet")!;
    table.setAttribute("data-odr-sheet", String(nextId++));
    table.setAttribute("data-odr-sheet-name", name);
    sheetStep(
      { op: "insertSheet", index: op.index, name },
      () => {
        placeSheet(table, op.index);
      },
      () => {
        takeSheet(table);
      },
    );
    if (odr.chunks !== undefined) {
      table.querySelectorAll<HTMLElement>(".odr-chunk").forEach((chunk) => {
        odr.chunks.observe(chunk);
      });
    }
    return table;
  }
  if (!isIndex(op.sheet, editors.length)) {
    return null;
  }
  table = editors[op.sheet].sheet.table;
  // a table that leaves its place blurs the cell editor, which would commit
  editors[op.sheet].close();
  if (op.op === "removeSheet") {
    const kept = (template.getAttribute("data-odr-kept") || "").split(" ");
    if (
      editors.length === 1 ||
      kept.indexOf(table.getAttribute("data-odr-sheet")!) !== -1
    ) {
      return null;
    }
    sheetStep(
      { op: "removeSheet", sheet: op.sheet },
      () => {
        takeSheet(table);
      },
      () => {
        placeSheet(table, op.sheet);
      },
    );
    return table;
  }
  if (!isIndex(op.index, editors.length)) {
    return null;
  }
  if (op.index !== op.sheet) {
    sheetStep(
      { op: "moveSheet", sheet: op.sheet, index: op.index },
      () => {
        placeSheet(table, op.index);
      },
      () => {
        placeSheet(table, op.sheet);
      },
    );
  }
  return table;
}

/// Runs @p apply as the step on @p table that @p ops are.
function strokeStep(
  table: HTMLElement,
  ops: Op[],
  apply: () => void,
  revert: () => void,
) {
  apply();
  shared.record({
    sheet: editorOfTable.get(table)!.index(),
    table,
    replay(move) {
      move();
      odr.editing.changed();
    },
    ops,
    undo: revert,
    redo: apply,
  });
  odr.editing.changed();
}

/// Draws @p stroke in @p layer as the element @p id.
function insertStroke(layer: HTMLElement, stroke: Stroke, id: string) {
  const table = layer.closest<HTMLElement>(".odr-sheet")!;
  const frame = odr.editing.strokeFrame(stroke);
  frame.setAttribute("data-odr-id", id);
  strokeStep(
    table,
    [
      {
        op: "insertStroke",
        id,
        sheet: editorOfTable.get(table)!.index(),
        points: stroke.points,
        color: stroke.color,
        width: stroke.width,
      },
    ],
    () => {
      layer.appendChild(frame);
    },
    () => {
      frame.remove();
    },
  );
}

/// The id @p frame states: a number the render wrote, else a created id.
function strokeId(frame: Element): ElementId {
  const id = frame.getAttribute("data-odr-id")!;
  return /^[0-9]+$/.test(id) ? Number(id) : id;
}

/// Takes @p frames, lines of one sheet, as one step.
function eraseStrokes(frames: HTMLElement[]) {
  const layer = frames[0].parentNode as HTMLElement;
  const taken = frames.map((frame): ErasedStroke => ({
    frame,
    layer,
    next: null,
  }));
  strokeStep(
    layer.closest<HTMLElement>(".odr-sheet")!,
    frames.map((frame) => ({ op: "removeElement", id: strokeId(frame) })),
    () => {
      taken.forEach((one) => {
        one.next = one.frame.nextSibling;
        shared.erased.set(strokeId(one.frame), one);
        one.frame.remove();
      });
    },
    () => {
      // backwards, as each `next` is what stood there as it went
      taken.slice().reverse().forEach(putBack);
    },
  );
}

function putBack(taken: ErasedStroke) {
  const next = taken.next;
  taken.layer.insertBefore(
    taken.frame,
    next !== null && next.parentNode === taken.layer ? next : null,
  );
}

/// Applies another participant's @p op on a drawn line; false where it
/// cannot.
function applyStrokeOp(op: Op) {
  if (op.op === "insertStroke") {
    if (!isIndex(op.sheet, editors.length)) {
      return false;
    }
    insertStroke(
      layerOf(editors[op.sheet].sheet.table)!,
      op as Op & Stroke,
      op.id,
    );
    return true;
  }
  if (op.op === "restoreElement") {
    const taken = shared.erased.get(op.id);
    if (taken === undefined || taken.frame.isConnected) {
      return false;
    }
    strokeStep(
      taken.layer.closest<HTMLElement>(".odr-sheet")!,
      [op],
      () => {
        putBack(taken);
      },
      () => {
        taken.frame.remove();
      },
    );
    return true;
  }
  const frame = Array.from(
    document.querySelectorAll<HTMLElement>(
      ".odr-sheet-shapes > .odr-stroke[data-odr-id]",
    ),
  ).find((one) => strokeId(one) === op.id);
  if (frame === undefined) {
    return false;
  }
  eraseStrokes([frame]);
  return true;
}

function layerOf(table: Element) {
  return table.querySelector<HTMLElement>(".odr-sheet-shapes");
}

let strokes: Strokes;

/// A host's sheet gesture. Without a `sheet` it is about the active one.
function sheetGesture(kind: "insertSheet" | "removeSheet" | "moveSheet") {
  return function (request: SheetRequest) {
    const current = active();
    current.finish();
    if (!odr.editing.isEnabled()) {
      return false;
    }
    const op: Op = { op: kind };
    if (kind === "insertSheet") {
      op.index =
        request.index === undefined ? current.index() + 1 : request.index;
      op.name = request.name;
    } else {
      op.sheet = request.sheet === undefined ? current.index() : request.sheet;
      op.index = request.index;
    }
    const table = runSheetOp(op);
    if (table === null) {
      odr.editing.refuse("unsupportedEdit", {
        sheet: op.sheet === undefined ? null : op.sheet,
      });
      return false;
    }
    if (kind !== "removeSheet") {
      odr.activateSheet(table);
      // under a single-page layout, the sheet becomes the one shown
      if (odr.chunks !== undefined) {
        odr.chunks.show(table);
      }
      table.scrollIntoView({ block: "nearest" });
    }
    return true;
  };
}

/// The op that takes @p op back, null for one that has none: a deleted row
/// or column, a removed sheet, or one in `partial` does not say what it held.
function invertOp(op: Op): Op | null {
  if (shared.partial.has(op)) {
    return null;
  }
  const inverse: Op = Object.assign({}, op);
  switch (op.op) {
    case "setCell":
      inverse.from = op.value;
      inverse.value = op.from;
      return inverse;
    case "setCellStyle":
    case "setRowStyle":
    case "setColumnStyle":
      inverse.from = op.style;
      inverse.style = op.from;
      return inverse;
    case "insertRows":
      inverse.op = "deleteRows";
      return inverse;
    case "insertColumns":
      inverse.op = "deleteColumns";
      return inverse;
    case "insertSheet":
      return { op: "removeSheet", sheet: op.index };
    case "moveSheet":
      return { op: "moveSheet", sheet: op.index, index: op.sheet };
    case "insertStroke":
    case "restoreElement":
      return { op: "removeElement", id: op.id };
    case "removeElement":
      return { op: "restoreElement", id: op.id };
    default:
      return null;
  }
}

function editorOf(index: number) {
  for (let i = 0; i < editors.length; ++i) {
    if (editors[i].index() === index) {
      return editors[i];
    }
  }
  return null;
}

/// Suspends the open editor for @p ops, null for ones that are not known.
/// The function it answers resumes it past the ops that ran.
function suspendAll(ops: Op[] | null) {
  const moves =
    ops === null || ops.some((op) => /(Rows|Columns|Sheet)$/.test(op.op));
  const resumes = editors.map((editor) => editor.suspend(moves));
  return function (ran: Op[] | null) {
    resumes.forEach((resume) => {
      resume(ran);
    });
  };
}

/// Applies another participant's @p ops, whole or not at all. The page's
/// own undo history ends there.
function applyRemote(ops: Op[]) {
  const resume = suspendAll(ops);
  const start = shared.history.length;
  let applied = true;
  shared.remote = true;
  try {
    for (let i = 0; i < ops.length && applied; ++i) {
      if (/Sheet$/.test(ops[i].op)) {
        applied = runSheetOp(ops[i]) !== null;
        continue;
      }
      if (shared.isStrokeOp(ops[i])) {
        applied = applyStrokeOp(ops[i]);
        continue;
      }
      const editor = editorOf(ops[i].sheet);
      applied = editor !== null && editor.apply(ops[i]);
    }
  } catch (error) {
    applied = false;
  }
  if (!applied) {
    while (shared.history.length > start) {
      shared.history.pop()!.undo();
    }
  }
  shared.remote = false;
  if (applied) {
    shared.floor = shared.history.length;
    shared.undone = [];
  }
  shared.repaint();
  odr.editing.changed();
  resume(applied ? ops : []);
  return applied;
}

// The editor of the sheet the reader is in, which `odr.sheet` answers for.
function active() {
  for (let i = 0; i < editors.length; ++i) {
    if (editors[i].sheet === odr.sheet) {
      return editors[i];
    }
  }
  return editors[0];
}

function onEach<K extends CallName>(name: K) {
  return function (...args: Parameters<SheetEditor[K]>) {
    editors.forEach((editor) => {
      (editor as EditorCalls)[name](...args);
    });
  };
}

function onActive<K extends CallName>(name: K) {
  return function (...args: Parameters<SheetEditor[K]>) {
    return (active() as EditorCalls)[name](...args);
  };
}

function start() {
  tables = document.querySelectorAll<HTMLElement>(".odr-sheet");
  if (tables.length === 0) {
    return;
  }
  shared = {
    history: [],
    undone: [],
    // the steps before it hold another participant's edits, which undo does
    // not reach
    floor: 0,
    sent: odr.editing.sentLog(invertOp, applyRemote),
    connected: false,
    // while the page applies another participant's ops: what the editors
    // record then is not sent
    remote: false,
    // the ops whose `from` leaves out some of what they replaced
    partial: new WeakSet(),
    // a drawn line is `<client>:<n>`, as an element the text editor creates
    client: Math.floor(Math.random() * 0x7fffffff),
    lastMinted: 0,
    // where each erased line sat, by its id, for a restore another
    // participant sends
    erased: new Map(),
    isStrokeOp(op) {
      return /^insertStroke$|Element$/.test(op.op);
    },
    // one evaluator for every sheet of the page, and for the stream
    formulaModule() {
      return odr.editing.module()!;
    },
    /// Puts @p entry on the history; a connected page sends its ops.
    record(entry) {
      shared.history.push(entry);
      shared.undone = [];
      if (!shared.remote) {
        shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, () => {
          entry.undo();
          shared.history.splice(shared.history.lastIndexOf(entry), 1);
        });
      }
    },
    captureFormulas: onEach("captureFormulas"),
    repaint: onEach("repaint"),
  };
  editors = Array.from(tables, (table) => bindEditor(table, shared));
  editors.forEach((editor) => {
    editorOfTable.set(editor.sheet.table, editor);
  });
  template = document.querySelector<HTMLTemplateElement>(
    "template.odr-sheet-template",
  );
  nextId = tables.length;
  strokes = {
    offered() {
      return (
        odr.editing.scope() !== "paragraph" &&
        document.body.getAttribute("data-odr-inserts") === null
      );
    },
    ready(detail) {
      if (!odr.editing.isEnabled()) {
        return false;
      }
      const reason = !odr.editing.isEditable()
        ? "readOnly"
        : odr.editing.scope() === "paragraph"
          ? "outOfScope"
          : !strokes.offered()
            ? "unsupportedEdit"
            : null;
      if (reason !== null) {
        odr.editing.refuse(reason, detail);
        return false;
      }
      onEach("finish")();
      return true;
    },
    layerAt(event) {
      const table = (event.target as Element).closest(".odr-sheet");
      return table === null ||
        (event.target as Element).closest(
          ".odr-sheet-head,.odr-sheet-row-header," +
            ".odr-sheet-grid-ruler,.odr-sheet-grid-gutter",
        ) !== null
        ? null
        : layerOf(table);
    },
    insert(layer, stroke) {
      insertStroke(layer, stroke, `${shared.client}:${++shared.lastMinted}`);
    },
    erase: eraseStrokes,
  };

  /// Loads the evaluator the page carries, which an edit or `enable` does
  /// too. Resolves to whether the page computes its formula cells.
  odr.editing.loadFormulas = function () {
    return Promise.all(editors.map((editor) => editor.loadFormulas())).then(
      (loaded) => loaded.indexOf(true) !== -1,
    );
  };
  /// Merged into what is set, on every sheet; an unknown key throws.
  odr.editing.setSheetOptions = function (value) {
    onEach("setOptions")(value);
    Object.assign(sheetOptions, value);
  };
  odr.editing.getSheetOptions = onActive("getOptions");
  /// The lock on the cell at (@p column, @p row), or null where it has none.
  odr.editing.lockAt = onActive("lockAt");
  /// Whether the cell at (@p column, @p row) refuses a write, which is also
  /// what tells the host.
  odr.editing.refuseAt = onActive("refuseAt");
  /// Opens the editor over a cell, as a double click does.
  odr.editing.editAt = onActive("editAt");

  odr.editing.attach({
    finish: onEach("finish"),
    /// What an open editor holds, which the log takes once it closes.
    pending() {
      return ([] as Op[]).concat(...editors.map((editor) => editor.pending()));
    },
    // A cell nothing can commit must keep no overlay open over it.
    disable: onEach("close"),
    operations() {
      return editors[0].coalesced(true);
    },
    canUndo() {
      return shared.history.length > shared.floor;
    },
    canRedo() {
      return shared.undone.length > 0;
    },
    /// Takes the last step back, on whichever sheet; false where there is
    /// none.
    undo() {
      if (shared.history.length <= shared.floor) {
        return false;
      }
      const entry = shared.history[shared.history.length - 1];
      const inverse = shared.connected
        ? odr.editing.inverseOf(entry.ops, invertOp)
        : [];
      if (inverse === null) {
        odr.editing.refuse("unsupportedEdit", { sheet: entry.sheet });
        return false;
      }
      shared.history.pop();
      shared.undone.push(entry);
      entry.replay(entry.undo);
      shared.sent.remember(odr.editing.submit(inverse), inverse, () => {
        shared.undone.splice(shared.undone.lastIndexOf(entry), 1);
        shared.history.push(entry);
        entry.redo();
      });
      return true;
    },
    redo() {
      if (shared.undone.length === 0) {
        return false;
      }
      const entry = shared.undone.pop()!;
      shared.history.push(entry);
      entry.replay(entry.redo);
      shared.sent.remember(odr.editing.submit(entry.ops), entry.ops, () => {
        shared.history.splice(shared.history.lastIndexOf(entry), 1);
        shared.undone.push(entry);
        entry.undo();
      });
      return true;
    },
    strokes,
    connect(id) {
      shared.connected = true;
      shared.client = id;
      if (shared.undone.length > 0) {
        // what they drew has another client's id
        shared.undone = [];
        odr.editing.changed();
      }
      shared.sent.clear();
    },
    disconnect() {
      shared.connected = false;
      shared.sent.clear();
    },
    acknowledged: shared.sent.acknowledged,
    applyRemote,
    presence() {
      return active().presence();
    },
    resolveSelection(selection: CellSelection) {
      const editor =
        selection.sheet === undefined ? null : editorOf(selection.sheet);
      return editor === null ? null : editor.resolveSelection(selection);
    },
    rebase: shared.sent.rebase,
    rollback(transactions) {
      const ops = shared.sent.inverses(transactions);
      const resume = suspendAll(ops);
      const taken = shared.sent.rollback(transactions);
      shared.repaint();
      odr.editing.changed();
      resume(ops);
      return taken;
    },
    insertSheet: sheetGesture("insertSheet"),
    removeSheet: sheetGesture("removeSheet"),
    moveSheet: sheetGesture("moveSheet"),
    formats() {
      return document.body.getAttribute("data-odr-sheet-styles") === "false"
        ? []
        : [
            "bold",
            "italic",
            "underline",
            "strikethrough",
            "color",
            "fill",
            "size",
            "align",
          ];
    },
    supports(gesture) {
      if (/Sheet$/.test(gesture)) {
        return template !== null;
      }
      return (
        (gesture !== "format" && gesture !== "toggle") ||
        document.body.getAttribute("data-odr-sheet-styles") !== "false"
      );
    },
    format: onActive("format"),
    toggle: onActive("toggle"),
    insertRows: onActive("insertRows"),
    deleteRows: onActive("deleteRows"),
    insertColumns: onActive("insertColumns"),
    deleteColumns: onActive("deleteColumns"),
    enable: onEach("enable"),
    committed() {
      onEach("takeGiven")();
      // every sheet reads the log it saved, then it goes, then the marks
      editors.forEach((editor) => {
        editor.committed();
      });
      shared.history = [];
      shared.undone = [];
      shared.floor = 0;
      shared.repaint();
    },
  });
}

start();
