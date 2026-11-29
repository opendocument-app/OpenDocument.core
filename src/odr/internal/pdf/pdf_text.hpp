#pragma once

#include <string>

namespace odr {
class Logger;
}

namespace odr::internal::pdf {

class DocumentParser;
struct Page;

/// The text of @p page and of its annotations' appearances in content-stream
/// order, a `\n` where a run leaves the line of the run before it.
std::string page_text(DocumentParser &parser, const Page &page,
                      const Logger &logger);

} // namespace odr::internal::pdf
