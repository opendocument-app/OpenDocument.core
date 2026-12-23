// The page the scripts of the viewport share, as core wrote it.

export const root = document.documentElement;
export const body = document.body;
export const paginationRoot = document.querySelector<HTMLElement>(
  "[data-odr-pagination]",
);

// The pages of a paged view (`single-page-layout.md`). The current one is
// kept as the element, so an insert or a removal before it keeps it.
export const single = body.getAttribute("data-odr-page-layout") === "single";
export const pageList = document.getElementsByClassName("odr-page");

// An image view, whose picture stands in the middle as a page alone does.
export const picture = body.classList.contains("odr-picture");
