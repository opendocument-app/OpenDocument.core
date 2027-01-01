// The steps that put in a table and change its rows and columns.

import type { Op } from "../odr.ts";
import type { ElementId } from "../../page-api";
import { idOf } from "./model.ts";
import type { Span } from "./model.ts";
import type { ElementStep, NodePlace, Step } from "./steps.ts";
import { FIRST_LINE } from "./styles.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// What covers a slot of the grid: a cell, with where it starts.
interface TableSlot {
  cell: HTMLTableCellElement;
  row: number;
  column: number;
}

/// The cell @p at starts in and its table; null outside a table whose rows and
/// columns can change, as on a slide.
export function cellAt(at: Span | null) {
  const cell = at?.start.paragraph?.closest("td") ?? null;
  const table = cell?.closest("table") ?? null;
  return cell === null ||
    table === null ||
    !table.hasAttribute("data-odr-id") ||
    table.closest("[data-odr-page]") !== null
    ? null
    : { cell, table };
}

/// The `col` of each column of @p table.
function columnsOf(table: HTMLTableElement) {
  return table.querySelectorAll(":scope > col, :scope > colgroup > col");
}

/// The grid of @p table: for each row and column the cell there, with the
/// row and column it starts at. Null for a table whose rows leave a hole
/// or do not fill the columns the file states, which a save refuses to edit.
export function tableGrid(table: HTMLTableElement) {
  const rows = table.rows;
  const grid = Array.from(rows, (): TableSlot[] => []);
  for (let r = 0; r < rows.length; ++r) {
    let column = 0;
    for (const cell of rows[r].cells) {
      while (grid[r][column] !== undefined) {
        ++column;
      }
      const bottom = Math.min(rows.length, r + cell.rowSpan);
      for (let below = r; below < bottom; ++below) {
        for (let right = column; right < column + cell.colSpan; ++right) {
          grid[below][right] = { cell, row: r, column };
        }
      }
      column += cell.colSpan;
    }
  }
  const width = columnsOf(table).length;
  for (const line of grid) {
    if (
      line.length !== width ||
      (line as (TableSlot | undefined)[]).includes(undefined)
    ) {
      return null;
    }
  }
  return width > 0 && rows.length > 0 ? grid : null;
}

/// An empty cell in the style of @p like spanning @p columns, its
/// paragraph @p id.
function emptyCell(like: Element, columns: number, id: ElementId) {
  const cell = document.createElement("td");
  if (like.hasAttribute("style")) {
    cell.setAttribute("style", like.getAttribute("style")!);
  }
  if (columns > 1) {
    cell.colSpan = columns;
  }
  const paragraph = cell.appendChild(document.createElement("x-p"));
  const model = like.querySelector("x-p");
  ["class", "style", FIRST_LINE].forEach((name) => {
    if (model?.hasAttribute(name)) {
      paragraph.setAttribute(name, model.getAttribute(name)!);
    }
  });
  if (!paragraph.hasAttribute("style")) {
    paragraph.setAttribute("style", "display:block;");
  }
  paragraph.setAttribute("data-odr-id", String(id));
  paragraph.appendChild(document.createElement("br"));
  return cell;
}

/// Removes @p count rows or columns, by @p rows, from @p at on, as
/// `Table::delete_rows` and `delete_columns` do; null where a cell starts
/// among them and spans past them, or they are all there are.
export function deleteCellsAt(
  table: HTMLTableElement,
  rows: boolean,
  at: number,
  count: number,
): Step | null {
  const grid = tableGrid(table)!;
  const size = rows ? grid.length : grid[0].length;
  if (count >= size) {
    return null;
  }
  const end = at + count;
  const gone: HTMLTableCellElement[] = [];
  const shrunk: { cell: HTMLTableCellElement; by: number }[] = [];
  const seen = new Set<HTMLTableCellElement>();
  for (let r = 0; r < grid.length; ++r) {
    for (let c = 0; c < grid[r].length; ++c) {
      const owner = grid[r][c];
      if (owner.row !== r || owner.column !== c || seen.has(owner.cell)) {
        continue;
      }
      seen.add(owner.cell);
      const start = rows ? r : c;
      const span = rows ? owner.cell.rowSpan : owner.cell.colSpan;
      const stop = start + span;
      if (start >= at && start < end) {
        if (stop > end) {
          return null;
        }
        gone.push(owner.cell);
      } else if (start < at && stop > at) {
        shrunk.push({ cell: owner.cell, by: Math.min(stop, end) - at });
      }
    }
  }
  let removed: Element[] = [];
  if (rows) {
    for (let r = at; r < end; ++r) {
      removed.push(table.rows[r]);
    }
  } else {
    const columns = columnsOf(table);
    for (let c = at; c < end; ++c) {
      removed.push(columns[c]);
    }
    removed = removed.concat(gone);
  }
  const places: NodePlace[] = removed.map((node) => ({
    node,
    parent: node.parentNode!,
    next: node.nextSibling,
  }));
  const name = rows ? "rowSpan" : "colSpan";
  const op: Op = { op: rows ? "deleteRows" : "deleteColumns", id: idOf(table) };
  op[rows ? "row" : "column"] = at;
  op.count = count;
  return {
    ops: [op],
    apply() {
      places.forEach((place) => {
        place.parent.removeChild(place.node);
      });
      shrunk.forEach((change) => {
        change.cell[name] -= change.by;
      });
    },
    revert() {
      for (let i = places.length - 1; i >= 0; --i) {
        places[i].parent.insertBefore(places[i].node, places[i].next);
      }
      shrunk.forEach((change) => {
        change.cell[name] += change.by;
      });
    },
  };
}

export class Tables extends Part<DocumentEditor> {
  /// A table of @p rows by @p columns before @p paragraph, drawn as the
  /// renderer draws the one core writes: as wide as the text, in columns of
  /// one width, plain borders, an empty paragraph in each cell.
  insertTableBefore(
    paragraph: HTMLElement,
    rows: number,
    columns: number,
    given?: ElementId,
    paragraphs?: ElementId[],
  ): ElementStep {
    const id = given ?? this.owner.model.mint();
    const ids: ElementId[] = [];
    const table = document.createElement("table");
    table.setAttribute("cellpadding", "0");
    table.setAttribute("border", "0");
    table.setAttribute("cellspacing", "0");
    table.setAttribute("data-odr-id", String(id));
    table.style.width = "100%";
    if (this.context.root.getAttribute("data-odr-table-layout") === "fixed") {
      table.style.tableLayout = "fixed";
      table.style.overflowWrap = "break-word";
    }
    for (let column = 0; column < columns; ++column) {
      table.appendChild(document.createElement("col")).style.width =
        `${100 / columns}%`;
    }
    for (let row = 0; row < rows; ++row) {
      const line = table.appendChild(document.createElement("tr"));
      for (let column = 0; column < columns; ++column) {
        const cell = line.appendChild(document.createElement("td"));
        cell.setAttribute(
          "style",
          "padding:0.097cm;border:0.5pt solid #000000;",
        );
        const inner = cell.appendChild(document.createElement("x-p"));
        const made =
          paragraphs === undefined
            ? this.owner.model.mint()
            : paragraphs[ids.length];
        inner.setAttribute("style", "display:block;");
        inner.setAttribute("data-odr-id", String(made));
        inner.appendChild(document.createElement("br"));
        ids.push(made);
      }
    }
    return {
      element: table,
      ops: [
        {
          op: "insertTable",
          before: idOf(paragraph),
          rows,
          columns,
          id,
          paragraphs: ids,
        },
      ],
      apply() {
        paragraph.parentNode!.insertBefore(table, paragraph);
      },
      revert() {
        table.parentNode!.removeChild(table);
      },
    };
  }

  /// The paragraph names @p given lists, else new ones.
  private namer(given: ElementId[] | undefined) {
    const ids: ElementId[] = [];
    return {
      ids,
      next: () => {
        const id =
          given === undefined ? this.owner.model.mint() : given[ids.length];
        ids.push(id);
        return id;
      },
    };
  }

  /// Inserts @p count rows at @p row of @p table, as `Table::insert_rows`
  /// does; the new cells' paragraphs named @p given.
  readonly insertRowsAt = (
    table: HTMLTableElement,
    row: number,
    count: number,
    given?: ElementId[],
  ): Step => {
    const grid = tableGrid(table)!;
    const rows = table.rows;
    const like = Math.min(row, rows.length - 1);
    const names = this.namer(given);
    const lines: HTMLTableRowElement[] = [];
    const grown: HTMLTableCellElement[] = [];
    for (let k = 0; k < count; ++k) {
      const line = document.createElement("tr");
      if (rows[like].hasAttribute("style")) {
        line.setAttribute("style", rows[like].getAttribute("style")!);
      }
      for (let column = 0; column < grid[like].length; ++column) {
        const owner = grid[like][column];
        if (owner.row < row && owner.row + owner.cell.rowSpan > row) {
          if (k === 0 && owner.column === column) {
            grown.push(owner.cell);
          }
        } else if (owner.row !== like || owner.column === column) {
          line.appendChild(
            emptyCell(
              owner.cell,
              owner.row === like ? owner.cell.colSpan : 1,
              names.next(),
            ),
          );
        }
      }
      lines.push(line);
    }
    const last = rows[rows.length - 1];
    const before = row < rows.length ? rows[row] : last.nextSibling;
    const parent = row < rows.length ? rows[row].parentNode! : last.parentNode!;
    return {
      ops: [
        {
          op: "insertRows",
          id: idOf(table),
          row,
          count,
          paragraphs: names.ids,
        },
      ],
      apply() {
        lines.forEach((line) => {
          parent.insertBefore(line, before);
        });
        grown.forEach((cell) => {
          cell.rowSpan += count;
        });
      },
      revert() {
        lines.forEach((line) => {
          parent.removeChild(line);
        });
        grown.forEach((cell) => {
          cell.rowSpan -= count;
        });
      },
    };
  };

  /// Inserts @p count columns at @p column of @p table, as
  /// `Table::insert_columns` does.
  readonly insertColumnsAt = (
    table: HTMLTableElement,
    column: number,
    count: number,
    given?: ElementId[],
  ): Step => {
    const grid = tableGrid(table)!;
    const width = grid[0].length;
    const like = Math.min(column, width - 1);
    const names = this.namer(given);
    const placed: {
      cell: HTMLTableCellElement;
      row: HTMLTableRowElement;
      before: HTMLTableCellElement | null;
    }[] = [];
    const grown: HTMLTableCellElement[] = [];
    for (let r = 0; r < grid.length; ++r) {
      const owner = grid[r][like];
      if (owner.column < column && owner.column + owner.cell.colSpan > column) {
        if (owner.row === r) {
          grown.push(owner.cell);
        }
        continue;
      }
      let before: HTMLTableCellElement | null = null;
      for (let c = column; c < width && before === null; ++c) {
        if (grid[r][c].row === r && grid[r][c].column === c) {
          before = grid[r][c].cell;
        }
      }
      for (let k = 0; k < count; ++k) {
        placed.push({
          cell: emptyCell(owner.cell, 1, names.next()),
          row: table.rows[r],
          before,
        });
      }
    }
    const columns = columnsOf(table);
    const definitions: Node[] = [];
    for (let k = 0; k < count; ++k) {
      definitions.push(columns[like].cloneNode(false));
    }
    return {
      ops: [
        {
          op: "insertColumns",
          id: idOf(table),
          column,
          count,
          paragraphs: names.ids,
        },
      ],
      apply() {
        placed.forEach((place) => {
          place.row.insertBefore(place.cell, place.before);
        });
        grown.forEach((cell) => {
          cell.colSpan += count;
        });
        definitions.forEach((definition) => {
          const at = columns[like];
          at.parentNode!.insertBefore(
            definition,
            column < width ? columns[column] : at.nextSibling,
          );
        });
      },
      revert() {
        placed.forEach((place) => {
          place.row.removeChild(place.cell);
        });
        definitions.forEach((definition) => {
          definition.parentNode!.removeChild(definition);
        });
        grown.forEach((cell) => {
          cell.colSpan -= count;
        });
      },
    };
  };

  /// The step of another participant's row or column @p op; throws where
  /// this page cannot take it.
  remoteTableStep(op: Op) {
    const table = this.owner.removed.byId(op.id) as HTMLTableElement;
    const rows = op.op.endsWith("Rows");
    const at = rows ? op.row : op.column;
    const grid = table.tagName === "TABLE" ? tableGrid(table) : null;
    if (grid === null) {
      throw new Error(`no table ${op.id}`);
    }
    let step: Step | null = null;
    if (op.op === "insertRows") {
      step = this.insertRowsAt(table, at, op.count, op.paragraphs);
    } else if (op.op === "insertColumns") {
      step = this.insertColumnsAt(table, at, op.count, op.paragraphs);
    } else {
      step = deleteCellsAt(table, rows, at, op.count);
    }
    const made = step === null ? null : step.ops[0].paragraphs;
    if (
      step === null ||
      (made !== undefined && made.length !== (op.paragraphs || []).length)
    ) {
      throw new Error("a table edit this page cannot follow");
    }
    return step;
  }
}
