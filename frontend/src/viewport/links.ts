// Links into the document.

import { odr } from "../odr.ts";
import { withoutHash } from "./hash.ts";
import { remember } from "./hold.ts";
import { hashedPage } from "./pages.ts";
import { endSeek, seekPending } from "./seek.ts";

// The element @p hash names, as written or percent-encoded.
function hashedElement(hash: string): HTMLElement | null {
  const id = hash.slice(1);
  let element = document.getElementById(id);
  if (element === null) {
    try {
      element = document.getElementById(decodeURIComponent(id));
    } catch (e) {
      // a `%` that encodes nothing
    }
  }
  return element;
}

export function startLinks() {
  // On the document, as a chunk and a page box bring links later.
  document.addEventListener("click", (event) => {
    const link = (event.target as Element).closest('a[href^="#"]');
    if (link === null || event.defaultPrevented) {
      return;
    }
    // a click places the caret, or selects the cell
    if (odr.editing && odr.editing.isEnabled()) {
      event.preventDefault();
      return;
    }
    if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) {
      return;
    }
    const hash = link.getAttribute("href")!;
    const target = hashedElement(hash);
    const index = hashedPage(hash);
    endSeek();
    let pending = false;
    if (target !== null) {
      odr.chunks.show(target);
      pending = seekPending(target);
    }
    // An `about:srcdoc` frame resolves the link against the page that embeds
    // it, and following it would replace the document.
    if (withoutHash(document.baseURI) === withoutHash(document.URL)) {
      return;
    }
    event.preventDefault();
    if (pending) {
      return;
    }
    if (target !== null) {
      target.scrollIntoView({ block: "start", inline: "nearest" });
      remember();
    } else if (index !== null) {
      odr.setPage(index);
    }
  });
}
