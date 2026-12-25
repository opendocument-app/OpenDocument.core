#pragma once

#include <string>

namespace pugi {
class xml_document;
} // namespace pugi

namespace odr::internal {
class AbsPath;
}

namespace odr::internal::abstract {
class File;
class ReadableFilesystem;
} // namespace odr::internal::abstract

namespace odr::internal::odf {

/// As `xml::parse`, plus the white space between two inline elements of a
/// paragraph, as one space ([OpenDocument] 6.1.2).
pugi::xml_document parse_xml(const std::string &text);
pugi::xml_document parse_xml(const abstract::File &file);
pugi::xml_document parse_xml(const abstract::ReadableFilesystem &files,
                             const AbsPath &path);

} // namespace odr::internal::odf
