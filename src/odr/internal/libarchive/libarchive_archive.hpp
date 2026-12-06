#pragma once

#include <odr/internal/abstract/archive.hpp>
#include <odr/internal/common/path.hpp>

#include <iosfwd>
#include <memory>
#include <vector>

namespace odr {
enum class FileType;
}

namespace odr::internal::abstract {
class File;
}

namespace odr::internal::libarchive {

/// A read-only archive in a format libarchive reads. Lists the entries once;
/// an entry's bytes are decompressed each time its stream is opened.
class LibarchiveArchive final : public abstract::Archive {
public:
  /// Throws if @p file is not an archive of @p file_type.
  LibarchiveArchive(const std::shared_ptr<abstract::File> &file,
                    FileType file_type);

  [[nodiscard]] std::shared_ptr<abstract::Filesystem>
  as_filesystem() const override;

  void save(std::ostream &out) const override;

  struct Entry {
    AbsPath path;
    /// nullptr for a directory.
    std::shared_ptr<abstract::File> file;
  };

  [[nodiscard]] const std::vector<Entry> &entries() const noexcept;

private:
  std::vector<Entry> m_entries;
};

} // namespace odr::internal::libarchive
