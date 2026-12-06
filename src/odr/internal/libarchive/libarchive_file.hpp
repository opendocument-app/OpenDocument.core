#pragma once

#include <odr/internal/abstract/file.hpp>

#include <memory>

namespace odr::internal::libarchive {
class LibarchiveArchive;

/// An archive read through libarchive. Read-only.
class LibarchiveFile final : public abstract::ArchiveFile {
public:
  /// Whether this class opens @p file_type.
  [[nodiscard]] static bool reads(FileType file_type) noexcept;

  /// Throws if @p file is not an archive of @p file_type.
  LibarchiveFile(std::shared_ptr<abstract::File> file, FileType file_type);

  [[nodiscard]] std::shared_ptr<abstract::File> file() const noexcept override;

  [[nodiscard]] FileType file_type() const noexcept override;
  [[nodiscard]] std::string_view mimetype() const noexcept override;
  [[nodiscard]] FileMeta file_meta() const override;

  [[nodiscard]] bool is_decodable() const noexcept override;

  [[nodiscard]] std::shared_ptr<abstract::Archive> archive() const override;

private:
  std::shared_ptr<abstract::File> m_file;
  FileType m_file_type;
  std::shared_ptr<LibarchiveArchive> m_archive;
};

} // namespace odr::internal::libarchive
