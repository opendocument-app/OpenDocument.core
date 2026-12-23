/// What more than one part of the text editor writes.
export const state = {
  /// A mark a toggle set on a collapsed caret, waiting for the next typed
  /// text, or null.
  pending: null,
  /// The handles on the frame the selection holds whole, or null.
  handles: null,
  /// The pending mark for composed text and where that starts, or null.
  composedMark: null,
  /// Undo and redo take all steps of one gesture together.
  gesture: 0,
  /// The first half of the ids this page mints.
  client: Math.floor(Math.random() * 0x7fffffff),
};
