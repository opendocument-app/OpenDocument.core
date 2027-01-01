// Copies handed to a host, which it may change.

export function copyArrays<T>(value: T): T {
  return Array.isArray(value) ? (value.map(copyArrays) as T) : value;
}

export function snapshot<T extends object>(value: T): T {
  const copy = {} as T;
  (Object.keys(value) as (keyof T)[]).forEach((key) => {
    copy[key] = copyArrays(value[key]);
  });
  return copy;
}
