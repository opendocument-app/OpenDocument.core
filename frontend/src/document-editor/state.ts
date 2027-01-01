import type { RunPlace } from "./caret.ts";
import type { TextStyle } from "./styles.ts";
import { Part } from "../lifecycle.ts";
import type { DocumentEditor } from "./document-editor.ts";

/// The mark for composed text, which starts at `start`.
interface ComposedMark {
  mark: TextStyle;
  start: RunPlace;
}

/// What more than one part of the text editor writes.
export class State extends Part<DocumentEditor> {
  /// A mark a toggle set on a collapsed caret, waiting for the next typed
  /// text, or null.
  pending: TextStyle | null = null;
  /// The handles on the frame held whole or the caret is in, or null.
  handles: HTMLElement | null = null;
  /// The pending mark for composed text and where that starts, or null.
  composedMark: ComposedMark | null = null;
  /// Undo and redo take all steps of one gesture together.
  gesture = 0;
  /// The first half of the ids this page mints.
  client = Math.floor(Math.random() * 0x7fffffff);
}
