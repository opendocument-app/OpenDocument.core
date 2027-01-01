// The blocks of a text document, which its pages are laid out from and a place
// in it is counted by.

/// The blocks in @p original, the `.odr-pagination-original` of a document, in
/// order and without headers and footers.
export function blocksOf(original: Element): HTMLElement[] {
  const blocks: HTMLElement[] = [];
  original
    .querySelectorAll(".odr-text-flow, .odr-page-inner")
    .forEach((container) => {
      const content =
        container.querySelector(":scope > .odr-page-body") ?? container;
      Array.from(content.children).forEach((child) => {
        if (
          !child.matches(
            ".odr-page-header, .odr-page-footer, style, script, template",
          )
        ) {
          blocks.push(child as HTMLElement);
        }
      });
    });
  return blocks;
}
