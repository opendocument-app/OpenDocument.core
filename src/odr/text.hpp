#pragma once

#include <odr/logger.hpp>

#include <iosfwd>
#include <string>

namespace odr {
class DecodedFile;
class Document;
} // namespace odr

/// @brief Plain text output, in reading order, for speech or search.
///
/// A text document writes one paragraph per line. A presentation or a drawing
/// writes its slides or pages, a spreadsheet its sheets, a pdf its pages, each
/// after a blank line. A sheet writes a row per line and a tab between the
/// cells that hold something. A text file writes as it is. Headers, footers,
/// master pages and images are left out.
/// @ref FileTypeCapabilities::translate_text says which file types write any.
namespace odr::text {

/// Writes the text of a decoded file to @p out, dispatching on its type.
/// @throws UnsupportedFileType where the type writes no text.
/// @throws UnsupportedTextEncoding for a text file it cannot decode.
void translate(const DecodedFile &file, std::ostream &out,
               const Logger &logger = Logger::null());
/// Writes the text of a document to @p out.
void translate(const Document &document, std::ostream &out,
               const Logger &logger = Logger::null());

/// @ref translate into a string.
[[nodiscard]] std::string translate(const DecodedFile &file,
                                    const Logger &logger = Logger::null());
/// @ref translate into a string.
[[nodiscard]] std::string translate(const Document &document,
                                    const Logger &logger = Logger::null());

} // namespace odr::text
