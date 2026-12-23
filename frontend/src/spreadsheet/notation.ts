// How a sheet spells its columns and numbers, and a cell on the clipboard.

// The letters naming the column @p index, `A` for 0.
export function columnName(index: number) {
  let name = "";
  for (let n = index + 1; n > 0; n = Math.floor((n - 1) / 26)) {
    name = String.fromCharCode(65 + ((n - 1) % 26)) + name;
  }
  return name;
}

// A plain number states no value, only its rendered text. The last
// separator is the decimal one, which settles 1,234.56 against 1.234,56.
export function toNumber(text: string) {
  let cleaned = text.replace(/[^0-9,.eE+-]/g, "");
  if (cleaned.lastIndexOf(",") > cleaned.lastIndexOf(".")) {
    cleaned = cleaned.replace(/\./g, "").replace(",", ".");
  } else {
    cleaned = cleaned.replace(/,/g, "");
  }
  const value = parseFloat(cleaned);
  return isFinite(value) ? value : NaN;
}

/// A cell's text for the clipboard, quoted where it holds a tab, a line or
/// a quote, as spreadsheets paste it.
export function clipboardText(text: string) {
  return /[\t\n"]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
}
