# host bridge checks

`host-bridge.js` sends the `odr.on*` callbacks to the function that
`HtmlConfig::host_message_handler` names. Run with `test/browser/bridge/serve`
(see [`../README.md`](../README.md)).

Each page puts a stub of the host's handler on `window`, writes the
`odr.hostMessageHandler` string that `write_host_bridge_script` writes inline,
and loads `host-bridge.js` last, as the library does.

- `webkit.html`: every callback reaches
  `webkit.messageHandlers.reader.postMessage` as one JSON `{type, detail}`
  string. The stub throws unless it is called on its handler, as WebKit does.
- `android.html`: the same string reaches `window.reader.postMessage`.
- `absent.html`: with no handler on the page, the page keeps its own callbacks.
- `frame.html`: a page calls the API of a sandboxed frame through
  `HtmlConfig::host_origin`; a frame that states another origin, a sibling
  frame and a name that is not listed get nothing.
