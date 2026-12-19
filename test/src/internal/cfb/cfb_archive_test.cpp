#include <odr/exceptions.hpp>

#include <odr/internal/cfb/cfb_archive.hpp>
#include <odr/internal/cfb/cfb_file.hpp>
#include <odr/internal/cfb/cfb_util.hpp>
#include <odr/internal/cfb/cfb_writer.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/util/stream_util.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <sstream>
#include <string_view>
#include <vector>

using namespace odr;
using namespace odr::internal;
using namespace odr::internal::cfb;
using namespace odr::test;

TEST(CfbArchive, open_directory) {
  EXPECT_ANY_THROW(CfbFile(std::make_shared<DiskFile>("/")));
}

TEST(CfbArchive, open_odt) {
  EXPECT_THROW(CfbFile(std::make_shared<DiskFile>(TestData::test_file_path(
                   "odr-public/odt/style-various-1.odt"))),
               odr::NoCfbFile);
}

TEST(CfbArchive, open_encrypted_docx) {
  cfb::util::Archive cfb(std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/docx/encrypted.docx")));

  EXPECT_TRUE(cfb.find(RelPath("Encryption")) == std::end(cfb));
  EXPECT_TRUE(cfb.find(RelPath("EncryptionInfo")) != std::end(cfb));
}

TEST(CfbArchive, seeks_use_the_consumed_position_in_small_and_large_streams) {
  const auto archive =
      std::make_shared<cfb::util::Archive>(std::make_shared<DiskFile>(
          TestData::test_file_path("odr-public/docx/encrypted.docx")));
  for (const char *name : {"EncryptionInfo", "EncryptedPackage"}) {
    const auto file = archive->find(RelPath(name))->file();
    const auto data = MemoryFile(*file).content();
    ASSERT_GT(data.size(), 8);
    const auto in = file->stream();
    EXPECT_EQ(in->tellg(), 0);
    EXPECT_EQ(in->get(), static_cast<unsigned char>(data[0]));
    EXPECT_EQ(in->tellg(), 1);
    in->seekg(3, std::ios::cur);
    EXPECT_EQ(in->get(), static_cast<unsigned char>(data[4]));
    in->seekg(-3, std::ios::cur);
    EXPECT_EQ(in->get(), static_cast<unsigned char>(data[2]));
    in->seekg(-1, std::ios::end);
    EXPECT_EQ(in->get(), static_cast<unsigned char>(data.back()));
    EXPECT_EQ(in->tellg(), static_cast<std::streamoff>(data.size()));
    in->seekg(std::numeric_limits<std::streamoff>::max(), std::ios::cur);
    EXPECT_TRUE(in->fail());
    in->clear();
    in->seekg(std::numeric_limits<std::streamoff>::min(), std::ios::end);
    EXPECT_TRUE(in->fail());
  }
}

TEST(CfbArchive, an_entry_stream_outlives_its_file_wrapper) {
  auto archive =
      std::make_shared<cfb::util::Archive>(std::make_shared<DiskFile>(
          TestData::test_file_path("odr-public/docx/encrypted.docx")));
  const std::string expected =
      MemoryFile(*archive->find(RelPath("EncryptionInfo"))->file()).content();
  const auto stream =
      archive->find(RelPath("EncryptionInfo"))->file()->stream();
  archive.reset();
  EXPECT_EQ(internal::util::stream::read(*stream), expected);
}

namespace {

std::string directory_archive() {
  impl::CompoundFileHeader header{};
  std::memcpy(header.signature.data(), impl::CompoundFileReader::MAGIC, 8);
  header.minor_version = 0x3e;
  header.major_version = 3;
  header.sector_shift = 9;
  header.byte_order = 0xfffe;
  header.mini_sector_shift = 6;
  header.mini_stream_cutoff_size = 4096;
  header.num_fat_sector = 1;
  header.first_mini_fat_sector_location = 0xfffffffe;
  header.first_difat_sector_location = 0xfffffffe;
  header.first_directory_sector_location = 1;
  header.header_difat.fill(impl::NullId);
  header.header_difat[0] = 0;

  std::array<std::uint32_t, 128> fat{};
  fat.fill(impl::NullId);
  fat[0] = 0xfffffffd;
  fat[1] = 2;
  fat[2] = 0xfffffffe;

  std::array<impl::CompoundFileEntry, 6> entries{};
  const std::array<std::u16string_view, 6> names{u"Root Entry", u"AA", u"CC",
                                                 u"D",          u"BB", u"DD"};
  for (std::size_t i = 0; i < entries.size(); ++i) {
    auto &entry = entries[i];
    entry.left_sibling_id = entry.right_sibling_id = entry.child_id =
        impl::NullId;
    entry.start_sector_location = 0xfffffffe;
    std::ranges::copy(names[i], entry.name.begin());
    entry.name_len = static_cast<std::uint16_t>((names[i].size() + 1) * 2);
    entry.type = 2;
    entry.color_flag = 1;
  }
  entries[0].type = 5;
  entries[0].child_id = 2;
  entries[1].type = 1;
  entries[1].child_id = 3;
  entries[1].right_sibling_id = 4;
  entries[2].left_sibling_id = 1;
  entries[2].right_sibling_id = 5;
  entries[4].color_flag = 0;

  std::string bytes(2048, '\0');
  std::memcpy(bytes.data(), &header, sizeof(header));
  std::memcpy(bytes.data() + 512, fat.data(), sizeof(fat));
  std::memcpy(bytes.data() + 1024, entries.data(), sizeof(entries));
  return bytes;
}

} // namespace

TEST(CfbArchive, nested_children_finish_before_outer_siblings) {
  const cfb::util::Archive archive(
      std::make_shared<MemoryFile>(directory_archive()));
  std::vector<std::string> paths;
  for (const auto &entry : archive) {
    paths.push_back(entry.path().string());
  }
  EXPECT_EQ(paths,
            (std::vector<std::string>{"", "AA", "AA/D", "BB", "CC", "DD"}));
}

namespace {

void set_link(std::string &bytes, const std::size_t entry,
              const std::size_t field, const std::uint32_t id) {
  std::memcpy(bytes.data() + 1024 + entry * 128 + field, &id, sizeof(id));
}

std::vector<std::string> paths_of(const cfb::util::Archive &archive) {
  std::vector<std::string> paths;
  for (const auto &entry : archive) {
    paths.push_back(entry.path().string());
  }
  return paths;
}

constexpr std::size_t right_sibling = 72;
constexpr std::size_t child = 76;

} // namespace

TEST(CfbArchive, a_stream_child_id_is_ignored) {
  auto bytes = directory_archive();
  set_link(bytes, 3, child, 0xff0effff);
  EXPECT_EQ(paths_of(cfb::util::Archive(std::make_shared<MemoryFile>(bytes))),
            (std::vector<std::string>{"", "AA", "AA/D", "BB", "CC", "DD"}));
}

TEST(CfbArchive, a_link_into_an_unallocated_slot_is_dropped) {
  auto bytes = directory_archive();
  set_link(bytes, 5, right_sibling, 6);
  EXPECT_EQ(paths_of(cfb::util::Archive(std::make_shared<MemoryFile>(bytes))),
            (std::vector<std::string>{"", "AA", "AA/D", "BB", "CC", "DD"}));
}

TEST(CfbArchive, a_link_past_the_directory_is_corrupt) {
  auto bytes = directory_archive();
  set_link(bytes, 5, right_sibling, 0x00100000);
  const cfb::util::Archive archive(std::make_shared<MemoryFile>(bytes));
  EXPECT_THROW((void)paths_of(archive), CfbFileCorrupted);
}

TEST(CfbArchive, rejects_unsupported_header_layouts) {
  for (const std::size_t field : {28U, 32U, 56U}) {
    auto bytes = directory_archive();
    bytes[field] ^= 1;
    EXPECT_THROW((void)cfb::util::Archive(std::make_shared<MemoryFile>(bytes)),
                 CfbFileCorrupted);
  }
}

TEST(CfbArchive, names_have_even_lengths_and_a_terminator) {
  impl::CompoundFileEntry entry{};
  entry.name[0] = u'a';
  entry.name_len = 3;
  EXPECT_THROW((void)entry.get_name(), CfbFileCorrupted);
  entry.name_len = 2;
  EXPECT_THROW((void)entry.get_name(), CfbFileCorrupted);
  entry.name_len = 4;
  EXPECT_EQ(entry.get_name(), "a");
}

TEST(CfbArchive, version_three_ignores_the_high_size_word) {
  auto bytes = directory_archive();
  constexpr std::uint64_t size = (std::uint64_t{0x12345678} << 32) | 7;
  std::memcpy(bytes.data() + 1024 + 3 * 128 + 120, &size, sizeof(size));
  const auto archive =
      std::make_shared<cfb::util::Archive>(std::make_shared<MemoryFile>(bytes));
  EXPECT_EQ(archive->find(RelPath("AA/D"))->file()->size(), 7);
}

TEST(CfbArchive, mini_sectors_must_be_inside_the_root_stream) {
  const auto bytes = directory_archive();
  std::istringstream in(bytes);
  const impl::CompoundFileReader reader(in, bytes.size());
  impl::CompoundFileEntry entry{};
  entry.size = 1;
  entry.start_sector_location = 0;
  std::vector<impl::Sector> chain;
  char byte{};
  EXPECT_THROW(reader.read_file(in, entry, chain, 0, &byte, 1),
               CfbFileCorrupted);
  EXPECT_NO_THROW(reader.read_file(in, entry, chain, 1, &byte, 0));
}

namespace {

constexpr std::size_t stream_sectors = 64;
constexpr std::uint32_t first_stream_sector = 3;

/// A stream of `stream_sectors` sectors stored last to first, each filled with
/// its index.
std::string backward_stream_archive(const std::uint32_t last_link) {
  std::string bytes = directory_archive();
  for (std::uint32_t i = 0; i < stream_sectors; ++i) {
    const std::uint32_t sector = first_stream_sector + i;
    const std::uint32_t next = i == 0 ? last_link : sector - 1;
    std::memcpy(bytes.data() + 512 + sector * 4, &next, sizeof(next));
    bytes.append(512, static_cast<char>(stream_sectors - 1 - i));
  }
  return bytes;
}

impl::CompoundFileEntry stream_entry(const std::uint64_t size) {
  impl::CompoundFileEntry entry{};
  entry.size = size;
  entry.start_sector_location = first_stream_sector + stream_sectors - 1;
  return entry;
}

class SeekCounter final : public std::stringbuf {
public:
  using std::stringbuf::stringbuf;

  std::size_t seeks{0};

protected:
  pos_type seekpos(const pos_type pos,
                   const std::ios_base::openmode which) override {
    ++seeks;
    return std::stringbuf::seekpos(pos, which);
  }
};

} // namespace

TEST(CfbArchive, reads_of_a_stream_follow_its_chain_once) {
  const std::string bytes = backward_stream_archive(0xfffffffe);
  SeekCounter buffer(bytes);
  std::istream in(&buffer);
  const impl::CompoundFileReader reader(in, bytes.size());
  const impl::CompoundFileEntry entry = stream_entry(stream_sectors * 512);
  buffer.seeks = 0;

  std::vector<impl::Sector> chain;
  for (std::size_t i = 0; i < stream_sectors; ++i) {
    char byte{};
    reader.read_file(in, entry, chain, i * 512 + 7, &byte, 1);
    EXPECT_EQ(byte, static_cast<char>(i));
  }
  // one for the data of a sector, one for its link
  EXPECT_LE(buffer.seeks, 2 * stream_sectors);

  std::string across(1024, '\0');
  reader.read_file(in, entry, chain, 10 * 512 + 256, across.data(),
                   across.size());
  EXPECT_EQ(across,
            std::string(256, 10) + std::string(512, 11) + std::string(256, 12));
}

TEST(CfbArchive, a_looping_chain_is_corrupt) {
  const std::string bytes =
      backward_stream_archive(first_stream_sector + stream_sectors - 1);
  std::istringstream in(bytes);
  const impl::CompoundFileReader reader(in, bytes.size());
  const impl::CompoundFileEntry entry = stream_entry(std::uint64_t{1} << 30);

  std::vector<impl::Sector> chain;
  char byte{};
  EXPECT_THROW(reader.read_file(in, entry, chain, entry.size - 1, &byte, 1),
               CfbFileCorrupted);
}

TEST(CfbWriter, what_it_writes_reads_back) {
  const auto content = [](const std::size_t size) {
    std::string result(size, '\0');
    for (std::size_t i = 0; i < size; ++i) {
      result[i] = static_cast<char>(i * 31 + i / 251);
    }
    return result;
  };
  // around the mini stream's cutoff, and past 109 FAT sectors, where the DIFAT
  // goes on outside the header: 7 MB need one sector of it, 16 MB two
  for (const std::size_t size : {0, 1, 64, 65, 511, 4095, 4096, 4097, 7'000'000,
                                 7'200'000, 16'000'000}) {
    std::ostringstream out;
    cfb::write(out, {WriteEntry::stream("b", content(size)),
                     WriteEntry::storage(
                         "\x06Storage",
                         {WriteEntry::stream("Inner", content(size / 2)),
                          WriteEntry::storage("Empty", {})}),
                     WriteEntry::stream("A", content(100)),
                     WriteEntry::stream("Longer name", content(5000)),
                     WriteEntry::stream("c", content(3))});
    EXPECT_EQ(out.str().size() % 512, 0) << size;

    const auto archive = std::make_shared<cfb::util::Archive>(
        std::make_shared<MemoryFile>(out.str()));
    const auto read = [&](const char *path) {
      return MemoryFile(*archive->find(RelPath(path))->file()).content();
    };
    EXPECT_TRUE(read("b") == content(size)) << size;
    EXPECT_TRUE(read("\x06Storage/Inner") == content(size / 2)) << size;
    EXPECT_TRUE(archive->find(RelPath("\x06Storage/Empty"))->is_directory());
    EXPECT_TRUE(read("A") == content(100)) << size;
    EXPECT_TRUE(read("Longer name") == content(5000)) << size;
    EXPECT_TRUE(read("c") == content(3)) << size;
  }
}

TEST(CfbWriter, refuses_a_name_it_cannot_hold) {
  std::ostringstream out;
  EXPECT_THROW(cfb::write(out, {WriteEntry::stream("", "")}),
               std::invalid_argument);
  EXPECT_THROW(cfb::write(out, {WriteEntry::stream(std::string(32, 'a'), "")}),
               std::invalid_argument);
  EXPECT_NO_THROW(
      cfb::write(out, {WriteEntry::stream(std::string(31, 'a'), "")}));
}
