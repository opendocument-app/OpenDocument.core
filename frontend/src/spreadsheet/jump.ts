// Where Ctrl with an arrow lands.
import type { CellPosition } from "../../page-api";
import type { SheetExtent } from "../odr.ts";

/// How far a step goes along the columns and the rows.
export type Step = [columns: number, rows: number];

/// What a jump reads of a sheet.
export interface JumpSheet {
  content: SheetExtent;
  /// The last column and row the page reaches.
  edge: CellPosition;
  /// Whether the cell at a position shows anything; the grid past the
  /// content shows nothing.
  isFilled(column: number, row: number): boolean;
  /// Where a row shows among the rows, and the row shown at a place.
  placeOf(row: number): number;
  rowAt(place: number): number;
}

/// Where Ctrl with an arrow lands from @p at, as in a desktop application:
/// from a filled cell to the last filled one before a gap, else to the
/// next filled one, else to the edge the page reaches. Past the content
/// nothing is filled, so the walk stops there and goes to the edge.
export function jumpTarget(
  sheet: JumpSheet,
  at: CellPosition,
  step: Step,
): CellPosition {
  const content = sheet.content;
  const edge = sheet.edge;
  function inside(column: number, row: number) {
    return column >= 0 && row >= 0 && column <= edge.column && row <= edge.row;
  }
  // `row` is a place, as the sheet shows the rows
  function filled(column: number, row: number) {
    return sheet.isFilled(column, sheet.rowAt(row));
  }
  let column = at.column + step[0];
  let row = sheet.placeOf(at.row) + step[1];
  if (!inside(column, row)) {
    return { column: at.column, row: at.row };
  }
  if (sheet.isFilled(at.column, at.row) && filled(column, row)) {
    while (
      inside(column + step[0], row + step[1]) &&
      filled(column + step[0], row + step[1])
    ) {
      column += step[0];
      row += step[1];
    }
    return { column, row: sheet.rowAt(row) };
  }
  while (!filled(column, row)) {
    const past =
      (step[0] > 0 && column >= content.columns) ||
      (step[1] > 0 && row >= content.rows);
    if (past || !inside(column + step[0], row + step[1])) {
      return {
        column: step[0] > 0 ? edge.column : column,
        row: sheet.rowAt(step[1] > 0 ? edge.row : row),
      };
    }
    column += step[0];
    row += step[1];
  }
  return { column, row: sheet.rowAt(row) };
}
