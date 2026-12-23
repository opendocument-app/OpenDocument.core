// A cell cut off at its edge, raised over its neighbours while it is pinned.

// The block the cell writes, or the cell where it writes none. `null` for
// anything else — a shape, several blocks — which is not raised.
export function boxOf(cell: HTMLElement): HTMLElement | null {
  if (cell.childElementCount === 0) {
    return cell;
  }
  const only = cell.firstElementChild as HTMLElement;
  return cell.childElementCount === 1 && only.tagName === "X-P" ? only : null;
}

// Past the cell's edge by the spill `translate_sheet` measured, at the edge
// where it clips, unbounded where it does neither.
function visibleRight(cell: HTMLElement) {
  const style = getComputedStyle(cell);
  const right = cell.getBoundingClientRect().right;
  const inset = /inset\(([^)]*)\)/.exec(style.clipPath || "");
  if (inset !== null) {
    const sides = inset[1].trim().split(/\s+/);
    return sides.length > 1 ? right - parseFloat(sides[1]) : right;
  }
  return style.overflow === "visible" ? Infinity : right;
}

// On the text, not the box: what is cut off is the string running past where
// the cell still paints.
function cutOff(cell: HTMLElement, box: HTMLElement) {
  const range = document.createRange();
  range.selectNodeContents(box);
  const ink = range.getBoundingClientRect();
  const rect = cell.getBoundingClientRect();
  return (
    ink.width > 0 &&
    (ink.right > visibleRight(cell) + 1 ||
      (getComputedStyle(cell).overflow !== "visible" &&
        ink.bottom > rect.bottom + 1))
  );
}

export class RaisedCell {
  private raisedCell: HTMLElement | null = null;
  private raisedWrapper: HTMLElement | null = null;
  private raisedContent: HTMLElement | null = null;

  /// Whether @p node is inside what is raised.
  holds(node: Node) {
    return this.raisedContent !== null && this.raisedContent.contains(node);
  }

  lower() {
    if (this.raisedCell === null) {
      return;
    }
    this.raisedCell.classList.remove("odr-sheet-raised");
    if (this.raisedWrapper !== null) {
      while (this.raisedWrapper.firstChild) {
        this.raisedCell.insertBefore(
          this.raisedWrapper.firstChild,
          this.raisedWrapper,
        );
      }
      this.raisedWrapper.remove();
      this.raisedWrapper = null;
    }
    this.raisedContent = null;
    this.raisedCell = null;
  }

  // Over its neighbours rather than pushing them aside.
  raise(cell: HTMLElement | null) {
    this.lower();
    if (cell === null || cell.tagName !== "TD") {
      return;
    }
    let box = boxOf(cell);
    if (box === null || !cutOff(cell, box)) {
      return;
    }
    if (box === cell) {
      this.raisedWrapper = document.createElement("span");
      this.raisedWrapper.className = "odr-sheet-raised-box";
      while (cell.firstChild) {
        this.raisedWrapper.appendChild(cell.firstChild);
      }
      cell.appendChild(this.raisedWrapper);
      box = this.raisedWrapper;
    }
    cell.classList.add("odr-sheet-raised");
    this.raisedCell = cell;
    this.raisedContent = box;
  }
}
