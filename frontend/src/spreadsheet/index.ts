// Every sheet of the page gets the script below to itself, and `odr.sheet`
// answers for the one the reader is in (`spreadsheet-editing.md`).
import { odr } from "../odr.ts";
import type { Sheet } from "../odr.ts";
import { SheetTable } from "./sheet.ts";

function start() {
  const tables = document.querySelectorAll(".odr-sheet");
  if (tables.length === 0) {
    return;
  }

  const apis: Sheet[] = [];
  // the sheet pinned last, else the one shown
  let active: Sheet | null = null;

  // One pin on the page: a sheet that takes one clears the others', or a
  // key would reach two of them.
  function activate(api: Sheet) {
    active = api;
    apis.forEach((other) => {
      if (other !== api && other.pinned() !== null) {
        other.pin(null);
      }
    });
  }

  const bound = new WeakMap<Element, Sheet>();

  /// Takes the sheets the page holds now, in its order, and binds a new one.
  function followSheets() {
    const at = apis.indexOf(active!);
    const held = Array.from(
      document.querySelectorAll<HTMLElement>(".odr-sheet"),
      (table) => {
        if (!bound.has(table)) {
          bound.set(table, new SheetTable(table, activate).api);
        }
        return bound.get(table)!;
      },
    );
    apis.splice(0, apis.length, ...held);
    if (apis.indexOf(active!) === -1) {
      active = apis[Math.min(Math.max(at, 0), apis.length - 1)];
    }
  }
  followSheets();

  // Under a single-page layout the reader is in the sheet shown.
  function followPage() {
    apis.forEach((api) => {
      if (api.table.classList.contains("odr-page-current")) {
        active = api;
        api.refresh();
      }
    });
  }
  followPage();
  document.addEventListener("odr-page-change", followPage);

  Object.defineProperty(odr, "sheet", {
    configurable: true,
    get() {
      return active;
    },
  });
  odr.sheets = apis;
  odr.followSheets = followSheets;
  /// Makes the sheet @p table is the one `odr.sheet` answers for.
  odr.activateSheet = function (table) {
    activate(odr.sheetFor(table)!);
  };
  // The sheet a table is, which the editor beside this script works on.
  odr.sheetFor = function (table) {
    for (let i = 0; i < apis.length; ++i) {
      if (apis[i].table === table) {
        return apis[i];
      }
    }
    return null;
  };
  odr.goToCell = function (column, row) {
    return active!.goToCell(column, row);
  };
}

start();
