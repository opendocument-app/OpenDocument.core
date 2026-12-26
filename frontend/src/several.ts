// One or several of a list's entries, by index.

/// The indices a call names, one or a list, each once and in order.
export function named(indices: number | number[]): number[] {
  // no `flat`, which Chrome has from 69 on
  const list = Array.isArray(indices) ? indices : [indices];
  return Array.from(new Set(list)).sort((a, b) => a - b);
}

/// @p all with those at @p indices together, from index @p to on.
export function moved<T>(all: T[], indices: number[], to: number): T[] {
  const left = all.filter((_, i) => !indices.includes(i));
  left.splice(to, 0, ...indices.map((i) => all[i]));
  return left;
}
