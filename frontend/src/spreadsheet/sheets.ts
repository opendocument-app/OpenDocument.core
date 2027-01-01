// Every sheet of the page gets a `SheetView` to itself, and `odr.sheet`
// answers for the one the reader is in (`spreadsheet-editing.md`).
import type { OdrSheet } from "../../page-api";
import { Installed } from "../lifecycle.ts";
import type { Sheet } from "../odr.ts";
import { SheetView } from "./sheet.ts";

/// What the host gets of @p sheet.
function offeredOf(sheet: Sheet): OdrSheet {
  return {
    setGrid: sheet.setGrid,
    hasGrid: sheet.hasGrid,
    cellAt: sheet.cellAt,
    positionOf: sheet.positionOf,
    pinned: sheet.pinned,
  };
}

export class Sheets extends Installed {
  private readonly apis: Sheet[] = [];
  // the same sheets, as the host gets them
  private readonly offered: OdrSheet[] = [];
  private readonly offers = new WeakMap<Sheet, OdrSheet>();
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
      .map((element) => {
        if (!this.bound.has(element)) {
          const api = new SheetView(this.context, element, this.activate).api;
          this.bound.set(element, api);
          this.offers.set(api, offeredOf(api));
        }
        return this.bound.get(element)!;
      });
    this.apis.splice(0, this.apis.length, ...held);
    this.offered.splice(
      0,
      this.offered.length,
      ...held.map((api) => this.offers.get(api)!),
    );
    if (!this.apis.includes(this.active!)) {
      this.active = this.apis[Math.min(Math.max(at, 0), this.apis.length - 1)];
    }
  };

  // Under a single-page layout the reader is in the sheet shown.
  private readonly followPage = () => {
    this.apis.forEach((api) => {
      if (api.element.classList.contains("odr-page-current")) {
        this.active = api;
        api.refresh();
      }
    });
  };

  // The sheet an element is, which the editor beside this script works on.
  private readonly sheetFor = (element: Element) =>
    this.apis.find((api) => api.element === element) ?? null;

  start() {
    this.followSheets();
    this.followPage();
    this.context.listen(this.context.root, "odr-page-change", this.followPage);

    Object.defineProperty(this.api, "sheet", {
      configurable: true,
      enumerable: true,
      get: () => (this.active ? this.offers.get(this.active) : this.active),
    });
    this.api.sheets = this.offered;
    this.parts.sheets = {
      all: this.apis,
      follow: this.followSheets,
      of: this.sheetFor,
      current: () => this.active ?? null,
      activate: (element) => {
        this.activate(this.sheetFor(element)!);
      },
    };
    this.api.goToCell = (column, row) => this.active!.goToCell(column, row);
  }
}
