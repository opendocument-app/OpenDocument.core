// What is pending, as `PdfFile::annotate` takes it.

import type { BlankPage, KeptPage } from "../../page-api";
import { isPageOp } from "./history.ts";
import { toUserSpace } from "./page-boxes.ts";
import type { Erasure, PendingMark } from "./types.ts";
import { Part } from "../lifecycle.ts";
import type { Annotations } from "./annotations.ts";

/// What `PdfFile::annotate` reads.
interface Annotated {
  version: number;
  annotations: object[];
  pages?: (KeptPage | BlankPage)[];
}

export class Payload extends Part<Annotations> {
  readonly keptPages = (): (KeptPage | BlankPage)[] => {
    return this.owner.pageLayout
      .arrangement()
      .map((slot) =>
        slot.blank === undefined
          ? { page: slot.page, rotate: slot.rotate }
          : { blank: true, rotate: slot.rotate },
      );
  };

  readonly payload = (): string => {
    const arranged = this.owner.history.pending.some(isPageOp);
    const kept = this.keptPages();
    const shown = kept.map((slot: Partial<KeptPage>) => slot.page);
    const result: Annotated = {
      version: arranged ? 2 : 1,
      annotations: this.owner.history.pending
        .filter(
          (a): a is PendingMark | Erasure =>
            !isPageOp(a) && shown.indexOf(a.page) !== -1,
        )
        .map((a) => {
          if (a.type === "erase") {
            return {
              page: a.page,
              type: "erase",
              reference: a.saved.split(" ").map(Number),
            };
          }
          const page = this.owner.pageBoxes.pageOf(a.page)!;
          if (a.type === "ink") {
            return {
              page: a.page,
              type: "ink",
              stamp: a.stamp === true,
              strokes: a.strokes.map((s) => {
                const out: number[] = [];
                for (let i = 0; i < s.length; i += 2) {
                  const p = toUserSpace(page, s[i], s[i + 1]);
                  out.push(p[0], p[1]);
                }
                return out;
              }),
              width: a.width,
              color: a.color,
            };
          }
          return {
            page: a.page,
            type: a.type,
            quads: a.boxes.map((b) => {
              // upper-left, upper-right, lower-left, lower-right
              const ul = toUserSpace(page, b[0], b[1]);
              const ur = toUserSpace(page, b[2], b[1]);
              const ll = toUserSpace(page, b[0], b[3]);
              const lr = toUserSpace(page, b[2], b[3]);
              return [ul[0], ul[1], ur[0], ur[1], ll[0], ll[1], lr[0], lr[1]];
            }),
            color: a.color,
          };
        }),
    };
    if (arranged) {
      result.pages = kept;
    }
    return JSON.stringify(result);
  };
}
