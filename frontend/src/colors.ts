// Colours as an op spells them, `#rrggbb`.

/// `#rrggbb` for a computed `rgb(…)`, null for a transparent one.
export function hexOf(computed: string) {
  const match = /^rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)$/.exec(
    computed,
  );
  if (match === null || (match[4] !== undefined && Number(match[4]) === 0)) {
    return null;
  }
  let hex = "#";
  for (let i = 1; i <= 3; ++i) {
    hex += `0${Number(match[i]).toString(16)}`.slice(-2);
  }
  return hex;
}

/// The colour automatic text takes on @p fill.
export function automaticOn(fill: string) {
  const rgb = parseInt(fill.slice(1), 16);
  const dark =
    299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) < 128000;
  return dark ? "#ffffff" : "initial";
}
