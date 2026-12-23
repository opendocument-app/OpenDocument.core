// How the items of a list are counted, as the core counts them.

import type { ListNumberFormat } from "../../page-api";

type LevelFormat = ListNumberFormat | "bullet" | "none";

/// How a level of a list is marked.
export interface ListLevel {
  format: LevelFormat;
  label: string;
  start: number;
}

export function isOrdered(format: LevelFormat) {
  return format !== "bullet" && format !== "none";
}

/// `format_list_number` of `common/list_numbering.cpp`.
function formatNumber(format: LevelFormat, number: number) {
  const letters = function (base: number) {
    let result = "";
    for (let n = number; n > 0; n = Math.floor((n - 1) / 26)) {
      result = String.fromCharCode(base + ((n - 1) % 26)) + result;
    }
    return result;
  };
  const roman = function () {
    if (number === 0 || number > 3999) {
      return String(number);
    }
    const values = [1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1];
    const symbols = "M CM D CD C XC L XL X IX V IV I".split(" ");
    let result = "";
    for (let i = 0, n = number; i < values.length; ++i) {
      for (; n >= values[i]; n -= values[i]) {
        result += symbols[i];
      }
    }
    return result;
  };
  switch (format) {
    case "decimal":
      return String(number);
    case "decimal_zero":
      return (number < 10 ? "0" : "") + number;
    case "letter_lower":
      return letters(97);
    case "letter_upper":
      return letters(65);
    case "roman_lower":
      return roman().toLowerCase();
    case "roman_upper":
      return roman();
    default:
      return "";
  }
}

/// `ListCounter` of `common/list_numbering.cpp`: the counters of one list,
/// by level.
export class Counter {
  numbers: (number | null)[] = [];
  formats: LevelFormat[] = [];

  advance(level: number, definition: ListLevel) {
    const current = this.numbers[level];
    this.numbers[level] = current == null ? definition.start : current + 1;
    this.formats[level] = definition.format;
    this.numbers.length = level + 1;
    if (definition.format === "bullet") {
      return definition.label;
    }
    const label = definition.label;
    let result = "";
    for (let i = 0; i < label.length;) {
      let placeholder = 0;
      if (i + 1 < label.length) {
        if (label[i] === "%" && label[i + 1] >= "1" && label[i + 1] <= "9") {
          placeholder = Number(label[i + 1]);
        } else if (label[i] === "\u0001") {
          placeholder = label.charCodeAt(i + 1);
        }
      }
      if (placeholder === 0) {
        result += label[i++];
        continue;
      }
      if (placeholder - 1 < this.numbers.length) {
        const number = this.numbers[placeholder - 1];
        result += formatNumber(
          this.formats[placeholder - 1] || "decimal",
          number == null ? 1 : number,
        );
      }
      i += 2;
    }
    return result;
  }
  start(level: number, definition: ListLevel) {
    if (this.numbers[level] == null) {
      this.numbers[level] = definition.start;
      this.formats[level] = definition.format;
    }
  }
}
