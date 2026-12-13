#pragma once

#include <string_view>
#include <vector>

namespace odr {
class Document;
} // namespace odr

namespace odr::internal::html {
struct WritingState;

/// The metric-compatible fonts that stand in for @p family, best first; none
/// for a family we know no stand-in for.
[[nodiscard]] std::vector<std::string_view>
font_stand_ins(std::string_view family);

/// A `<style>` of `@font-face` rules: one per face of each family the file
/// sources of @ref HtmlConfig::font_sources offer, its `src` asking the
/// sources in their order (`font-sources.md`). Each file is a resource of the
/// view.
void write_font_faces(const Document &document, const WritingState &state);

} // namespace odr::internal::html
