#pragma once

#include <odr/internal/abstract/file.hpp>

#include <cstdint>
#include <ctime>
#include <istream>
#include <memory>
#include <mutex>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal {
class RelPath;
class AbsPath;
} // namespace odr::internal

namespace odr::internal::zip::util {

enum class Method {
  UNSUPPORTED,
  STORED,
  DEFLATED,
};

/// Re-entrant source for the archive reader, which reads by absolute offset.
/// The lock covers the stream free list, never a read.
class ReadSource final {
public:
  explicit ReadSource(std::shared_ptr<abstract::File> file);
  /// Reads from a private copy from now on if the source is the file at
  /// @p path, which a save is about to replace.
  void release_source(const AbsPath &path);

  [[nodiscard]] std::size_t read(std::uint64_t offset, void *buffer,
                                 std::size_t size) const;

private:
  std::shared_ptr<abstract::File> m_file;
  std::optional<std::string_view> m_memory;

  mutable std::mutex m_mutex;
  mutable std::vector<std::unique_ptr<std::istream>> m_streams;
};

/// Readers share immutable directory data and copy miniz's mutable error state.
class Archive final : public std::enable_shared_from_this<Archive> {
public:
  /// miniz's state, defined in `zip_reader.hpp`.
  struct Reader;

  explicit Archive(std::shared_ptr<abstract::File> file);
  Archive(const Archive &) = delete;
  ~Archive();
  Archive &operator=(const Archive &) = delete;
  /// See @ref ReadSource::release_source.
  void release_source(const AbsPath &path) const;

  /// miniz writes its error state into the archive on every call.
  [[nodiscard]] Reader &reader() const;

  [[nodiscard]] std::shared_ptr<abstract::File> file() const noexcept;

  class Iterator;

  [[nodiscard]] Iterator begin() const;
  [[nodiscard]] Iterator end() const;

  [[nodiscard]] Iterator find(const RelPath &path) const;

  class Entry {
  public:
    Entry(const Entry &) = default;
    Entry(Entry &&) noexcept = default;
    Entry(const Archive &archive, const std::uint32_t index)
        : m_archive{&archive}, m_index{index} {}
    ~Entry() = default;
    Entry &operator=(const Entry &) = default;
    Entry &operator=(Entry &&) noexcept = default;

    [[nodiscard]] bool operator==(const Entry &other) const {
      return m_archive == other.m_archive && m_index == other.m_index;
    }

    [[nodiscard]] bool is_file() const;
    [[nodiscard]] bool is_directory() const;
    [[nodiscard]] RelPath path() const;
    [[nodiscard]] Method method() const;
    [[nodiscard]] std::shared_ptr<abstract::File> file() const;

  private:
    const Archive *m_archive;
    std::uint32_t m_index;

    friend Iterator;
  };

  class Iterator {
  public:
    using iterator_category = std::forward_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using value_type = Entry;
    using pointer = const Entry *;
    using reference = const Entry &;

    Iterator(const Archive &zip, const std::uint32_t index)
        : m_entry{zip, index} {}

    [[nodiscard]] reference operator*() const { return m_entry; }
    [[nodiscard]] pointer operator->() const { return &m_entry; }

    [[nodiscard]] bool operator==(const Iterator &other) const {
      return m_entry == other.m_entry;
    }

    Iterator &operator++() {
      m_entry.m_index++;
      return *this;
    }
    Iterator operator++(int) {
      const Iterator tmp = *this;
      ++*this;
      return tmp;
    }

  private:
    Entry m_entry;
  };

private:
  std::shared_ptr<abstract::File> m_file;
  std::unique_ptr<ReadSource> m_source;
  std::unique_ptr<Reader> m_reader;
};

/// Writes an archive into @p out, which has to be seekable and outlive the
/// writer: local headers are rewritten with each entry's size. Throws
/// `ZipWriteError`.
class Writer final {
public:
  explicit Writer(std::ostream &out);
  Writer(const Writer &) = delete;
  ~Writer();
  Writer &operator=(const Writer &) = delete;

  /// @p level is a deflate level, 0 stores the entry.
  void add_file(const std::string &path, std::istream &in, std::size_t size,
                std::time_t time, std::uint32_t level);
  void add_directory(const std::string &path);
  /// Writes the central directory; the archive is incomplete without it.
  void finish();

private:
  struct State;
  std::unique_ptr<State> m_state;
};

} // namespace odr::internal::zip::util
