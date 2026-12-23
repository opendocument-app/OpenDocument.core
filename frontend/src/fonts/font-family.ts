// The names in a `font-family` value.

// The first family in a CSSOM spelling, including quoted commas and escapes.
export function firstFamily(value: string | null | undefined): string {
  const match = /^\s*(?:"((?:[^"\\]|\\.)*)"|'((?:[^'\\]|\\.)*)'|([^,]*))/.exec(
    value || "",
  )!;
  const first =
    match[1] !== undefined
      ? match[1]
      : match[2] !== undefined
        ? match[2]
        : match[3].trim();
  return first.replace(
    /\\([0-9a-f]{1,6})[ \t\r\n\f]?|\\(.)/gi,
    (_, hex, escaped) => {
      if (hex === undefined) return escaped;
      const code = parseInt(hex, 16);
      return String.fromCodePoint(
        code === 0 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)
          ? 0xfffd
          : code,
      );
    },
  );
}
