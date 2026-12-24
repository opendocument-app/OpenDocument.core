// Every sheet of the page gets a `SheetTable` to itself, and `odr.sheet`
// answers for the one the reader is in (`spreadsheet-editing.md`).
import { Installed } from "../lifecycle.ts";
import type { Sheet } from "../odr.ts";
import { SheetTable } from "./sheet.ts";

export class Sheets extends Installed {
  private readonly apis: Sheet[] = [];
  private readonly bound = new WeakMap<Element, Sheet>();
  // the sheet pinned last, else the one shown
  private active: Sheet | null = null;

  // One pin on the page: a sheet that takes one clears the others', or a
  // key would reach two of them.
  private readonly activate = (api: Sheet) => {
    this.active = api;
    this.apis.forEach((other) => {
      if (other !== api && other.pinned() !== null) {
        other.pin(null);
      }
    });
  };

  /// Takes the sheets the page holds now, in its order, and binds a new one.
  private readonly followSheets = () => {
    const at = this.apis.indexOf(this.active!);
    const held = this.context
      .findAll<HTMLElement>(".odr-sheet")
      .map((table) => {
        if (!this.bound.has(table)) {
          this.bound.set(
            table,
            new SheetTable(this.context, table, this.activate).api,
          );
        }
        return this.bound.get(table)!;
      });
    this.apis.splice(0, this.apis.length, ...held);
    if (this.apis.indexOf(this.active!) === -1) {
      this.active = this.apis[Math.min(Math.max(at, 0), this.apis.length - 1)];
    }
  };

  // Under a single-page layout the reader is in the sheet shown.
  private readonly followPage = () => {
    this.apis.forEach((api) => {
      if (api.table.classList.contains("odr-page-current")) {
        this.active = api;
        api.refresh();
      }
    });
  };

  // The sheet a table is, which the editor beside this script works on.
  private readonly sheetFor = (table: Element) => {
    return this.apis.filter((api) => api.table === table)[0] || null;
  };

  start() {
    this.followSheets();
    this.followPage();
    this.context.listen(this.context.root, "odr-page-change", this.followPage);

    Object.defineProperty(this.api, "sheet", {
      configurable: true,
      enumerable: true,
      get: () => this.active,
    });
    this.api.sheets = this.apis;
    this.api.followSheets = this.followSheets;
    /// Makes the sheet @p table is the one `odr.sheet` answers for.
    this.api.activateSheet = (table) => {
      this.activate(this.sheetFor(table)!);
    };
    this.api.sheetFor = this.sheetFor;
    this.api.goToCell = (column, row) => {
      return this.active!.goToCell(column, row);
    };
  }
}
