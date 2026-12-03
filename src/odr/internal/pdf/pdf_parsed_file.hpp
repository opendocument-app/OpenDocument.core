#pragma once

#include <odr/logger.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <memory>
#include <vector>

namespace odr::internal::pdf {

/// The parse behind the public pdf handles: what one render builds, kept for
/// as long as a handle holds it.
struct ParsedFile final {
  std::unique_ptr<DocumentParser> parser;
  std::unique_ptr<Document> document;
  std::vector<Page *> pages;
  Logger logger;
};

} // namespace odr::internal::pdf
