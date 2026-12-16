#include <odr/exceptions.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/archive.hpp>
#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/deflate/deflate_util.hpp>
#include <odr/internal/libarchive/libarchive_archive.hpp>
#include <odr/internal/libarchive/libarchive_file.hpp>
#include <odr/internal/magic.hpp>
#include <odr/internal/util/stream_util.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace odr;
using namespace odr::internal;
using namespace odr::internal::libarchive;
using namespace std::string_literals;

namespace {

// The archives are from libarchive's test suite (`libarchive/test`).

/// `helloworld.txt`, stored, RAR 5.
constexpr std::string_view rar5_stored =
    "526172211a0701003392b5e50a01050600050101808000383006632c02030b9d"
    "00049d00a48302b443a0958000010e68656c6c6f776f726c642e7478740a0313"
    "7e0eab5b56e90e1a68656c6c6f206c6962617263686976652074657374207375"
    "697465210a1d77565103050400";

/// `test.txt`, `testlink` (a symlink), `testdir/test.txt`, `testdir/` and
/// `testemptydir/`, RAR 4.
constexpr std::string_view rar4 =
    "526172211a0700cf907300000d00000000000000845274209032001400000014"
    "0000000342a2c8beb776da3e14300800a4810000746573742e7478748008b776"
    "da3eb776da3e74657374207465787420646f63756d656e740d0a9d2f74209032"
    "000800000008000000037b44c9b6d14cd83e14300800ffa10000746573746c69"
    "6e6bc008d14cd83e505fda3e746573742e747874cde07420903a001400000014"
    "0000000342a2c8be6377da3e14301000a4810000746573746469725c74657374"
    "2e747874c0cc6377da3e6377da3e74657374207465787420646f63756d656e74"
    "0d0aa1c874e0903100000000000000000003000000006377da3e14300700ed41"
    "000074657374646972c0cc6377da3e6477da3ee6e774e0903600000000000000"
    "000003000000009dabd53e14300c00ed41000074657374656d70747964697280"
    "cc9dabd53ec55dda3ec43d7b00400700";

/// `test.bin`, 1200 bytes, compressed, RAR 5.
constexpr std::string_view rar5_compressed =
    "526172211a070100f3e182eb0b010507000601018080800089c65fda2602030b"
    "e90204b009a48302cd70ca7c80050108746573742e62696e0a03138b57ac5bf8"
    "18ad1ecaf46501276560541f55765dbf949271c9cf6596590c70d9659318c592"
    "1386424924e1909092492424e3924921084924210924909248421212cdb56f7b"
    "7d330e807d1d03ae3f9eba9ff741fef7daf7dd79af3a5fe800400100c8209f9f"
    "8f6f5f4f2f1efeeecebeae9e8e7e5e4e3e2e1e0dfdddcdad9d7d6d5d4d3d2d0c"
    "fcdcccac9c8c7c6c5c4c3c1bfbdbcbbb9b8b7b6b5b4b3b2b1afaeadabaaa9a7a"
    "5a4a3a2a1a09f9d9c9b99979694934b2523211e8501f8e8c8a89873a70d9a868"
    "482807e7c7b7a7876747372716f6d6b69676563615f5d5b595755532137f5fc8"
    "fd0253e894e7f84497458a306796176a3829a6299417e642d1769d4632c338c0"
    "a847ffa094c6690a5f6550ac56560b8b019168372e0775e106c00f31048c8279"
    "9856340ba6a196d8379b87838060720fae6113a0a676180f036de87bbd8757d0"
    "8dfc58408d1831e70a1e4d098362f8e0e63a1c2204a9e185163b6343f9f15080"
    "6c210d0884d2319c902f25001d77565103050400";

/// `a.txt` to `d.txt`, each "This is from <name>"; `b.txt` and `d.txt` are
/// encrypted, RAR 5.
constexpr std::string_view rar5_encrypted =
    "526172211a0701003392b5e50a0105060005010180800035ff321e1f02030b12"
    "041220556e5aee80000005612e7478740a03027c2184a3827cda015468697320"
    "69732066726f6d20612e7478747a4171b35002033c300412201845a302800300"
    "05622e747874300100030fc7445ee180f8b59fd62b433708bc57cdfa34df06ab"
    "5d05d49307770f1d8e8053ea35671d70f12d4b6b9c1a9c0a0302726598a6827c"
    "da0163ba54b2d010a5495fb4bad3c069a83b1bbcbb3827d7879378732f7c93e2"
    "d228c400defea6c03b7e6c67d4055000dcf88d7cf1661f02030b12041220353d"
    "9a9480000005632e7478740a03023e48e9ae827cda0154686973206973206672"
    "6f6d20632e747874ecfdf05d5202033ca00004920020c3df631280030005642e"
    "747874300100030fc7445ee180f8b59fd62b433708bc57cdf3cdd6b31cb45ba7"
    "7cac36588eb30e69834cd448e915ebd6ac77b7a30a03027bc529f48f7cda01db"
    "6972f4f6568ea6fd1965e995b336853437f52aa0d32787b2f5c10232d8aa5e1d"
    "77565103050400";

std::shared_ptr<abstract::File> from_hex(const std::string_view hex) {
  std::string bytes;
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
    bytes.push_back(static_cast<char>(
        std::stoi(std::string(hex.substr(i, 2)), nullptr, 16)));
  }
  return std::make_shared<MemoryFile>(std::move(bytes));
}

std::string fmt_octal(const std::uint64_t value, const std::size_t width) {
  std::string result(width, '0');
  std::uint64_t rest = value;
  for (std::size_t i = width; i > 0 && rest != 0; --i, rest /= 8) {
    result[i - 1] = static_cast<char>('0' + rest % 8);
  }
  return result;
}

std::string vint(std::uint64_t value) {
  std::string result;
  do {
    auto byte = static_cast<std::uint8_t>(value & 0x7f);
    value >>= 7;
    if (value != 0) {
      byte |= 0x80;
    }
    result.push_back(static_cast<char>(byte));
  } while (value != 0);
  return result;
}

std::string le32(const std::uint32_t value) {
  std::string result;
  for (std::uint32_t shift = 0; shift < 32; shift += 8) {
    result.push_back(static_cast<char>((value >> shift) & 0xff));
  }
  return result;
}

/// A RAR 5 header from its type on ("RAR 5.0 archive format", rarlab.com).
std::string rar5_header(const std::string &body) {
  const std::string header = vint(body.size()) + body;
  return le32(deflate::crc32(header)) + header;
}

/// A RAR 5 archive of stored files, written by a Windows host.
std::shared_ptr<abstract::File> rar5_stored_archive(
    const std::vector<std::pair<std::string, std::string>> &files) {
  std::string result = "Rar!\x1a\x07\x01\x00"s;
  result += rar5_header(vint(1) + vint(0) + vint(0));
  for (const auto &[name, data] : files) {
    // file header, data area, CRC32 present, attribute "archive", stored
    result += rar5_header(vint(2) + vint(0x0002) + vint(data.size()) +
                          vint(0x0004) + vint(data.size()) + vint(0x20) +
                          le32(deflate::crc32(data)) + vint(0) + vint(0) +
                          vint(name.size()) + name);
    result += data;
  }
  result += rar5_header(vint(5) + vint(0) + vint(0));
  return std::make_shared<MemoryFile>(std::move(result));
}

struct TarEntry {
  TarEntry(std::string name_, std::string data_, std::string hardlink_ = {})
      : name{std::move(name_)}, data{std::move(data_)},
        hardlink{std::move(hardlink_)} {}

  std::string name;
  std::string data;
  /// The entry this one is a hard link to.
  std::string hardlink;
};

/// A ustar archive (POSIX.1-2001 `pax` interchange format, ustar header).
/// A name ending in `/` is a directory.
std::string tar_bytes(const std::vector<TarEntry> &entries) {
  std::string result;
  for (const auto &[name, data, hardlink] : entries) {
    const bool directory = name.ends_with('/');
    std::string header(512, '\0');
    header.replace(0, name.size(), name);
    header.replace(100, 7, directory ? "0000755" : "0000644");
    header.replace(108, 7, "0000000");
    header.replace(116, 7, "0000000");
    header.replace(124, 11, fmt_octal(data.size(), 11));
    header.replace(136, 11, "00000000000");
    header.replace(148, 8, "        ");
    header[156] = directory ? '5' : !hardlink.empty() ? '1' : '0';
    header.replace(157, hardlink.size(), hardlink);
    header.replace(257, 6, std::string("ustar\0", 6));
    header.replace(263, 2, "00");
    std::uint32_t checksum = 0;
    for (const char c : header) {
      checksum += static_cast<std::uint8_t>(c);
    }
    header.replace(148, 7, fmt_octal(checksum, 6) + std::string(1, '\0'));
    result += header + data;
    result.append((512 - data.size() % 512) % 512, '\0');
  }
  result.append(1024, '\0');
  return result;
}

/// @p data in a gzip member (RFC 1952).
std::string gzip_bytes(const std::string &data) {
  return "\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff"s +
         deflate::deflate(data, deflate::Format::raw) +
         le32(deflate::crc32(data)) +
         le32(static_cast<std::uint32_t>(data.size()));
}

/// Serves the first @p limit bytes of @p data, then throws.
class ThrowingFile final : public abstract::File {
public:
  ThrowingFile(std::string data, const std::size_t limit)
      : m_data{std::move(data)}, m_limit{limit} {}

  [[nodiscard]] FileLocation location() const noexcept override {
    return FileLocation::memory;
  }
  [[nodiscard]] std::size_t size() const override { return m_data.size(); }
  [[nodiscard]] std::string name() const override { return "x.tar"; }
  [[nodiscard]] std::optional<AbsPath> disk_path() const override {
    return std::nullopt;
  }
  [[nodiscard]] std::optional<std::string_view> memory_data() const override {
    return std::nullopt;
  }

  [[nodiscard]] std::unique_ptr<std::istream> stream() const override {
    return std::make_unique<Stream>(
        std::string_view(m_data).substr(0, m_limit));
  }

private:
  class Buffer final : public std::streambuf {
  public:
    explicit Buffer(const std::string_view data) {
      auto *const begin = const_cast<char *>(data.data());
      setg(begin, begin, begin + data.size());
    }

  protected:
    int_type underflow() override { throw std::range_error("read failed"); }
  };

  class Stream final : public std::istream {
  public:
    explicit Stream(const std::string_view data)
        : std::istream(nullptr), m_buffer{data} {
      rdbuf(&m_buffer);
      exceptions(std::ios_base::badbit);
    }

  private:
    Buffer m_buffer;
  };

  std::string m_data;
  std::size_t m_limit{0};
};

std::string read(const abstract::Filesystem &filesystem,
                 const std::string &path) {
  const auto file = filesystem.open(AbsPath(path));
  if (file == nullptr) {
    throw std::runtime_error("no " + path);
  }
  return util::stream::read(*file->stream());
}

} // namespace

TEST(LibarchiveArchive, magic) {
  EXPECT_EQ(magic::file_type(*from_hex(rar4)), FileType::roshal_archive);
  EXPECT_EQ(magic::file_type(*from_hex(rar5_stored)), FileType::roshal_archive);
}

TEST(LibarchiveArchive, rar5_stored) {
  const LibarchiveFile file(from_hex(rar5_stored), FileType::roshal_archive);
  EXPECT_EQ(file.file_type(), FileType::roshal_archive);
  EXPECT_EQ(file.mimetype(), "application/vnd.rar");
  EXPECT_EQ(file.file_meta().entry_count, 1);

  const auto filesystem = file.archive()->as_filesystem();
  EXPECT_TRUE(filesystem->is_file(AbsPath("/helloworld.txt")));
  EXPECT_EQ(filesystem->open(AbsPath("/helloworld.txt"))->size(), 29);
  EXPECT_EQ(read(*filesystem, "/helloworld.txt"),
            "hello libarchive test suite!\n");
}

TEST(LibarchiveArchive, rar4) {
  const LibarchiveFile file(from_hex(rar4), FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(read(*filesystem, "/test.txt"), "test text document\r\n");
  EXPECT_EQ(read(*filesystem, "/testdir/test.txt"), "test text document\r\n");
  EXPECT_TRUE(filesystem->is_directory(AbsPath("/testdir")));
  EXPECT_TRUE(filesystem->is_directory(AbsPath("/testemptydir")));
  EXPECT_FALSE(filesystem->exists(AbsPath("/testlink")));
}

TEST(LibarchiveArchive, rar5_compressed) {
  const LibarchiveFile file(from_hex(rar5_compressed),
                            FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  const std::string data = read(*filesystem, "/test.bin");
  ASSERT_EQ(data.size(), 1200);
  // libarchive's `verify_data`: word i is max(0, k * k - 3 * k + 1), k = i + 1
  for (std::size_t i = 0; i < data.size() / 4; ++i) {
    const std::int64_t k = static_cast<std::int64_t>(i) + 1;
    const std::int64_t expected = std::max<std::int64_t>(0, k * k - 3 * k + 1);
    std::uint32_t word = 0;
    for (std::size_t b = 0; b < 4; ++b) {
      word |=
          static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[i * 4 + b]))
          << (8 * b);
    }
    ASSERT_EQ(word, static_cast<std::uint32_t>(expected)) << i;
  }
}

TEST(LibarchiveArchive, rar5_encrypted) {
  const LibarchiveFile file(from_hex(rar5_encrypted), FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(read(*filesystem, "/a.txt"), "This is from a.txt");
  EXPECT_TRUE(filesystem->is_file(AbsPath("/b.txt")));
  EXPECT_THROW(read(*filesystem, "/b.txt"), FileEncryptedError);
  EXPECT_EQ(read(*filesystem, "/c.txt"), "This is from c.txt");
}

TEST(LibarchiveArchive, not_an_archive) {
  EXPECT_ANY_THROW(
      LibarchiveFile(std::make_shared<MemoryFile>("Rar!\x1a\x07\x01"),
                     FileType::roshal_archive));
}

TEST(LibarchiveArchive, save) {
  const LibarchiveFile file(from_hex(rar5_stored), FileType::roshal_archive);
  std::ostringstream out;
  EXPECT_THROW(file.archive()->save(out), UnsupportedOperation);
}

TEST(LibarchiveArchive, an_entry_larger_than_a_read) {
  std::string big(200000, '\0');
  for (std::size_t i = 0; i < big.size(); ++i) {
    big[i] = static_cast<char>((i * 7 + i / 251) & 0xff);
  }
  const LibarchiveFile file(rar5_stored_archive({{"big.bin", big}}),
                            FileType::roshal_archive);

  EXPECT_EQ(read(*file.archive()->as_filesystem(), "/big.bin"), big);
}

TEST(LibarchiveArchive, entries_read_in_any_order) {
  const LibarchiveFile file(
      rar5_stored_archive(
          {{"a.txt", "first"}, {"b.txt", "second"}, {"c.txt", "third"}}),
      FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(read(*filesystem, "/b.txt"), "second");
  EXPECT_EQ(read(*filesystem, "/a.txt"), "first");
  EXPECT_EQ(read(*filesystem, "/c.txt"), "third");
  EXPECT_EQ(read(*filesystem, "/c.txt"), "third");
}

TEST(LibarchiveArchive, an_entry_outside_the_root_is_dropped) {
  const LibarchiveFile file(
      rar5_stored_archive({{"../up.txt", "up"}, {"a/../in.txt", "in"}}),
      FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(file.file_meta().entry_count, 1);
  EXPECT_EQ(read(*filesystem, "/in.txt"), "in");
}

TEST(LibarchiveArchive, a_corrupt_entry_throws) {
  std::string bytes = util::stream::read(*from_hex(rar5_compressed)->stream());
  // a byte in the compressed data, past the headers
  bytes[bytes.size() - 40] = static_cast<char>(bytes[bytes.size() - 40] ^ 0xff);
  const LibarchiveFile file(std::make_shared<MemoryFile>(std::move(bytes)),
                            FileType::roshal_archive);

  EXPECT_ANY_THROW(read(*file.archive()->as_filesystem(), "/test.bin"));
}

TEST(LibarchiveArchive, two_entries_open_at_once) {
  const LibarchiveFile file(
      rar5_stored_archive({{"a.txt", "first"}, {"b.txt", "second"}}),
      FileType::roshal_archive);
  const auto filesystem = file.archive()->as_filesystem();

  const auto a = filesystem->open(AbsPath("/a.txt"))->stream();
  const auto b = filesystem->open(AbsPath("/b.txt"))->stream();
  EXPECT_EQ(util::stream::read(*b), "second");
  EXPECT_EQ(util::stream::read(*a), "first");
}

TEST(LibarchiveArchive, tar) {
  const auto bytes =
      tar_bytes({{"dir/", ""}, {"dir/a.txt", "first"}, {"b.txt", "second"}});
  const auto archive = std::make_shared<MemoryFile>(bytes);
  EXPECT_EQ(magic::file_type(*archive), FileType::tape_archive);

  const LibarchiveFile file(archive, FileType::tape_archive);
  EXPECT_EQ(file.mimetype(), "application/x-tar");
  const auto filesystem = file.archive()->as_filesystem();
  EXPECT_TRUE(filesystem->is_directory(AbsPath("/dir")));
  EXPECT_EQ(read(*filesystem, "/dir/a.txt"), "first");
  EXPECT_EQ(read(*filesystem, "/b.txt"), "second");
}

TEST(LibarchiveArchive, tar_gz) {
  const auto archive = std::make_shared<MemoryFile>(
      gzip_bytes(tar_bytes({{"a.txt", "first"}, {"b.txt", "second"}})),
      "x.tar.gz");
  EXPECT_EQ(magic::file_type(*archive), FileType::gzip);

  const LibarchiveFile file(archive, FileType::gzip);
  EXPECT_EQ(file.mimetype(), "application/gzip");
  const auto filesystem = file.archive()->as_filesystem();
  EXPECT_EQ(read(*filesystem, "/b.txt"), "second");
  EXPECT_EQ(read(*filesystem, "/a.txt"), "first");
}

TEST(LibarchiveArchive, gz_of_one_file) {
  const LibarchiveFile file(
      std::make_shared<MemoryFile>(gzip_bytes("plain text"), "notes.txt.gz"),
      FileType::gzip);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(file.file_meta().entry_count, 1);
  EXPECT_EQ(filesystem->open(AbsPath("/notes.txt"))->size(), 10);
  EXPECT_EQ(read(*filesystem, "/notes.txt"), "plain text");
}

TEST(LibarchiveArchive, a_later_entry_replaces_an_earlier_one) {
  const LibarchiveFile file(
      std::make_shared<MemoryFile>(
          tar_bytes({{"a.txt", "old"}, {"b.txt", "other"}, {"a.txt", "new"}})),
      FileType::tape_archive);

  EXPECT_EQ(file.file_meta().entry_count, 2);
  EXPECT_EQ(read(*file.archive()->as_filesystem(), "/a.txt"), "new");
}

TEST(LibarchiveArchive, a_hard_link_reads_its_target) {
  const LibarchiveFile file(std::make_shared<MemoryFile>(tar_bytes(
                                {{"a.txt", "first"}, {"b.txt", "", "a.txt"}})),
                            FileType::tape_archive);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(read(*filesystem, "/b.txt"), "first");
  EXPECT_EQ(read(*filesystem, "/a.txt"), "first");
}

TEST(LibarchiveArchive, a_stream_that_throws_is_rethrown) {
  const std::string bytes =
      tar_bytes({{"a.bin", std::string(200000, 'a')}, {"b.txt", "second"}});

  EXPECT_THROW(LibarchiveArchive(std::make_shared<ThrowingFile>(bytes, 100000),
                                 FileType::tape_archive),
               std::range_error);
}

TEST(LibarchiveArchive, gz_of_an_empty_file) {
  const LibarchiveFile file(
      std::make_shared<MemoryFile>(gzip_bytes(""), "EMPTY.TXT.GZ"),
      FileType::gzip);
  const auto filesystem = file.archive()->as_filesystem();

  EXPECT_EQ(file.file_meta().entry_count, 1);
  EXPECT_EQ(filesystem->open(AbsPath("/EMPTY.TXT"))->size(), 0);
}
