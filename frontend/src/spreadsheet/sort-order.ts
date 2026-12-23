// The order a sort puts the cells of a column in.

// Numbers, then text, then blanks: no column is forced into one kind.
export const NUMBER = 0;
export const TEXT = 1;
export const BLANK = 2;

export interface SortKey {
  rank: number;
  value: number | string;
}

/// Compares two cells, @p direction being 1 upwards and -1 downwards.
/// A blank is an absent value, not the smallest one, so it stays last either
/// way round.
export function compareKeys(x: SortKey, y: SortKey, direction: number) {
  if (x.rank === BLANK || y.rank === BLANK) {
    return x.rank === y.rank ? 0 : x.rank === BLANK ? 1 : -1;
  }
  if (x.rank !== y.rank) {
    return (x.rank - y.rank) * direction;
  }
  const result =
    x.rank === NUMBER
      ? (x.value as number) - (y.value as number)
      : (x.value as string).localeCompare(y.value as string, undefined, {
          numeric: true,
        });
  return result * direction;
}
