import { defineRouteMiddleware } from "@astrojs/starlight/route-data";

import { groupLabel, languages } from "./references.mjs";

const labels = new Map(
  languages.map((language) => [groupLabel(language), language]),
);

/** The menu is the same on every page, but for the language of the current
 * reference, which opens in its place. */
export const onRequest = defineRouteMiddleware((context) => {
  const route = context.locals.starlightRoute;
  const current = languages.find(({ id }) =>
    context.url.pathname.startsWith(`/${id}/`),
  );
  const own = route.sidebar.find(
    (entry) => current && entry.label === groupLabel(current),
  );
  route.sidebar = route.sidebar.filter((entry) => !labels.has(entry.label));
  if (!current || own?.type !== "group") {
    if (
      languages.some(({ id }) =>
        route.pagination.next?.href.startsWith(`/${id}/`),
      )
    ) {
      route.pagination.next = undefined;
    }
    return;
  }
  route.sidebar = route.sidebar.map((group) => {
    if (group.type !== "group" || group.label !== "API reference") return group;
    const entries = group.entries.map((entry) =>
      entry.label === current.label
        ? {
            ...own,
            label: entry.label,
            collapsed: false,
            entries: [{ ...entry, label: "Overview" }, ...own.entries],
          }
        : entry,
    );
    return { ...group, entries };
  });
  route.pagination = { prev: undefined, next: undefined };
});
