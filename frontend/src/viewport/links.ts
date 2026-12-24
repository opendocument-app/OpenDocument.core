// Links into the document.

import { withoutHash } from "./hash.ts";
import { Part } from "../lifecycle.ts";
import type { Viewport } from "./viewport.ts";

export class Links extends Part<Viewport> {
  // The element @p hash names, as written or percent-encoded.
  private hashedElement(hash: string): HTMLElement | null {
    const id = hash.slice(1);
    let element = this.named(id);
    if (element === null) {
      try {
        element = this.named(decodeURIComponent(id));
      } catch (e) {
        // a `%` that encodes nothing
      }
    }
    return element;
  }

  private named(id: string) {
    return id === "" ? null : this.context.find(`[id="${CSS.escape(id)}"]`);
  }

  startLinks() {
    // On the document, as a chunk and a page box bring links later.
    this.context.listen(document, "click", (event) => {
      const link = (event.target as Element).closest('a[href^="#"]');
      if (link === null || event.defaultPrevented || !this.context.has(link)) {
        return;
      }
      // a click places the caret, or selects the cell
      if (this.api.editing && this.api.editing.isEnabled()) {
        event.preventDefault();
        return;
      }
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) {
        return;
      }
      const hash = link.getAttribute("href")!;
      const target = this.hashedElement(hash);
      const index = this.owner.pages.hashedPage(hash);
      this.owner.seeker.endSeek();
      let pending = false;
      if (target !== null) {
        this.parts.chunks!.show(target);
        pending = this.owner.seeker.seekPending(target);
      }
      // An `about:srcdoc` frame resolves the link against the page that embeds
      // it, and following it would replace the document. The hash of the window
      // is not that of a document in a part of it.
      if (
        this.context.whole &&
        withoutHash(document.baseURI) === withoutHash(document.URL)
      ) {
        return;
      }
      event.preventDefault();
      if (pending) {
        return;
      }
      if (target !== null) {
        this.context.port.reveal(target, { block: "start", inline: "nearest" });
        this.owner.hold.remember();
      } else if (index !== null) {
        this.api.setPage(index);
      }
    });
  }
}
