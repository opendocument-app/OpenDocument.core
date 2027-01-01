// The host the checks play: it keeps what the page sends, and speaks only
// when a check says so.
(function () {
  "use strict";

  var sent = [];
  odr.onReadAloud = function (detail) {
    sent.push(detail);
  };

  function current() {
    return odr.readAloud.current();
  }

  window.host = {
    sent: sent,
    /// Starts reading, with what the page sent before forgotten.
    start: function (from, options) {
      sent.length = 0;
      return odr.readAloud.start(from, options);
    },
    last: function () {
      return sent[sent.length - 1];
    },
    /// Waits for the page to say what it reads, and answers its text.
    spoken: function () {
      return until(function () {
        return current() !== null || sent[sent.length - 1] === null;
      }).then(function () {
        return current() === null ? null : current().text;
      });
    },
    /// Speaks to the end, or to where the page stops sending: the texts.
    readAll: function () {
      var texts = [];
      function more(left) {
        return until(function () {
          return current() !== null || sent[sent.length - 1] === null;
        }).then(function () {
          var at = current();
          if (at === null || left === 0) {
            return texts;
          }
          texts.push(at.text);
          odr.readAloud.done(at.id);
          return until(function () {
            var now = current();
            return now === null || now.id !== at.id;
          }).then(function () {
            return more(left - 1);
          });
        });
      }
      return more(200);
    },
    /// What a highlight paints, its ranges joined by `|`.
    highlight: function (name) {
      var found = CSS.highlights.get(name);
      if (found === undefined) {
        return null;
      }
      var texts = [];
      found.forEach(function (range) {
        texts.push(range.toString());
      });
      return texts.join("|");
    },
  };
})();
