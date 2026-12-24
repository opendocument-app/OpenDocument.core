// What the scripts of the page started and did not end.
(function () {
  "use strict";

  var live = new Map();
  var ids = new WeakMap();
  var next = 0;

  function id(object) {
    if (!ids.has(object)) {
      ids.set(object, ++next);
    }
    return ids.get(object);
  }

  function listenerKey(target, type, listener, options) {
    var capture =
      typeof options === "object" ? options && options.capture : options;
    return [id(target), type, id(listener), !!capture].join(" ");
  }

  var prototype = EventTarget.prototype;
  var add = prototype.addEventListener;
  var remove = prototype.removeEventListener;
  prototype.addEventListener = function (type, listener, options) {
    var target = this || window;
    if (listener && !(options && options.once)) {
      live.set(listenerKey(target, type, listener, options), {
        what:
          "listener " +
          type +
          " on " +
          (target.nodeName || target.constructor.name),
        target: target,
      });
    }
    return add.call(target, type, listener, options);
  };
  prototype.removeEventListener = function (type, listener, options) {
    var target = this || window;
    if (listener) {
      live.delete(listenerKey(target, type, listener, options));
    }
    return remove.call(target, type, listener, options);
  };

  ["MutationObserver", "IntersectionObserver", "ResizeObserver"].forEach(
    function (name) {
      var Native = window[name];
      window[name] = class extends Native {
        observe(target, options) {
          live.set(this, { what: name, target: target });
          return super.observe(target, options);
        }
        disconnect() {
          live.delete(this);
          return super.disconnect();
        }
      };
    },
  );

  [
    ["setTimeout", "clearTimeout"],
    ["requestAnimationFrame", "cancelAnimationFrame"],
  ].forEach(function (names) {
    var start = window[names[0]];
    var cancel = window[names[1]];
    window[names[0]] = function (work) {
      var rest = Array.prototype.slice.call(arguments, 1);
      var key = null;
      var handle = start.apply(
        window,
        [
          function () {
            live.delete(key);
            return work.apply(this, arguments);
          },
        ].concat(rest),
      );
      key = names[0] + " " + handle;
      live.set(key, { what: names[0], target: window });
      return handle;
    };
    window[names[1]] = function (handle) {
      live.delete(names[0] + " " + handle);
      return cancel.call(window, handle);
    };
  });

  /// What runs now, to hand to `leaks.since`.
  window.leaks = {
    mark: function () {
      return new Set(live.keys());
    },
    /// What started since @p mark and still runs. A listener on an element that
    /// left the page goes with it.
    since: function (mark) {
      var left = [];
      live.forEach(function (entry, key) {
        var gone = entry.target instanceof Node && !entry.target.isConnected;
        if (!mark.has(key) && !gone) {
          left.push(entry.what);
        }
      });
      return left;
    },
  };
})();
