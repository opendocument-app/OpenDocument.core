// The fonts a view names and cannot draw, and fonts a host adds late; see
// `docs/design/font-sources.md`.
(function () {
  "use strict";
  var odr = (window.odr = window.odr || {});
  if (!window.FontFace || !document.fonts) return;

  var generic =
    /^(serif|sans-serif|monospace|cursive|fantasy|system-ui|math|emoji|fangsong)$/i;

  // The first family of each `font-family` the view states, inline or in a
  // rule, as core writes it. A `var()` is the viewer's own font, not the
  // document's.
  function families() {
    var seen = {};
    var result = [];
    function take(value) {
      if (/var\(/.test(value || "")) return;
      var first = (value || "")
        .split(",")[0]
        .trim()
        .replace(/^['"]|['"]$/g, "");
      if (first && !generic.test(first) && !seen[first.toLowerCase()]) {
        seen[first.toLowerCase()] = true;
        result.push(first);
      }
    }
    var styled = document.querySelectorAll('[style*="font-family"]');
    for (var i = 0; i < styled.length; ++i) take(styled[i].style.fontFamily);
    for (var s = 0; s < document.styleSheets.length; ++s) {
      var rules;
      try {
        rules = document.styleSheets[s].cssRules;
      } catch (e) {
        continue; // another origin's sheet
      }
      for (var r = 0; r < rules.length; ++r) {
        if (rules[r].style && !(rules[r] instanceof CSSFontFaceRule))
          take(rules[r].style.fontFamily);
      }
    }
    return result;
  }

  var context = null;
  // Whether text in @p family measures unlike text in each fallback, so a
  // font of that name draws it.
  function draws(family) {
    context = context || document.createElement("canvas").getContext("2d");
    var sample = "mmmmmmmmmmlli0Oo@WgQ";
    var name = '"' + family.replace(/["\\]/g, "\\$&") + '"';
    return ["monospace", "serif", "sans-serif"].some(function (fallback) {
      context.font = "72px " + fallback;
      var plain = context.measureText(sample).width;
      context.font = "72px " + name + "," + fallback;
      return context.measureText(sample).width !== plain;
    });
  }

  odr.fonts = {
    // The families the view names that no font draws, after the faces the
    // sources offer for them have loaded or failed.
    missing: function () {
      var names = families();
      return Promise.all(
        names.map(function (family) {
          var name = '16px "' + family.replace(/["\\]/g, "\\$&") + '"';
          return document.fonts.load(name).catch(function () {});
        }),
      ).then(function () {
        return names.filter(function (family) {
          return !draws(family);
        });
      });
    },
    // Loads @p source, a url or the bytes of a font, as a face of @p family,
    // and draws the text in it. A text document lays out its pages again.
    add: function (family, source, descriptors) {
      var face = new FontFace(
        family,
        typeof source === "string" && !/^url\(/.test(source)
          ? 'url("' + source.replace(/["\\]/g, "\\$&") + '")'
          : source,
        descriptors || {},
      );
      // loading in the set, it tells the pagination when it is done
      document.fonts.add(face);
      return face.load().then(
        function () {
          return true;
        },
        function () {
          document.fonts.delete(face);
          return false;
        },
      );
    },
  };
})();
