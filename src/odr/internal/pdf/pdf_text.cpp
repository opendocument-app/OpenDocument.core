#include <odr/internal/pdf/pdf_text.hpp>

#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_page_extractor.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace odr::internal {

namespace {

/// Where a run sits on its line, measured along the line's own axes, so a
/// rotated line breaks as an upright one does.
struct RunPlacement final {
  double x{0};      ///< the origin along the writing direction
  double y{0};      ///< the origin across it
  double end{0};    ///< `x` plus the advance
  double height{0}; ///< the font size in user space
};

/// The placement of @p text in the frame of @p line, a unit vector along the
/// writing direction of the line before. Empty where the run spans no frame.
std::optional<RunPlacement> placement(const pdf::TextElement &text,
                                      const std::array<double, 2> &line) {
  const util::math::Transform2D &m = text.transform;
  const std::array<double, 2> origin = m.apply(0, 0);
  const std::array<double, 2> end = m.apply(text.width, 0);
  const double height = text.size * std::hypot(m.c, m.d);
  if (height <= 0) {
    return std::nullopt;
  }
  const auto along = [&](const std::array<double, 2> &p) {
    return p[0] * line[0] + p[1] * line[1];
  };
  return RunPlacement{.x = along(origin),
                      .y = origin[1] * line[0] - origin[0] * line[1],
                      .end = along(end),
                      .height = height};
}

/// The writing direction of @p text as a unit vector, or empty.
std::optional<std::array<double, 2>> direction(const pdf::TextElement &text) {
  const double length = std::hypot(text.transform.a, text.transform.b);
  if (length <= 0) {
    return std::nullopt;
  }
  return std::array{text.transform.a / length, text.transform.b / length};
}

} // namespace

std::string pdf::page_text(DocumentParser &parser, const Page &page,
                           const Logger &logger) {
  std::string content;
  for (const ObjectReference &reference : page.contents_reference) {
    content += parser.read_decoded_stream(reference);
    content += '\n';
  }

  std::vector<TextElement> texts;
  if (page.resources != nullptr) {
    texts = extract_text(content, *page.resources, logger);
  }
  for (const Annotation *annotation : page.annotations) {
    std::ranges::move(text_elements(extract_annotation(*annotation, logger)),
                      std::back_inserter(texts));
  }

  std::string result;
  // the writing direction of the open line, and its last run on it
  std::optional<std::array<double, 2>> line;
  std::optional<RunPlacement> previous;
  for (const TextElement &text : texts) {
    if (text.text.empty()) {
      continue;
    }
    const std::optional<RunPlacement> current =
        line.has_value() ? placement(text, *line) : std::nullopt;
    if (line.has_value() && !current.has_value()) {
      // a run with no extent says nothing about where the line goes
      result += text.text;
      continue;
    }
    // the thresholds of the html selection layer's `starts_new_line`
    if (current.has_value() && previous.has_value() &&
        std::abs(current->y - previous->y) <= 0.6 * previous->height &&
        current->x >= previous->end - 0.5 * previous->height) {
      result += text.text;
      previous = current;
      continue;
    }
    if (!result.empty()) {
      result += '\n';
    }
    result += text.leading_space_inferred ? text.text.substr(1) : text.text;
    line = direction(text);
    previous = line.has_value() ? placement(text, *line) : std::nullopt;
  }
  return result;
}

} // namespace odr::internal
