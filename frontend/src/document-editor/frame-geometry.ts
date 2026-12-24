// The box of a frame while a handle drags it.

/// In CSS pixels.
interface DraggedBox {
  left: number;
  top: number;
  width: number;
  height: number;
}

/// @p start once the handle @p kind, `move` or the edges it is at, went by
/// @p dx and @p dy.
export function dragged(
  start: DraggedBox,
  kind: string,
  dx: number,
  dy: number,
): DraggedBox {
  let left = start.left;
  let top = start.top;
  let width = start.width;
  let height = start.height;
  if (kind === "move") {
    left += dx;
    top += dy;
  } else {
    // a frame keeps at least a handle's breadth
    if (kind.includes("e")) {
      width = Math.max(8, start.width + dx);
    }
    if (kind.includes("w")) {
      width = Math.max(8, start.width - dx);
      left = start.left + start.width - width;
    }
    if (kind.includes("s")) {
      height = Math.max(8, start.height + dy);
    }
    if (kind.includes("n")) {
      height = Math.max(8, start.height - dy);
      top = start.top + start.height - height;
    }
  }
  return { left, top, width, height };
}
