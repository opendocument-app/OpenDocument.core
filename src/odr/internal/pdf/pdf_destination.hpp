#pragma once

#include <odr/internal/pdf/pdf_object.hpp>

#include <map>
#include <optional>
#include <string>

namespace odr::internal::pdf {

class DocumentParser;
struct Document;

/// The named destinations of a document (ISO 32000-1 12.3.2.3).
class Destinations final {
public:
  Destinations(DocumentParser &parser, const Document &document);

  /// The `[page ...]` array behind a destination: that array itself, a name or
  /// a string, or a dictionary with `/D`. None where it names no page object.
  [[nodiscard]] std::optional<Array> resolve(Object destination) const;

private:
  DocumentParser *m_parser{nullptr};
  std::map<std::string, Object> m_named;
};

} // namespace odr::internal::pdf
