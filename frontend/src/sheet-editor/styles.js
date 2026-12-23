// How a cell looks: reading its style, painting one, and the fill the dark
// theme shows for it.
(function () {
  "use strict";

  if (document.querySelector(".odr-sheet") === null) {
    return;
  }
  var odr = window.odr;
  var parts = odr.sheetEditor;

  function setAttribute(cell, name, value) {
    if (value === null) {
      cell.removeAttribute(name);
    } else {
      cell.setAttribute(name, value);
    }
  }
  var TOGGLES = ["bold", "italic", "underline", "strikethrough"];
  var KEYS = TOGGLES.concat(["color", "size", "fill", "align"]);

  /// `#rrggbb` for a computed `rgb(…)`, null for a transparent one.
  function hexOf(computed) {
    var match = /^rgba?\((\d+),\s*(\d+),\s*(\d+)(?:,\s*([\d.]+))?\)$/.exec(
      computed,
    );
    if (match === null || (match[4] !== undefined && Number(match[4]) === 0)) {
      return null;
    }
    var hex = "#";
    for (var i = 1; i <= 3; ++i) {
      hex += ("0" + Number(match[i]).toString(16)).slice(-2);
    }
    return hex;
  }

  // `html::dark_fill`: the lightness mirrored in oklab into the band from
  // the dark page to the lightest ground its text reads on, the hue kept.
  function toLinear(c) {
    c /= 255;
    return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
  }

  function toOklab(r, g, b) {
    r = toLinear(r);
    g = toLinear(g);
    b = toLinear(b);
    var l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    var m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    var s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return [
      0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s,
      1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
      0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s,
    ];
  }

  function toLinearRgb(lab) {
    var l = Math.pow(lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2], 3);
    var m = Math.pow(lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2], 3);
    var s = Math.pow(lab[0] - 0.0894841775 * lab[1] - 1.291485548 * lab[2], 3);
    return [
      4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
      -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
      -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s,
    ];
  }

  function inGamut(rgb) {
    return rgb.every(function (c) {
      return c >= -1e-9 && c <= 1 + 1e-9;
    });
  }

  var PAGE = toOklab(0x16, 0x1b, 0x22);
  var LIGHTEST = 0.5;

  function darkFill(hex) {
    var source = toOklab(
      parseInt(hex.slice(1, 3), 16),
      parseInt(hex.slice(3, 5), 16),
      parseInt(hex.slice(5, 7), 16),
    );
    var t = 1 - source[0];
    var lab = [
      PAGE[0] + t * (LIGHTEST - PAGE[0]),
      PAGE[1] * (1 - t) + source[1],
      PAGE[2] * (1 - t) + source[2],
    ];
    if (!inGamut(toLinearRgb(lab))) {
      var low = 0;
      var high = 1;
      for (var i = 0; i < 20; ++i) {
        var mid = (low + high) / 2;
        if (inGamut(toLinearRgb([lab[0], lab[1] * mid, lab[2] * mid]))) {
          low = mid;
        } else {
          high = mid;
        }
      }
      lab = [lab[0], lab[1] * low, lab[2] * low];
    }
    return (
      "#" +
      toLinearRgb(lab)
        .map(function (c) {
          c = c <= 0.0031308 ? c * 12.92 : 1.055 * Math.pow(c, 1 / 2.4) - 0.055;
          var byte = Math.round(Math.min(Math.max(c, 0), 1) * 255);
          return ("0" + byte.toString(16)).slice(-2);
        })
        .join("")
    );
  }

  /// The blocks a cell's text sits in, the cell itself where it writes its
  /// string straight in.
  function holdersOf(cell) {
    var blocks = cell.querySelectorAll(":scope>x-p");
    return blocks.length > 0 ? Array.prototype.slice.call(blocks) : [cell];
  }

  /// The style the cell shows, as the wire spells it; computed, so what the
  /// hoisted classes give it counts.
  function styleOf(cell) {
    var text = cell.querySelector("x-s") || cell.querySelector("x-p") || cell;
    var computed = getComputedStyle(text);
    var lines = "";
    for (var node = text; node !== null; node = node.parentElement) {
      lines += " " + getComputedStyle(node).textDecorationLine;
      if (node === cell) {
        break;
      }
    }
    var weight = computed.fontWeight;
    var px = parseFloat(computed.fontSize);
    // the dark sheet paints `--odr-dark-fill`, and `--odr-fill` keeps the
    // colour it stands for
    var cellStyle = getComputedStyle(cell);
    var stated = cellStyle.getPropertyValue("--odr-fill").trim();
    var align = getComputedStyle(holdersOf(cell)[0]).textAlign;
    return {
      bold: weight === "bold" || Number(weight) >= 600,
      italic:
        computed.fontStyle === "italic" || computed.fontStyle === "oblique",
      underline: lines.indexOf("underline") !== -1,
      strikethrough: lines.indexOf("line-through") !== -1,
      color: hexOf(computed.color),
      size: isNaN(px) ? null : String(Math.round(px * 75) / 100) + "pt",
      fill:
        stated === ""
          ? hexOf(cellStyle.backgroundColor)
          : /^#[0-9a-f]{6}$/i.test(stated)
            ? stated.toLowerCase()
            : null,
      align:
        align === "center"
          ? "center"
          : align === "right" || align === "end"
            ? "right"
            : align === "left" || align === "start"
              ? "left"
              : null,
    };
  }

  /// The colour each interned cell style states, by its class, which
  /// `StyleRegistry` writes as `.c0.c0.c0`.
  function internedColors() {
    var colors = new Map();
    document.querySelectorAll("style").forEach(function (element) {
      // old WebViews give some elements no sheet
      if (element.sheet === null) {
        return;
      }
      Array.prototype.forEach.call(element.sheet.cssRules, function (rule) {
        var name = /^\.(\w+)\.\1\.\1$/.exec(rule.selectorText || "");
        if (name !== null && rule.style.color !== "") {
          colors.set(name[1], rule.style.color);
        }
      });
    });
    return colors;
  }

  /// The colour the text of @p cell states, null for automatic or none; the
  /// computed one is also what a fill or the dark sheet makes of it.
  function statedColor(cell, interned) {
    var node = cell.querySelector("x-s") || cell.querySelector("x-p") || cell;
    for (; ; node = node.parentElement) {
      var color = node.style.color;
      for (var i = 0; i < node.classList.length && color === ""; ++i) {
        color = interned.get(node.classList[i]) || "";
      }
      if (color !== "") {
        return hexOf(color);
      }
      if (node === cell) {
        return null;
      }
    }
  }

  /// The `style` attribute of the cell and of each element in it, which is
  /// all a format writes.
  function snapshot(cell) {
    return [cell]
      .concat(Array.prototype.slice.call(cell.querySelectorAll("x-p,x-s")))
      .map(function (node) {
        return { node: node, style: node.getAttribute("style") };
      });
  }

  function restore(shot) {
    for (var i = 0; i < shot.length; ++i) {
      if (shot[i].style === null) {
        shot[i].node.removeAttribute("style");
      } else {
        shot[i].node.setAttribute("style", shot[i].style);
      }
    }
  }

  /// Writes @p style onto the cell as the renderer would: the cell and every
  /// run in it take the text keys, the blocks take the lines and the
  /// alignment, and a fill carries the colour the dark sheet paints.
  function paintCell(cell, style) {
    var texts = [cell].concat(
      Array.prototype.slice.call(cell.querySelectorAll("x-p,x-s")),
    );
    var runs = cell.querySelectorAll("x-s");
    var holders = holdersOf(cell);
    var shown = styleOf(cell);
    texts.forEach(function (node) {
      if (style.bold !== undefined) {
        node.style.fontWeight = style.bold ? "bold" : "normal";
      }
      if (style.italic !== undefined) {
        node.style.fontStyle = style.italic ? "italic" : "normal";
      }
      if (style.color !== undefined) {
        node.style.color =
          style.color === null ? odr.editing.automaticColor(node) : style.color;
      }
      if (style.size !== undefined) {
        node.style.fontSize = style.size;
      }
    });
    if (style.underline !== undefined || style.strikethrough !== undefined) {
      var lines = [];
      if (style.underline !== undefined ? style.underline : shown.underline) {
        lines.push("underline");
      }
      if (
        style.strikethrough !== undefined
          ? style.strikethrough
          : shown.strikethrough
      ) {
        lines.push("line-through");
      }
      holders.forEach(function (node) {
        node.style.textDecorationLine =
          lines.length === 0 ? "none" : lines.join(" ");
      });
      for (var i = 0; i < runs.length; ++i) {
        runs[i].style.textDecorationLine = "none";
      }
    }
    if (style.align !== undefined) {
      // null follows the value type, also after a later write changes it
      holders
        .concat(holders[0] === cell ? [] : [cell])
        .forEach(function (node) {
          node.style.textAlign =
            style.align !== null
              ? style.align
              : node === cell
                ? "var(--odr-align-by-type)"
                : "inherit";
        });
    }
    if (style.fill !== undefined) {
      var fill = style.fill === null ? "transparent" : style.fill;
      cell.style.backgroundColor = fill;
      if (style.fill === null) {
        cell.style.setProperty("--odr-auto-color", "inherit");
      } else {
        var rgb = parseInt(style.fill.slice(1), 16);
        var dark =
          299 * (rgb >> 16) + 587 * ((rgb >> 8) & 255) + 114 * (rgb & 255) <
          128000;
        cell.style.setProperty(
          "--odr-auto-color",
          dark ? "#ffffff" : "initial",
        );
      }
      cell.style.setProperty("--odr-fill", fill);
      cell.style.setProperty(
        "--odr-dark-fill",
        style.fill === null ? "transparent" : darkFill(style.fill),
      );
    }
  }

  var COLOR = /^#[0-9a-f]{6}$/i;
  var SIZE = /^[0-9]*\.?[0-9]+(pt|px|in|cm|mm|pc)$/;

  /// Whether @p style is one the op can carry.
  function valid(style) {
    return Object.keys(style).every(function (key) {
      var value = style[key];
      if (TOGGLES.indexOf(key) !== -1) {
        return typeof value === "boolean";
      }
      if (key === "color" || key === "fill") {
        return value === null || COLOR.test(value);
      }
      if (key === "size") {
        return SIZE.test(value);
      }
      if (key === "align") {
        return (
          value === null ||
          value === "left" ||
          value === "center" ||
          value === "right"
        );
      }
      return false;
    });
  }

  /// @p rows as runs of neighbours, the last one first, so that deleting one
  /// moves none of the others.
  function runsOf(rows) {
    var runs = [];
    rows
      .slice()
      .sort(function (one, other) {
        return other - one;
      })
      .forEach(function (row) {
        var run = runs[runs.length - 1];
        if (run !== undefined && run.index === row + 1) {
          run.index = row;
          run.count += 1;
        } else {
          runs.push({ index: row, count: 1 });
        }
      });
    return runs;
  }

  Object.assign(parts, {
    setAttribute: setAttribute,
    TOGGLES: TOGGLES,
    KEYS: KEYS,
    styleOf: styleOf,
    internedColors: internedColors,
    statedColor: statedColor,
    snapshot: snapshot,
    restore: restore,
    paintCell: paintCell,
    valid: valid,
    runsOf: runsOf,
  });
})();
