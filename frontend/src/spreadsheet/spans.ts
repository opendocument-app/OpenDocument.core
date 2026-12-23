// Where cells stand in a row that merged cells reach into.

/// A cell as a row writes it.
export interface Spanning<Cell> {
  cell: Cell;
  columns: number;
  rows: number;
}

/// The cell last written over a column, and the last row it reaches.
export interface Covering<Cell> {
  last: number;
  cell: Cell;
}

// Whether a cell above still reaches into @p row.
function holds<Cell>(above: Covering<Cell> | undefined, row: number) {
  return above !== undefined && above.last >= row;
}

/// The cells of row @p row by column in `line`, a covered column answering
/// with the cell covering it, and the column of each of @p cells in `columns`.
/// @p covered carries the rowspans down from row to row.
export function placeCells<Cell>(
  row: number,
  cells: Spanning<Cell>[],
  covered: Covering<Cell>[],
) {
  const line: Cell[] = [];
  const columns: number[] = [];
  let column = 0;
  for (const spanning of cells) {
    while (holds(covered[column], row)) {
      line[column] = covered[column].cell;
      ++column;
    }
    const last = row + spanning.rows - 1;
    for (let k = 0; k < spanning.columns; ++k) {
      line[column + k] = spanning.cell;
      covered[column + k] = { last, cell: spanning.cell };
    }
    columns.push(column);
    column += spanning.columns;
  }
  // A rowspan reaching past the row's last cell covers the rest of it.
  for (; column < covered.length; ++column) {
    if (holds(covered[column], row)) {
      line[column] = covered[column].cell;
    }
  }
  return { line, columns };
}
