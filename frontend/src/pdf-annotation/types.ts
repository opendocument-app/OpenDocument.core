// The marks of a pdf, the pages of it, and the gestures that change them.

import type { InkAnnotation, MarkupAnnotation } from "../../page-api";

export type Point = [x: number, y: number];

export type Size = [width: number, height: number];

/// In page-box points.
export type Box = [left: number, top: number, right: number, bottom: number];

/// In client coordinates.
export interface ClientBox {
  left: number;
  top: number;
  right: number;
  bottom: number;
}

/// What tells a mark of the file: `saved` is its object, and `id` is made of
/// that and the page.
interface Saved {
  id: string;
  saved: string;
}

interface NotSaved {
  saved?: undefined;
}

export type PendingInk = InkAnnotation & NotSaved;

export type PendingMark = PendingInk | (MarkupAnnotation & NotSaved);

export type SavedInk = Omit<InkAnnotation, "id"> & Saved;

export type SavedMark =
  | SavedInk
  | (Pick<MarkupAnnotation, "page" | "boxes"> & Saved & { type: "markup" });

/// Takes a mark off the file.
export interface Erasure {
  id: number;
  type: "erase";
  page: number;
  saved: string;
}

export type PageChange =
  | { op: "remove"; pages: number[] }
  /// `to` is the index the first of the pages ends at.
  | { op: "move"; pages: number[]; to: number }
  | { op: "rotate"; pages: number[]; degrees: number }
  /// `to` is the index the first of the copies gets.
  | { op: "copy"; pages: number[]; to: number }
  /// A blank page, or those of `from`.
  | { op: "insert"; index: number; from?: OtherPage[] };

/// A page, by index, of the pdf the host calls `source`.
export interface OtherPage {
  source: string;
  page: number;
}

export type PageOp = PageChange & { id: number; type: "page" };

export type Entry = PendingMark | Erasure | PageOp;

/// A page of the arrangement: one of the document or, with `source`, of another
/// pdf, else a blank one, by the id of the op that added it.
export type Slot =
  | { page: number; source?: string; blank?: undefined; rotate: number }
  | { blank: number | string; page?: undefined; rotate: number };

export interface StampShape {
  strokes: number[][];
  width: number;
  height: number;
}

interface Gesture {
  page: HTMLElement;
  pointer: number;
}

export interface Placing extends Gesture {
  annotation: PendingInk;
  from: Point;
}

export interface Erasing extends Gesture {
  at: Point;
  saved: SavedMark[];
  erased: boolean;
}

export interface Adjusting extends Gesture {
  mark: PendingInk | SavedInk;
  strokes: number[][] | null;
  corner: string | null;
  from: Point;
}
