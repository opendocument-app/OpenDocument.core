#include <odr/internal/libarchive/libarchive_file.hpp>

#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/libarchive/libarchive_archive.hpp>

#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

namespace odr::internal::libarchive {

bool LibarchiveFile::reads(const FileType file_type) noexcept {
  return file_type == FileType::roshal_archive ||
         file_type == FileType::tape_archive || file_type == FileType::gzip;
}

LibarchiveFile::LibarchiveFile(std::shared_ptr<abstract::File> file,
                               const FileType file_type)
    : m_file{std::move(file)}, m_file_type{file_type},
      m_archive{std::make_shared<LibarchiveArchive>(m_file, file_type)} {}

std::shared_ptr<abstract::File> LibarchiveFile::file() const noexcept {
  return m_file;
}

FileType LibarchiveFile::file_type() const noexcept { return m_file_type; }

std::string_view LibarchiveFile::mimetype() const noexcept {
  return mimetype_by_file_type(m_file_type);
}

FileMeta LibarchiveFile::file_meta() const {
  FileMeta result;
  result.type = file_type();
  result.mimetype = mimetype();
  result.entry_count = static_cast<std::uint32_t>(m_archive->entries().size());
  return result;
}

bool LibarchiveFile::is_decodable() const noexcept { return true; }

std::shared_ptr<abstract::Archive> LibarchiveFile::archive() const {
  return m_archive;
}

} // namespace odr::internal::libarchive
