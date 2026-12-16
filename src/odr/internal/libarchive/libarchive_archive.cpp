#include <odr/internal/libarchive/libarchive_archive.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/internal/util/string_util.hpp>

#include <archive.h>
#include <archive_entry.h>

#include <cstdint>
#include <cstdio>
#include <exception>
#include <istream>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace odr::internal::libarchive {

namespace {

/// Enables the readers for @p file_type and nothing else, so that only those
/// are linked.
void support(archive *const handle, const FileType file_type) {
  switch (file_type) {
  case FileType::roshal_archive:
    archive_read_support_format_rar(handle);
    archive_read_support_format_rar5(handle);
    return;
  case FileType::tape_archive:
    archive_read_support_format_tar(handle);
    return;
  case FileType::gzip:
    archive_read_support_filter_gzip(handle);
    archive_read_support_format_tar(handle);
    // a single compressed file, which is not a tar
    archive_read_support_format_raw(handle);
    archive_read_support_format_empty(handle);
    return;
  default:
    throw UnsupportedFileType(file_type);
  }
}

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
    support(m_archive.get(), file_type);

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

  /// `ARCHIVE_FORMAT_*` of the entry last read.
  [[nodiscard]] int format() const { return archive_format(m_archive.get()); }

  void skip_data() {
    if (archive_read_data_skip(m_archive.get()) != ARCHIVE_OK) {
      throw_error();
    }
  }

  /// The next piece of the current entry's data; empty at its end. Valid
  /// until the next call.
  [[nodiscard]] std::string_view read_some() {
    const la_ssize_t read =
        archive_read_data(m_archive.get(), m_output.data(), m_output.size());
    if (read < 0) {
      throw_error();
    }
    return {m_output.data(), static_cast<std::size_t>(read)};
  }

private:
  std::unique_ptr<std::istream> m_stream;
  static constexpr std::size_t buffer_size = std::size_t{64} * 1024;
  /// What the read callback hands libarchive, which reads from it until the
  /// next callback, so nothing else may write to it.
  std::string m_input = std::string(buffer_size, '\0');
  std::string m_output = std::string(buffer_size, '\0');
  std::unique_ptr<archive, ArchiveDeleter> m_archive;
  /// What a callback caught, since nothing may unwind through libarchive.
  std::exception_ptr m_error;

  [[noreturn]] void throw_error() const {
    if (m_error != nullptr) {
      std::rethrow_exception(m_error);
    }
    const char *const message = archive_error_string(m_archive.get());
    throw std::runtime_error(message != nullptr ? message : "libarchive error");
  }

  static la_ssize_t read_callback(archive *, void *const client,
                                  const void **const buffer) {
    auto &self = *static_cast<Reader *>(client);
    try {
      self.m_stream->read(self.m_input.data(),
                          static_cast<std::streamsize>(self.m_input.size()));
      if (self.m_stream->bad()) {
        return -1;
      }
      *buffer = self.m_input.data();
      return static_cast<la_ssize_t>(self.m_stream->gcount());
    } catch (...) {
      self.m_error = std::current_exception();
      return -1;
    }
  }

  static la_int64_t skip_callback(archive *const handle, void *const client,
                                  const la_int64_t request) {
    auto &self = *static_cast<Reader *>(client);
    try {
      self.m_stream->clear();
      const std::streampos before = self.m_stream->tellg();
      if (before == std::streampos(-1)) {
        return 0;
      }
      if (seek_callback(handle, client, request, SEEK_CUR) < 0) {
        if (self.m_error != nullptr) {
          return ARCHIVE_FATAL;
        }
        self.m_stream->clear();
        self.m_stream->seekg(before);
        return 0;
      }
      return request;
    } catch (...) {
      self.m_error = std::current_exception();
      return ARCHIVE_FATAL;
    }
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
    try {
      self.m_stream->clear();
      self.m_stream->seekg(offset, direction);
      const std::streampos position = self.m_stream->tellg();
      if (self.m_stream->fail() || position == std::streampos(-1)) {
        return ARCHIVE_FATAL;
      }
      return static_cast<la_int64_t>(position);
    } catch (...) {
      self.m_error = std::current_exception();
      return ARCHIVE_FATAL;
    }
  }
};

/// Hands out readers positioned at an entry. A reader read to the end of its
/// entry comes back and serves a later one, so reading every entry in order
/// decompresses a solid archive once.
class EntryReader final {
public:
  EntryReader(std::shared_ptr<abstract::File> file, const FileType file_type)
      : m_file{std::move(file)}, m_file_type{file_type} {}

  /// A reader past the header of entry @p index, its data unread.
  [[nodiscard]] std::unique_ptr<Reader> acquire(const std::size_t index) {
    std::unique_ptr<Reader> reader;
    std::size_t next_index = 0;
    {
      const std::lock_guard lock(m_mutex);
      if (m_reader != nullptr && m_next_index <= index) {
        reader = std::move(m_reader);
        next_index = m_next_index;
      }
      m_reader.reset();
    }
    if (reader == nullptr) {
      reader = std::make_unique<Reader>(*m_file, m_file_type);
    }
    for (; next_index <= index; ++next_index) {
      if (reader->next() == nullptr) {
        throw std::runtime_error("archive entry vanished");
      }
      if (next_index < index) {
        reader->skip_data();
      }
    }
    return reader;
  }

  /// Takes back @p reader, read to the end of entry @p index.
  void release(std::unique_ptr<Reader> reader, const std::size_t index) {
    const std::lock_guard lock(m_mutex);
    m_reader = std::move(reader);
    m_next_index = index + 1;
  }

private:
  std::shared_ptr<abstract::File> m_file;
  FileType m_file_type;
  std::mutex m_mutex;
  std::unique_ptr<Reader> m_reader;
  /// The index of the header `m_reader` reads next.
  std::size_t m_next_index{0};
};

/// An entry's data, decompressed as it is read.
class EntryStreambuf final : public std::streambuf {
public:
  EntryStreambuf(std::shared_ptr<EntryReader> owner, const std::size_t index)
      : m_owner{std::move(owner)}, m_index{index},
        m_reader{m_owner->acquire(index)} {}

protected:
  int_type underflow() override {
    if (m_reader == nullptr) {
      return traits_type::eof();
    }
    const std::string_view data = m_reader->read_some();
    if (data.empty()) {
      m_owner->release(std::move(m_reader), m_index);
      return traits_type::eof();
    }
    // `read_some` hands out its own buffer, which nothing writes through
    char *const begin = const_cast<char *>(data.data());
    setg(begin, begin, begin + data.size());
    return traits_type::to_int_type(*begin);
  }

private:
  std::shared_ptr<EntryReader> m_owner;
  std::size_t m_index{0};
  std::unique_ptr<Reader> m_reader;
};

/// Throws what the archive throws, rather than ending early.
class EntryStream final : public std::istream {
public:
  EntryStream(std::shared_ptr<EntryReader> owner, const std::size_t index)
      : std::istream(nullptr), m_streambuf{std::move(owner), index} {
    rdbuf(&m_streambuf);
    exceptions(std::ios_base::badbit);
  }

private:
  EntryStreambuf m_streambuf;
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
    const std::unique_ptr<std::istream> in = stream();
    // parenthesized: `archive.h` brings in the `max` macro of `windows.h`
    in->ignore((std::numeric_limits<std::streamsize>::max)());
    if (!std::in_range<std::size_t>(in->gcount())) {
      throw std::length_error("archive entry is too large");
    }
    return static_cast<std::size_t>(in->gcount());
  }

  [[nodiscard]] std::string name() const override { return m_name; }

  [[nodiscard]] std::optional<AbsPath> disk_path() const override {
    return std::nullopt;
  }

  [[nodiscard]] std::optional<std::string_view> memory_data() const override {
    return std::nullopt;
  }

  [[nodiscard]] std::unique_ptr<std::istream> stream() const override {
    if (m_encrypted) {
      throw FileEncryptedError();
    }
    return std::make_unique<EntryStream>(m_reader, m_index);
  }

  [[nodiscard]] bool is_readable() const override { return !m_encrypted; }

private:
  std::shared_ptr<EntryReader> m_reader;
  std::size_t m_index{0};
  std::string m_name;
  std::optional<std::size_t> m_size;
  bool m_encrypted{false};
};

/// The entry's path below the root, or nullopt for one that names the root or
/// climbs out of it.
std::optional<AbsPath> entry_path(const std::string &pathname) {
  try {
    AbsPath result(Path("/" + pathname));
    if (result.root()) {
      return std::nullopt;
    }
    return result;
  } catch (const std::invalid_argument &) {
    return std::nullopt;
  }
}

/// What a compressed single file was called before compression.
std::string raw_entry_name(const std::string &archive_name) {
  const Path path(archive_name);
  const std::string name = path.basename();
  const std::string extension = util::string::to_lower(path.extension());
  if (extension == "gz" && name.size() > 3) {
    return name.substr(0, name.size() - 3);
  }
  if (extension == "tgz") {
    return name.substr(0, name.size() - 3) + "tar";
  }
  return "data";
}

} // namespace

LibarchiveArchive::LibarchiveArchive(
    const std::shared_ptr<abstract::File> &file, const FileType file_type) {
  if (file == nullptr) {
    throw NullPointerError("file");
  }

  const auto entry_reader = std::make_shared<EntryReader>(file, file_type);
  // a later entry of the same path replaces the earlier, as `tar -r` appends
  std::unordered_map<AbsPath, std::size_t> position;
  const auto add = [&](Entry entry) {
    if (const auto it = position.find(entry.path); it != position.end()) {
      m_entries[it->second] = std::move(entry);
    } else {
      position.emplace(entry.path, m_entries.size());
      m_entries.push_back(std::move(entry));
    }
  };
  Reader reader(*file, file_type);
  for (std::size_t index = 0;; ++index) {
    archive_entry *const entry = reader.next();
    if (entry == nullptr) {
      break;
    }

    std::string pathname;
    if (reader.format() == ARCHIVE_FORMAT_RAW) {
      pathname = raw_entry_name(file->name());
    } else if (const char *const utf8 = archive_entry_pathname_utf8(entry);
               utf8 != nullptr) {
      pathname = utf8;
    } else if (const char *const raw = archive_entry_pathname(entry);
               raw != nullptr) {
      // without iconv a legacy code page name has no utf-8 form
      pathname = raw;
    }
    const std::optional<AbsPath> path = entry_path(pathname);
    const auto type = reader.format() == ARCHIVE_FORMAT_RAW
                          ? AE_IFREG
                          : archive_entry_filetype(entry);
    const char *hardlink = archive_entry_hardlink_utf8(entry);
    if (hardlink == nullptr) {
      hardlink = archive_entry_hardlink(entry);
    }
    if (!path.has_value()) {
      reader.skip_data();
      continue;
    }
    if (hardlink != nullptr) {
      // its data is the target's, read earlier in the archive
      const std::optional<AbsPath> target = entry_path(hardlink);
      const auto it =
          target.has_value() ? position.find(*target) : position.end();
      if (it != position.end() && m_entries[it->second].file != nullptr) {
        add({.path = *path, .file = m_entries[it->second].file});
      }
    } else if (type == AE_IFDIR) {
      add({.path = *path, .file = nullptr});
    } else if (type == AE_IFREG) {
      std::optional<std::size_t> size;
      if (archive_entry_size_is_set(entry) != 0 &&
          archive_entry_size(entry) >= 0) {
        if (!std::in_range<std::size_t>(archive_entry_size(entry))) {
          throw std::length_error("archive entry is too large");
        }
        size = static_cast<std::size_t>(archive_entry_size(entry));
      }
      add({.path = *path,
           .file = std::make_shared<EntryFile>(
               entry_reader, index, path->basename(), size,
               archive_entry_is_data_encrypted(entry) != 0)});
    }

    reader.skip_data();
  }

  if (reader.format() == ARCHIVE_FORMAT_EMPTY) {
    const std::string name = raw_entry_name(file->name());
    add({.path = AbsPath("/" + name),
         .file = std::make_shared<MemoryFile>(std::string(), name)});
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
