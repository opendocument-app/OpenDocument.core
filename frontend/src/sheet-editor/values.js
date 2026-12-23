// What a cell takes as typed and shows: numbers, dates and times in the
// reader's own spelling, and as the document writes them.
(function () {
  "use strict";

  if (document.querySelector(".odr-sheet") === null) {
    return;
  }
  var odr = (window.odr = window.odr || {});
  /// What the parts of the sheet editor share; no API.
  var parts = (odr.sheetEditor = {});

  /// The document's decimal separator, defaulting to `.`.
  var DECIMAL = (function () {
    var locale = document.body.getAttribute("data-odr-locale");
    try {
      var parts = new Intl.NumberFormat(locale || "en").formatToParts(1.5);
      for (var i = 0; i < parts.length; ++i) {
        if (parts[i].type === "decimal") {
          return parts[i].value;
        }
      }
    } catch (e) {
      // a tag the browser does not know
    }
    return ".";
  })();
  var NUMBER = new RegExp(
    "^[+-]?([0-9]+(D[0-9]*)?|D[0-9]+)([eE][+-]?[0-9]+)?$".replace(
      /D/g,
      DECIMAL.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"),
    ),
  );

  // A date is typed in the document's order, else the reader's: a file that
  // states no locale has no order of its own. Gregorian and Latin digits, so
  // what `spell` writes `parse` reads back.
  var DATE_FORMAT = (function () {
    var options = {
      year: "numeric",
      month: "numeric",
      day: "numeric",
      timeZone: "UTC",
      calendar: "gregory",
      numberingSystem: "latn",
    };
    var locale =
      document.body.getAttribute("data-odr-locale") ||
      navigator.language ||
      "en-US";
    try {
      return new Intl.DateTimeFormat(locale, options);
    } catch (e) {
      return new Intl.DateTimeFormat("en-US", options);
    }
  })();

  /// The order of day, month and year, as `dmy`, and the sign between them.
  var DATE_ORDER = (function () {
    var order = "";
    var separator = null;
    DATE_FORMAT.formatToParts(Date.UTC(2025, 10, 22)).forEach(function (part) {
      if (
        part.type === "day" ||
        part.type === "month" ||
        part.type === "year"
      ) {
        order += part.type.charAt(0);
      } else if (part.type === "literal" && separator === null) {
        separator = part.value.trim() || part.value;
      }
    });
    return order.length === 3 && separator !== null
      ? { order: order, separator: separator }
      : { order: "mdy", separator: "/" };
  })();

  function escaped(text) {
    return text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  }

  var ISO_DATE = /^(\d{4})-(\d{1,2})-(\d{1,2})$/;
  var LOCAL_DATE = new RegExp(
    "^(\\d{1,4})\\s*S\\s*(\\d{1,2})\\s*S\\s*(\\d{1,4})\\s*S?$".replace(
      /S/g,
      escaped(DATE_ORDER.separator),
    ),
  );
  var TIME =
    /^(-?)(\d{1,4}):(\d{2})(?::(\d{2})(?:[.,](\d{1,3}))?)?(?:\s*([ap])\.?m?\.?)?$/i;

  /// Days since 1899-12-30, or null where the date is none.
  function civilDays(year, month, day) {
    var date = new Date(0);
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

  /// A typed date as days since 1899-12-30; a two-digit year below 30 is 20xx,
  /// as Excel reads one.
  function readDate(text) {
    var iso = ISO_DATE.exec(text);
    if (iso !== null) {
      return civilDays(Number(iso[1]), Number(iso[2]), Number(iso[3]));
    }
    var local = LOCAL_DATE.exec(text);
    if (local === null) {
      return null;
    }
    var parts = {};
    for (var i = 0; i < 3; ++i) {
      parts[DATE_ORDER.order.charAt(i)] = local[i + 1];
    }
    var year = Number(parts.y);
    if (parts.y.length <= 2) {
      year += year < 30 ? 2000 : 1900;
    }
    return civilDays(year, Number(parts.m), Number(parts.d));
  }

  /// A typed time as days; an hour past 23 or a sign is a duration, without
  /// `AM`/`PM`.
  function readTime(text) {
    var time = TIME.exec(text);
    if (time === null) {
      return null;
    }
    var hours = Number(time[2]);
    var minutes = Number(time[3]);
    var seconds = Number(time[4] || 0) + Number("0." + (time[5] || "0"));
    if (minutes > 59 || seconds >= 60) {
      return null;
    }
    if (time[6] !== undefined) {
      if (time[1] !== "" || hours < 1 || hours > 12) {
        return null;
      }
      hours = (hours % 12) + (time[6].toLowerCase() === "p" ? 12 : 0);
    }
    var result = (hours * 3600 + minutes * 60 + seconds) / 86400;
    return time[1] !== "" ? -result : result;
  }

  /// A date, a time, or a date and a time, or null.
  function readMoment(text) {
    var date = readDate(text);
    if (date !== null) {
      return { type: "date", number: date };
    }
    var time = readTime(text);
    if (time !== null) {
      return { type: "time", number: time };
    }
    // a date can hold spaces, `2. 1. 2025`, and so can a time, `6:00 PM`
    for (var split = text.search(/\s/); split > 0;) {
      date = readDate(text.slice(0, split));
      time = readTime(text.slice(split).trim());
      if (date !== null && time !== null && time >= 0 && time < 1) {
        return { type: "date", number: date + time };
      }
      var next = text.slice(split + 1).search(/\s/);
      split = next < 0 ? -1 : split + 1 + next;
    }
    return null;
  }

  /// Parses numbers and, on styled sheets, locale dates/times. Other input
  /// stays text; a leading apostrophe forces text.
  function parse(text) {
    var quoted = text.charAt(0) === "'";
    var content = quoted ? text.slice(1) : text;
    if (content === "") {
      return { type: "empty" };
    }
    var number = Number(content.replace(DECIMAL, "."));
    if (!quoted && NUMBER.test(content) && Number.isFinite(number)) {
      return {
        type: "number",
        number: number,
        text: content,
      };
    }
    var moment = quoted || !styles ? null : readMoment(content);
    if (moment !== null) {
      moment.text = content;
      return moment;
    }
    return { type: "string", text: content };
  }

  function twoDigits(value) {
    return (value < 10 ? "0" : "") + value;
  }

  /// @p seconds as `h:mm`, with seconds where it has them.
  function spellTime(seconds) {
    var magnitude = Math.abs(seconds);
    var result =
      (seconds < 0 ? "-" : "") +
      Math.floor(magnitude / 3600) +
      ":" +
      twoDigits(Math.floor(magnitude / 60) % 60);
    return magnitude % 60 !== 0
      ? result + ":" + twoDigits(magnitude % 60)
      : result;
  }

  /// A date or a time as the locale writes one, which `parse` reads back.
  function spellMoment(value) {
    // rounded as a whole, so 23:59:59.6 is the next day
    var seconds = Math.round(value.number * 86400);
    if (value.type === "time") {
      return spellTime(seconds);
    }
    var days = Math.floor(seconds / 86400);
    var date = DATE_FORMAT.format(new Date((days - 25569) * 86400000));
    var time = seconds - days * 86400;
    return time > 0 ? date + " " + spellTime(time) : date;
  }

  /// What the editor opens on: a formatted number its value, and a string
  /// that would not read back as itself the `'` that keeps it one.
  function spell(value) {
    if (value.type === "empty") {
      return "";
    }
    var text = value.text;
    if (value.type === "number" && !same(parse(text), value)) {
      return String(value.number).replace(".", DECIMAL);
    }
    if (
      (value.type === "date" || value.type === "time") &&
      !same(parse(text), value)
    ) {
      return spellMoment(value);
    }
    if (
      value.type === "string" &&
      (text.charAt(0) === "=" || !same(parse(text), value))
    ) {
      return "'" + text;
    }
    return text;
  }

  /// Replaces the characters @p swaps names outside a quoted string, a quoted
  /// sheet name and an array constant, which keeps the spelling of an `<f>`.
  /// The decimal sign @p decimal is one only ahead of a digit, so `STDEV.S`
  /// keeps its dot.
  function swapped(text, swaps, decimal) {
    var result = "";
    var quote = null;
    var braces = 0;
    for (var i = 0; i < text.length; ++i) {
      var c = text.charAt(i);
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

  /// A formula as an `<f>` spells it, the way the locale types it: where the
  /// decimal sign is `,`, a `;` goes between the arguments.
  function localized(input) {
    return DECIMAL === ","
      ? swapped(input, { ",": ";", ".": "," }, ".")
      : input;
  }

  /// What @p typed spells as an `<f>` does. `;` between arguments is taken in
  /// every locale.
  function delocalized(typed) {
    return DECIMAL === ","
      ? swapped(typed, { ";": ",", ",": "." }, ",")
      : swapped(typed, { ";": "," }, null);
  }

  /// Two numbers are the same where their values are, whatever the text, and
  /// two dates or times within half a second, the precision `spell` writes.
  function same(one, other) {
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
        return Math.abs(one.number - other.number) < 0.5 / 86400;
      default:
        return one.text === other.text;
    }
  }

  /// What a cell held as an op's `from`: its formula where it states one,
  /// else its value as `setCell` spells one.
  function fromValue(before, formula) {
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
  function formulaOf(cell) {
    return {
      formula: cell.getAttribute("data-odr-formula"),
      reads: cell.getAttribute("data-odr-reads"),
    };
  }

  // A csv states no style.
  var styles = document.body.getAttribute("data-odr-sheet-styles") !== "false";

  Object.assign(parts, {
    parse: parse,
    spell: spell,
    localized: localized,
    delocalized: delocalized,
    same: same,
    fromValue: fromValue,
    formulaOf: formulaOf,
    styles: styles,
  });
})();
