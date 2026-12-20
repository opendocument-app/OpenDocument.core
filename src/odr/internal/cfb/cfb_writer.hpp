#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace odr::internal::cfb {

/// A stream, or a storage of @ref children.
struct WriteEntry final {
  std::string name;
  std::string data;
  std::vector<WriteEntry> children;
  bool is_storage{false};

  static WriteEntry stream(std::string name, std::string data);
  static WriteEntry storage(std::string name, std::vector<WriteEntry> children);
};

/// Writes a version 3 compound file ([MS-CFB]) with @p entries in its root.
/// @throws std::invalid_argument for a name over 31 UTF-16 units or more data
/// than version 3 addresses.
void write(std::ostream &out, const std::vector<WriteEntry> &entries);

} // namespace odr::internal::cfb
