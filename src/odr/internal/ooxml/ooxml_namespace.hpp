#pragma once

namespace pugi {
class xml_document;
} // namespace pugi

namespace odr::internal::abstract {
class ReadableFilesystem;
} // namespace odr::internal::abstract

namespace odr::internal {
class AbsPath;
} // namespace odr::internal

namespace odr::internal::ooxml {

/// Gives the elements and attributes of the namespaces the engines read the
/// prefix they look for: `<x:sheet>` becomes `<sheet>`, `<ns0:p>` `<w:p>`.
void normalize_prefixes(pugi::xml_document &document);

/// Parses the part at @p path with the prefixes of @ref normalize_prefixes.
pugi::xml_document parse_part(const abstract::ReadableFilesystem &filesystem,
                              const AbsPath &path);

} // namespace odr::internal::ooxml
