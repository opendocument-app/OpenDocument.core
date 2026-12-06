#include <odr/internal/libarchive/libarchive_archive.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/common/filesystem.hpp>

#include <archive.h>
#include <archive_entry.h>

#include <cstdint>
#include <istream>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace odr::internal::libarchive {

namespace {

struct ArchiveDeleter {
  void operator()(archive *const handle) const noexcept {
    archive_read_free(handle);
  }
};

/// One pass over the entries of @p file, front to back.
class Reader final {
public:
  Reader(const abstract::File &file, const FileType file_type)
      : m_stream{file.stream()}, m_archive{archive_read_new()} {
    if (m_archive == nullptr) {
      throw std::bad_alloc();
    }
    if (file_type != FileType::roshal_archive) {
      throw UnsupportedFileType(file_type);
    }
    archive_read_support_format_rar(m_archive.get());
    archive_read_support_format_rar5(m_archive.get());

    archive_read_set_callback_data(m_archive.get(), this);
    archive_read_set_read_callback(m_archive.get(), read_callback);
    archive_read_set_skip_callback(m_archive.get(), skip_callback);
    archive_read_set_seek_callback(m_archive.get(), seek_callback);
    if (archive_read_open1(m_archive.get()) != ARCHIVE_OK) {
      throw_error();
    }
  }

  Reader(const Reader &) = delete;
  Reader(Reader &&) = delete;
  Reader &operator=(const Reader &) = delete;
  Reader &operator=(Reader &&) = delete;
  ~Reader() = default;

  /// nullptr past the last entry.
  [[nodiscard]] archive_entry *next() {
    archive_entry *entry = nullptr;
    const int result = archive_read_next_header(m_archive.get(), &entry);
    if (result == ARCHIVE_EOF) {
      return nullptr;
    }
    if (result != ARCHIVE_OK && result != ARCHIVE_WARN) {
      throw_error();
    }
    return entry;
  }

  void skip_data() {
    if (archive_read_data_skip(m_archive.get()) != ARCHIVE_OK) {
      throw_error();
    }
  }

  [[nodiscard]] std::string read_data() {
    std::string result;
    while (true) {
      const la_ssize_t read =
          archive_read_data(m_archive.get(), m_output.data(), m_output.size());
      if (read < 0) {
        throw_error();
      }
      if (read == 0) {
        return result;
      }
      result.append(m_output.data(), static_cast<std::size_t>(read));
    }
  }

private:
  std::unique_ptr<std::istream> m_stream;
  static constexpr std::size_t buffer_size = std::size_t{64} * 1024;
  /// What the read callback hands libarchive, which reads from it until the
  /// next callback, so nothing else may write to it.
  std::string m_input = std::string(buffer_size, '\0');
  std::string m_output = std::string(buffer_size, '\0');
  std::unique_ptr<archive, ArchiveDeleter> m_archive;

  [[noreturn]] void throw_error() const {
    const char *const message = archive_error_string(m_archive.get());
    throw std::runtime_error(message != nullptr ? message : "libarchive error");
  }

  static la_ssize_t read_callback(archive *, void *const client,
                                  const void **const buffer) {
    auto &self = *static_cast<Reader *>(client);
    self.m_stream->read(self.m_input.data(),
                        static_cast<std::streamsize>(self.m_input.size()));
    if (self.m_stream->bad()) {
      return -1;
    }
    *buffer = self.m_input.data();
    return static_cast<la_ssize_t>(self.m_stream->gcount());
  }

  static la_int64_t skip_callback(archive *const handle, void *const client,
                                  const la_int64_t request) {
    auto &self = *static_cast<Reader *>(client);
    self.m_stream->clear();
    const std::streampos before = self.m_stream->tellg();
    if (before == std::streampos(-1)) {
      return 0;
    }
    if (seek_callback(handle, client, request, SEEK_CUR) < 0) {
      self.m_stream->clear();
      self.m_stream->seekg(before);
      return 0;
    }
    return request;
  }

  static la_int64_t seek_callback(archive *, void *const client,
                                  const la_int64_t offset, const int whence) {
    auto &self = *static_cast<Reader *>(client);
    std::ios_base::seekdir direction = std::ios_base::beg;
    if (whence == SEEK_CUR) {
      direction = std::ios_base::cur;
    } else if (whence == SEEK_END) {
      direction = std::ios_base::end;
    }
    self.m_stream->clear();
    self.m_stream->seekg(offset, direction);
    const std::streampos position = self.m_stream->tellg();
    if (self.m_stream->fail() || position == std::streampos(-1)) {
      return ARCHIVE_FATAL;
    }
    return static_cast<la_int64_t>(position);
  }
};

/// Reads the entries of one archive. A read continues where the last one
/// stopped, so reading every entry in order decompresses a solid archive once.
class EntryReader final {
public:
  EntryReader(std::shared_ptr<abstract::File> file, const FileType file_type)
      : m_file{std::move(file)}, m_file_type{file_type} {}

  [[nodiscard]] std::string read(const std::size_t index) {
    const std::lock_guard lock(m_mutex);
    if (m_reader == nullptr || index < m_next_index) {
      m_reader.reset();
      m_reader = std::make_unique<Reader>(*m_file, m_file_type);
      m_next_index = 0;
    }
    try {
      for (; m_next_index <= index; ++m_next_index) {
        if (m_reader->next() == nullptr) {
          throw std::runtime_error("archive entry vanished");
        }
        if (m_next_index < index) {
          m_reader->skip_data();
        }
      }
      return m_reader->read_data();
    } catch (...) {
      m_reader.reset();
      throw;
    }
  }

private:
  std::shared_ptr<abstract::File> m_file;
  FileType m_file_type;
  std::mutex m_mutex;
  std::unique_ptr<Reader> m_reader;
  /// The index of the header `m_reader` reads next.
  std::size_t m_next_index{0};
};

/// An entry whose bytes are decompressed when read.
class EntryFile final : public abstract::File {
public:
  EntryFile(std::shared_ptr<EntryReader> reader, const std::size_t index,
            std::string name, const std::optional<std::size_t> size,
            const bool encrypted)
      : m_reader{std::move(reader)}, m_index{index}, m_name{std::move(name)},
        m_size{size}, m_encrypted{encrypted} {}

  [[nodiscard]] FileLocation location() const noexcept override {
    return FileLocation::memory;
  }

  [[nodiscard]] std::size_t size() const override {
    if (m_size.has_value()) {
      return *m_size;
    }
    return data().size();
  }

  [[nodiscard]] std::string name() const override { return m_name; }

  [[nodiscard]] std::optional<AbsPath> disk_path() const override {
    return std::nullopt;
  }

  [[nodiscard]] std::optional<std::string_view> memory_data() const override {
    return std::nullopt;
  }

  [[nodiscard]] std::unique_ptr<std::istream> stream() const override {
    return std::make_unique<std::istringstream>(data());
  }

private:
  std::shared_ptr<EntryReader> m_reader;
  std::size_t m_index{0};
  std::string m_name;
  std::optional<std::size_t> m_size;
  bool m_encrypted{false};

  [[nodiscard]] std::string data() const {
    if (m_encrypted) {
      throw FileEncryptedError();
    }
    return m_reader->read(m_index);
  }
};

/// The entry's path below the root, or nullopt for one that names the root or
/// climbs out of it.
std::optional<AbsPath> entry_path(const char *const pathname) {
  if (pathname == nullptr) {
    return std::nullopt;
  }
  try {
    AbsPath result(Path("/" + std::string(pathname)));
    if (result.root()) {
      return std::nullopt;
    }
    return result;
  } catch (const std::invalid_argument &) {
    return std::nullopt;
  }
}

} // namespace

LibarchiveArchive::LibarchiveArchive(
    const std::shared_ptr<abstract::File> &file, const FileType file_type) {
  if (file == nullptr) {
    throw NullPointerError("file");
  }

  const auto entry_reader = std::make_shared<EntryReader>(file, file_type);
  Reader reader(*file, file_type);
  for (std::size_t index = 0;; ++index) {
    archive_entry *const entry = reader.next();
    if (entry == nullptr) {
      break;
    }

    // without iconv a legacy code page name has no utf-8 form
    const char *pathname = archive_entry_pathname_utf8(entry);
    if (pathname == nullptr) {
      pathname = archive_entry_pathname(entry);
    }
    const std::optional<AbsPath> path = entry_path(pathname);
    const auto type = archive_entry_filetype(entry);
    if (path.has_value() && type == AE_IFDIR) {
      m_entries.push_back({.path = *path, .file = nullptr});
    } else if (path.has_value() && type == AE_IFREG) {
      std::optional<std::size_t> size;
      if (archive_entry_size_is_set(entry) != 0 &&
          archive_entry_size(entry) >= 0) {
        size = static_cast<std::size_t>(archive_entry_size(entry));
      }
      m_entries.push_back({.path = *path,
                           .file = std::make_shared<EntryFile>(
                               entry_reader, index, path->basename(), size,
                               archive_entry_is_data_encrypted(entry) != 0)});
    }

    reader.skip_data();
  }
}

std::shared_ptr<abstract::Filesystem> LibarchiveArchive::as_filesystem() const {
  auto filesystem = std::make_shared<VirtualFilesystem>();
  for (const Entry &entry : m_entries) {
    if (entry.file == nullptr) {
      filesystem->create_directory(entry.path);
    } else {
      filesystem->copy(entry.file, entry.path);
    }
  }
  return filesystem;
}

void LibarchiveArchive::save([[maybe_unused]] std::ostream &out) const {
  throw UnsupportedOperation();
}

const std::vector<LibarchiveArchive::Entry> &
LibarchiveArchive::entries() const noexcept {
  return m_entries;
}

} // namespace odr::internal::libarchive
