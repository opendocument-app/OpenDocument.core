// Copies paragraphs, not the fragments of them on the pages.

import { Part } from "../lifecycle.ts";
import type { Pagination } from "./pagination.ts";

export class Clipboard extends Part<Pagination> {
  readonly copy = (event: ClipboardEvent): true | undefined => {
    const s = this.context.selection();
    if (
      !this.owner.flow.active ||
      !s ||
      s.isCollapsed ||
      !event.clipboardData
    ) {
      return;
    }
    const selected = this.owner.view.inputRange(s.getRangeAt(0));
    if (!selected) {
      return;
    }
    const contents = selected.cloneContents();
    const plainFragment = contents.cloneNode(true) as DocumentFragment;
    plainFragment.querySelectorAll("br").forEach((br) => {
      br.replaceWith("\n");
    });
    const paragraphs = plainFragment.querySelectorAll("x-p");
    const plain = paragraphs.length
      ? Array.from(paragraphs)
          .map((p) => p.textContent)
          .join("\n")
      : plainFragment.textContent;
    const holder = document.createElement("div");
    holder.appendChild(contents);
    holder
      .querySelectorAll("[data-odr-id], [data-odr-source-bookmark]")
      .forEach((n) => {
        n.removeAttribute("data-odr-id");
        n.removeAttribute("data-odr-source-bookmark");
      });
    event.clipboardData.setData("text/plain", plain);
    event.clipboardData.setData("text/html", holder.innerHTML);
    event.preventDefault();
    return true;
  };
}
