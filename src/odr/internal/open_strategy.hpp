#pragma once

#include <memory>
#include <string>
#include <vector>

namespace odr {
enum class FileType;
struct DecodeOptions;
class Logger;
} // namespace odr

namespace odr::internal::abstract {
class File;
class DecodedFile;
class DocumentFile;
} // namespace odr::internal::abstract

namespace odr::internal::open_strategy {

/// @p file_name as in @ref DecodeOptions.
std::vector<FileType>
list_file_types(const std::shared_ptr<abstract::File> &file,
                const Logger &logger, const std::string &file_name = {});

std::unique_ptr<abstract::DecodedFile>
open_file(const std::shared_ptr<abstract::File> &file,
          const DecodeOptions &options, const Logger &logger);

} // namespace odr::internal::open_strategy
