// What a cell takes as typed and shows: numbers, dates and times in the
// reader's own spelling, and as the document writes them.

import type { CellValue } from "../odr.ts";
import { Part } from "../lifecycle.ts";
import type { SheetEditing } from "./sheet-editing.ts";

/// What `setCell` writes into a cell.
export type WrittenValue = CellValue | { type: "formula"; formula: string };

/// What a formula cell states, both null for another cell.
export interface CellFormula {
  formula: string | null;
  reads: string | null;
}

interface Moment {
  type: "date" | "time";
  /// In days, a date since 1899-12-30.
  number: number;
}

/// The document's decimal separator, defaulting to `.`.
function decimalOf(locale: string | null) {
  try {
    // between two digits, some of which take two units
    const spelled = new Intl.NumberFormat(locale || "en").format(1.5);
    return Array.from(spelled).slice(1, -1).join("");
  } catch {
    // a tag the browser does not know
    return ".";
  }
}

function numberOf(decimal: string) {
  return new RegExp(
    "^[+-]?([0-9]+(D[0-9]*)?|D[0-9]+)([eE][+-]?[0-9]+)?$".replace(
      /D/g,
      decimal.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"),
    ),
  );
}

// A date is typed in the document's order, else the reader's: a file that
// states no locale has no order of its own. Gregorian and Latin digits, so
// what `spell` writes `parse` reads back.
function dateFormatOf(stated: string | null) {
  const options: Intl.DateTimeFormatOptions = {
    year: "numeric",
    month: "numeric",
    day: "numeric",
    timeZone: "UTC",
  };
  // without extensions of its own, which the ones below would repeat
  const locale = (stated || navigator.language || "en-US").split(/-[ux]-/)[0];
  try {
    // the options of the same meaning came with Chrome 80
    return new Intl.DateTimeFormat(`${locale}-u-ca-gregory-nu-latn`, options);
  } catch {
    return new Intl.DateTimeFormat("en-US", options);
  }
}

/// The order of day, month and year, as `dmy`, and the sign between them.
function dateOrderOf(format: Intl.DateTimeFormat) {
  let order = "";
  let separator: string | null = null;
  format.formatToParts(Date.UTC(2025, 10, 22)).forEach((part) => {
    if (part.type === "day" || part.type === "month" || part.type === "year") {
      order += part.type.charAt(0);
    } else if (part.type === "literal" && separator === null) {
      separator = part.value.trim() || part.value;
    }
  });
  return order.length === 3 && separator !== null
    ? { order, separator }
    : { order: "mdy", separator: "/" };
}

function escaped(text: string) {
  return text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
}

const ISO_DATE = /^(\d{4})-(\d{1,2})-(\d{1,2})$/;

function localDateOf(separator: string) {
  return new RegExp(
    "^(\\d{1,4})\\s*S\\s*(\\d{1,2})\\s*S\\s*(\\d{1,4})\\s*S?$".replace(
      /S/g,
      escaped(separator),
    ),
  );
}

const TIME =
  /^(-?)(\d{1,4}):(\d{2})(?::(\d{2})(?:[.,](\d{1,3}))?)?(?:\s*([ap])\.?m?\.?)?$/i;

/// Days since 1899-12-30, or null where the date is none.
function civilDays(year: number, month: number, day: number) {
  const date = new Date(0);
  date.setUTCFullYear(year, month - 1, day);
  if (
    date.getUTCFullYear() !== year ||
    date.getUTCMonth() !== month - 1 ||
    date.getUTCDate() !== day
  ) {
    return null;
  }
  return date.getTime() / 86400000 + 25569;
}

/// A typed time as days; an hour past 23 or a sign is a duration, without
/// `AM`/`PM`.
function readTime(text: string) {
  const time = TIME.exec(text);
  if (time === null) {
    return null;
  }
  let hours = Number(time[2]);
  const minutes = Number(time[3]);
  const seconds = Number(time[4] || 0) + Number(`0.${time[5] || "0"}`);
  if (minutes > 59 || seconds >= 60) {
    return null;
  }
  if (time[6] !== undefined) {
    if (time[1] !== "" || hours < 1 || hours > 12) {
      return null;
    }
    hours = (hours % 12) + (time[6].toLowerCase() === "p" ? 12 : 0);
  }
  const result = (hours * 3600 + minutes * 60 + seconds) / 86400;
  return time[1] !== "" ? -result : result;
}

function twoDigits(value: number) {
  return (value < 10 ? "0" : "") + value;
}

/// @p seconds as `h:mm`, with seconds where it has them.
function spellTime(seconds: number) {
  const magnitude = Math.abs(seconds);
  const result = `${
    (seconds < 0 ? "-" : "") + Math.floor(magnitude / 3600)
  }:${twoDigits(Math.floor(magnitude / 60) % 60)}`;
  return magnitude % 60 !== 0
    ? `${result}:${twoDigits(magnitude % 60)}`
    : result;
}

/// Replaces the characters @p swaps names outside a quoted string, a quoted
/// sheet name and an array constant, which keeps the spelling of an `<f>`.
/// The decimal sign @p decimal is one only ahead of a digit, so `STDEV.S`
/// keeps its dot.
function swapped(
  text: string,
  swaps: Record<string, string>,
  decimal: string | null,
) {
  let result = "";
  let quote: string | null = null;
  let braces = 0;
  for (let i = 0; i < text.length; ++i) {
    let c = text.charAt(i);
    if (quote !== null) {
      quote = c === quote ? null : quote;
    } else if (c === '"' || c === "'") {
      quote = c;
    } else if (c === "{" || c === "}") {
      braces += c === "{" ? 1 : -1;
    } else if (
      braces === 0 &&
      swaps[c] !== undefined &&
      (c !== decimal || /[0-9]/.test(text.charAt(i + 1)))
    ) {
      c = swaps[c];
    }
    result += c;
  }
  return result;
}

/// Two numbers are the same where their values are, whatever the text, and
/// two dates or times within half a second, the precision `spell` writes.
export function same(one: CellValue, other: CellValue) {
  if (one.type !== other.type) {
    return false;
  }
  switch (one.type) {
    case "empty":
      return true;
    case "number":
      return one.number === other.number;
    case "date":
    case "time":
      return Math.abs(one.number - other.number!) < 0.5 / 86400;
    default:
      return one.text === other.text;
  }
}

/// What a cell held as an op's `from`: its formula where it states one,
/// else its value as `setCell` spells one.
export function fromValue(
  before: CellValue,
  formula: CellFormula,
): WrittenValue {
  if (formula.formula !== null) {
    return { type: "formula", formula: formula.formula };
  }
  switch (before.type) {
    case "empty":
    case "number":
    case "date":
    case "time":
    case "string":
      return before;
    default:
      return { type: "string", text: before.text || "" };
  }
}

/// The formula a cell states, and what it reads, both null for none.
export function formulaOf(cell: Element): CellFormula {
  return {
    formula: cell.getAttribute("data-odr-formula"),
    reads: cell.getAttribute("data-odr-reads"),
  };
}

export class Values extends Part<SheetEditing> {
  private readonly locale = this.context.root.getAttribute("data-odr-locale");
  private readonly decimal = decimalOf(this.locale);
  private readonly number = numberOf(this.decimal);
  private readonly dateFormat = dateFormatOf(this.locale);
  private readonly dateOrder = dateOrderOf(this.dateFormat);
  private readonly localDate = localDateOf(this.dateOrder.separator);

  // A csv states no style.
  readonly styles =
    this.context.root.getAttribute("data-odr-sheet-styles") !== "false";

  /// A typed date as days since 1899-12-30; a two-digit year below 30 is 20xx,
  /// as Excel reads one.
  private readDate(text: string) {
    const iso = ISO_DATE.exec(text);
    if (iso !== null) {
      return civilDays(Number(iso[1]), Number(iso[2]), Number(iso[3]));
    }
    const local = this.localDate.exec(text);
    if (local === null) {
      return null;
    }
    const parts: Record<string, string> = {};
    for (let i = 0; i < 3; ++i) {
      parts[this.dateOrder.order.charAt(i)] = local[i + 1];
    }
    let year = Number(parts.y);
    if (parts.y.length <= 2) {
      year += year < 30 ? 2000 : 1900;
    }
    return civilDays(year, Number(parts.m), Number(parts.d));
  }

  /// A date, a time, or a date and a time, or null.
  private readMoment(text: string): Moment | null {
    let date = this.readDate(text);
    if (date !== null) {
      return { type: "date", number: date };
    }
    let time = readTime(text);
    if (time !== null) {
      return { type: "time", number: time };
    }

    // a date can hold spaces, `2. 1. 2025`, and so can a time, `6:00 PM`
    for (let split = text.search(/\s/); split > 0;) {
      date = this.readDate(text.slice(0, split));
      time = readTime(text.slice(split).trim());
      if (date !== null && time !== null && time >= 0 && time < 1) {
        return { type: "date", number: date + time };
      }
      const next = text.slice(split + 1).search(/\s/);
      split = next < 0 ? -1 : split + 1 + next;
    }
    return null;
  }

  /// Parses numbers and, on styled sheets, locale dates/times. Other input
  /// stays text; a leading apostrophe forces text.
  parse(text: string): CellValue {
    const quoted = text.startsWith("'");
    const content = quoted ? text.slice(1) : text;
    if (content === "") {
      return { type: "empty" };
    }
    const number = Number(content.replace(this.decimal, "."));
    if (!quoted && this.number.test(content) && Number.isFinite(number)) {
      return {
        type: "number",
        number,
        text: content,
      };
    }
    const moment = quoted || !this.styles ? null : this.readMoment(content);
    if (moment !== null) {
      return Object.assign(moment, { text: content });
    }
    return { type: "string", text: content };
  }

  /// A date or a time as the locale writes one, which `parse` reads back.
  private spellMoment(value: Moment) {
    // rounded as a whole, so 23:59:59.6 is the next day
    const seconds = Math.round(value.number * 86400);
    if (value.type === "time") {
      return spellTime(seconds);
    }
    const days = Math.floor(seconds / 86400);
    const date = this.dateFormat.format(new Date((days - 25569) * 86400000));
    const time = seconds - days * 86400;
    return time > 0 ? `${date} ${spellTime(time)}` : date;
  }

  /// What the editor opens on: a formatted number its value, and a string
  /// that would not read back as itself the `'` that keeps it one.
  spell(value: CellValue) {
    if (value.type === "empty") {
      return "";
    }
    const text = value.text;
    if (value.type === "number" && !same(this.parse(text), value)) {
      return String(value.number).replace(".", this.decimal);
    }
    if (
      (value.type === "date" || value.type === "time") &&
      !same(this.parse(text), value)
    ) {
      return this.spellMoment(value as Moment);
    }
    if (
      value.type === "string" &&
      (text.startsWith("=") || !same(this.parse(text), value))
    ) {
      return `'${text}`;
    }
    return text;
  }

  /// A formula as an `<f>` spells it, the way the locale types it: where the
  /// decimal sign is `,`, a `;` goes between the arguments.
  localized(input: string) {
    return this.decimal === ","
      ? swapped(input, { ",": ";", ".": "," }, ".")
      : input;
  }

  /// What @p typed spells as an `<f>` does. `;` between arguments is taken in
  /// every locale.
  delocalized(typed: string) {
    return this.decimal === ","
      ? swapped(typed, { ";": ",", ",": "." }, ",")
      : swapped(typed, { ";": "," }, null);
  }
}
