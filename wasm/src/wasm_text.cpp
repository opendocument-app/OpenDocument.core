#include <odr_wasm.hpp>

#include <odr/document.hpp>
#include <odr/file.hpp>
#include <odr/text.hpp>

#include <emscripten/bind.h>

#include <string>

namespace odr::wasm {

namespace {

/// The text of the session's tree where it has one, so an edit shows.
emscripten::val plain_text(const Handle handle) {
  return guarded([&] {
    Session &s = session(handle);
    const std::string result = has_document(s)
                                   ? text::translate(document_of(s), s.logger)
                                   : text::translate(s.file, s.logger);
    return ok(emscripten::val(result));
  });
}

} // namespace

} // namespace odr::wasm

EMSCRIPTEN_BINDINGS(odr_text) {
  emscripten::function("text", &odr::wasm::plain_text);
}
