#include <odr/exceptions.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>
#include <odr/internal/zip/zip_reader.hpp>
#include <odr/internal/zip/zip_util.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace odr;
using namespace odr::internal;
using namespace odr::internal::zip;
using namespace odr::test;

TEST(ZipArchive, open_directory) {
  EXPECT_ANY_THROW(ZipFile(std::make_shared<DiskFile>("/")));
}

TEST(ZipArchive, open_encrypted_docx) {
  EXPECT_THROW(ZipFile(std::make_shared<DiskFile>(
                   TestData::test_file_path("odr-public/docx/encrypted.docx"))),
               NoZipFile);
}

TEST(ZipArchive, open) {
  const util::Archive zip(std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/odt/style-various-1.odt")));

  EXPECT_EQ(19, std::vector(zip.begin(), zip.end()).size());
}

TEST(ZipArchive, create) {
  const std::string path =
      (std::filesystem::current_path() / "created.zip").string();

  {
    ZipArchive zip;

    zip.insert_file(std::end(zip), RelPath("one.txt"),
                    std::make_shared<MemoryFile>("this is written at once"));
    zip.insert_file(
        std::end(zip), RelPath("two.txt"),
        std::make_shared<MemoryFile>("this is written at two stages"));

    zip.insert_directory(std::end(zip), RelPath("empty"));
    zip.insert_directory(std::end(zip), RelPath("notempty"));

    zip.insert_file(std::end(zip), RelPath("notempty/three.txt"),
                    std::make_shared<MemoryFile>("asdf"));
    zip.insert_file(std::end(zip), RelPath("./notempty/four.txt"),
                    std::make_shared<MemoryFile>("1234"));

    std::ofstream out(path, std::ios::binary);
    zip.save(out);
  }

  {
    auto zip =
        std::make_shared<util::Archive>(std::make_shared<DiskFile>(path));

    EXPECT_TRUE(zip->find(RelPath("one.txt"))->is_file());
    EXPECT_TRUE(zip->find(RelPath("two.txt"))->is_file());
    EXPECT_TRUE(zip->find(RelPath("empty"))->is_directory());
    EXPECT_TRUE(zip->find(RelPath("notempty"))->is_directory());
    EXPECT_TRUE(zip->find(RelPath("notempty/three.txt"))->is_file());
    EXPECT_TRUE(zip->find(RelPath("notempty/four.txt"))->is_file());
    EXPECT_TRUE(zip->find(RelPath("./notempty/four.txt"))->is_file());

    EXPECT_EQ(23, zip->find(RelPath("one.txt"))->file()->size());
    EXPECT_EQ(29, zip->find(RelPath("two.txt"))->file()->size());
    EXPECT_EQ(4, zip->find(RelPath("notempty/three.txt"))->file()->size());
    EXPECT_EQ(4, zip->find(RelPath("notempty/four.txt"))->file()->size());
    EXPECT_EQ(4, zip->find(RelPath("./notempty/four.txt"))->file()->size());
  }
}

TEST(ZipArchive, create_order) {
  const std::string path =
      (std::filesystem::current_path() / "created.zip").string();
  const std::vector<std::string> entries{"z", "one", "two", "three", "a", "0"};

  {
    ZipArchive zip;

    for (auto &&e : entries) {
      zip.insert_file(std::end(zip), RelPath(e),
                      std::make_shared<MemoryFile>(""));
    }

    std::ofstream out(path, std::ios::binary);
    zip.save(out);
  }

  {
    util::Archive zip(std::make_shared<DiskFile>(path));

    std::vector<std::string> actual;
    for (auto &&e : zip) {
      actual.push_back(e.path().string());
    }
    EXPECT_EQ(actual, entries);
  }
}

/// A leading slash, forbidden by APPNOTE.TXT 4.4.17.1, is read away; a name
/// that is nothing but the root addresses no entry.
TEST(ZipArchive, absolute_entry_name) {
  const std::string path =
      (std::filesystem::current_path() / "absolute-name.zip").string();

  {
    // miniz refuses the name, so a placeholder goes in and is patched out
    mz_zip_archive archive{};
    ASSERT_TRUE(mz_zip_writer_init_file(&archive, path.c_str(), 0));
    ASSERT_TRUE(mz_zip_writer_add_mem(&archive, "@", nullptr, 0, 0));
    ASSERT_TRUE(mz_zip_writer_add_mem(&archive, "@one.txt", "abc", 3, 0));
    ASSERT_TRUE(mz_zip_writer_finalize_archive(&archive));
    ASSERT_TRUE(mz_zip_writer_end(&archive));

    std::string data;
    {
      std::ifstream in(path, std::ios::binary);
      data.assign(std::istreambuf_iterator<char>(in),
                  std::istreambuf_iterator<char>());
    }
    std::ranges::replace(data, '@', '/');
    std::ofstream out(path, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
  }

  const auto zip =
      std::make_shared<util::Archive>(std::make_shared<DiskFile>(path));
  EXPECT_EQ(3, zip->find(RelPath("one.txt"))->file()->size());

  const ZipArchive read(zip);
  EXPECT_EQ(1, std::distance(read.begin(), read.end()));
  EXPECT_TRUE(read.as_filesystem()->is_file(AbsPath("/one.txt")));
}

/// The read callback has to be re-entrant, for a memory and a stream source.
TEST(ZipArchive, concurrent_entry_reads) {
  const std::string path =
      (std::filesystem::current_path() / "concurrent.zip").string();
  constexpr std::size_t entry_count = 8;

  std::vector<std::string> expected;
  expected.reserve(entry_count);
  for (std::size_t i = 0; i < entry_count; ++i) {
    // large enough that a single entry spans many reads
    expected.emplace_back(64 * 1024, static_cast<char>('a' + i));
  }

  {
    ZipArchive zip;
    for (std::size_t i = 0; i < entry_count; ++i) {
      zip.insert_file(std::end(zip), RelPath("entry" + std::to_string(i)),
                      std::make_shared<MemoryFile>(expected[i]));
    }
    std::ofstream out(path, std::ios::binary);
    zip.save(out);
  }

  const std::vector<std::shared_ptr<abstract::File>> sources{
      std::make_shared<DiskFile>(path),
      std::make_shared<MemoryFile>(DiskFile(path))};

  for (const auto &source : sources) {
    const auto zip = std::make_shared<util::Archive>(source);

    std::vector<std::string> actual(entry_count);
    std::vector<std::thread> threads;
    threads.reserve(entry_count);
    for (std::size_t i = 0; i < entry_count; ++i) {
      threads.emplace_back([&zip, &actual, i] {
        const auto entry = zip->find(RelPath("entry" + std::to_string(i)));
        const auto stream = entry->file()->stream();
        actual[i] = std::string(std::istreambuf_iterator<char>(*stream),
                                std::istreambuf_iterator<char>());
      });
    }
    for (auto &thread : threads) {
      thread.join();
    }

    EXPECT_EQ(expected, actual);
  }
}

namespace {

std::uint32_t read_le(const std::string &data, const std::size_t offset,
                      const std::size_t size) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < size; ++i) {
    value |=
        static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[offset + i]))
        << (8 * i);
  }
  return value;
}

} // namespace

/// Walking the local headers by the sizes they carry only terminates if they
/// carry them.
TEST(ZipArchive, save_sizes_local_headers) {
  const std::string path =
      (std::filesystem::current_path() / "local_headers.zip").string();

  {
    ZipArchive zip;

    zip.insert_file(std::end(zip), RelPath("stored"),
                    std::make_shared<MemoryFile>("stored, like a mimetype"), 0);
    zip.insert_file(std::end(zip), RelPath("deflated"),
                    std::make_shared<MemoryFile>(std::string(1000, 'x')));
    zip.insert_directory(std::end(zip), RelPath("dir"));

    std::ofstream out(path, std::ios::binary);
    zip.save(out);
  }

  std::ifstream in(path, std::ios::binary);
  const std::string data{std::istreambuf_iterator<char>(in),
                         std::istreambuf_iterator<char>()};

  std::size_t offset = 0;
  std::size_t entries = 0;
  while (data.compare(offset, 4, "PK\x03\x04") == 0) {
    const std::uint32_t flag = read_le(data, offset + 6, 2);
    const std::uint32_t crc = read_le(data, offset + 14, 4);
    const std::uint32_t compressed_size = read_le(data, offset + 18, 4);
    const std::uint32_t path_size = read_le(data, offset + 26, 2);
    const std::uint32_t extra_size = read_le(data, offset + 28, 2);

    EXPECT_EQ(0, flag & 0x08);
    if (data.compare(offset + 30, path_size, "dir/") != 0) {
      EXPECT_NE(0, crc);
      EXPECT_NE(0, compressed_size);
    }

    offset += 30 + path_size + extra_size + compressed_size;
    ++entries;
  }

  EXPECT_EQ(3, entries);
}

namespace {

std::string entry_archive(const std::string &data, const std::uint32_t level) {
  ZipArchive zip;
  zip.insert_file(zip.end(), RelPath("entry"),
                  std::make_shared<MemoryFile>(data), level);
  std::ostringstream out;
  zip.save(out);
  return out.str();
}

struct AllocationProbe {
  mz_zip_archive *zip{nullptr};
  mz_alloc_func original_alloc{zip->m_pAlloc};
  mz_free_func original_free{zip->m_pFree};
  void *original_opaque{zip->m_pAlloc_opaque};
  std::int32_t outstanding{0};

  explicit AllocationProbe(mz_zip_archive *archive) : zip{archive} {
    zip->m_pAlloc_opaque = this;
    zip->m_pAlloc = [](void *opaque, std::size_t count, std::size_t size) {
      auto &probe = *static_cast<AllocationProbe *>(opaque);
      void *result = probe.original_alloc(probe.original_opaque, count, size);
      if (result != nullptr) {
        ++probe.outstanding;
      }
      return result;
    };
    zip->m_pFree = [](void *opaque, void *address) {
      auto &probe = *static_cast<AllocationProbe *>(opaque);
      if (address != nullptr) {
        --probe.outstanding;
      }
      probe.original_free(probe.original_opaque, address);
    };
  }

  ~AllocationProbe() {
    zip->m_pAlloc = original_alloc;
    zip->m_pFree = original_free;
    zip->m_pAlloc_opaque = original_opaque;
  }
};

} // namespace

TEST(ZipArchive, extraction_releases_buffers_on_completion_and_early_close) {
  for (const std::uint32_t level : {0U, 6U}) {
    for (const std::size_t size : {0U, 32768U, 70000U}) {
      const std::string data(size, 'x');
      const auto zip = std::make_shared<util::Archive>(
          std::make_shared<MemoryFile>(entry_archive(data, level)));
      AllocationProbe allocations(&zip->reader().zip);
      const auto file = zip->begin()->file();
      {
        const auto stream = file->stream();
        stream->get();
      }
      EXPECT_EQ(allocations.outstanding, 0);
      EXPECT_EQ(MemoryFile(*file).content(), data);
      EXPECT_EQ(allocations.outstanding, 0);
    }
  }
}

TEST(ZipArchive, a_window_holds_nothing_of_the_heap) {
  const util::Archive archive(
      std::make_shared<MemoryFile>(entry_archive("a", 6)));
  const mz_zip_archive &zip = archive.reader().zip;
  constexpr std::size_t size = 43000;
  for (int round = 0; round < 4; ++round) {
    auto *const window =
        static_cast<char *>(zip.m_pAlloc(zip.m_pAlloc_opaque, 1, size));
    ASSERT_NE(window, nullptr);
    EXPECT_TRUE(std::all_of(window, window + size,
                            [](const char c) { return c == '\0'; }));
    std::fill_n(window, size, 'x');
    zip.m_pFree(zip.m_pAlloc_opaque, window);
  }
}

TEST(ZipArchive, exact_size_reads_reject_bad_crc_and_truncated_data) {
  for (const std::uint32_t level : {0U, 6U}) {
    const auto good = entry_archive(std::string(8192, 'x'), level);
    const auto central = good.find("PK\x01\x02");
    ASSERT_NE(central, std::string::npos);
    // APPNOTE.TXT 4.3.12: CRC-32 at 16, uncompressed size at 24.
    for (const std::size_t field : {16U, 24U}) {
      auto bytes = good;
      bytes[central + field] ^= 1;
      const auto zip =
          std::make_shared<util::Archive>(std::make_shared<MemoryFile>(bytes));
      EXPECT_THROW(MemoryFile(*zip->begin()->file()), FileReadError);
    }
  }
}

TEST(ZipArchive, failed_output_reports_save_errors) {
  ZipArchive zip;
  zip.insert_file(zip.end(), RelPath("entry"),
                  std::make_shared<MemoryFile>("data"));
  std::ostringstream out;
  out.setstate(std::ios::badbit);
  EXPECT_ANY_THROW(zip.save(out));
}

TEST(ZipArchive, long_entry_names_remain_distinct) {
  ZipArchive written;
  const std::string prefix(600, 'a');
  for (const auto suffix : {"one", "two"}) {
    written.insert_file(written.end(), RelPath(prefix + suffix),
                        std::make_shared<MemoryFile>(suffix));
  }
  std::ostringstream out;
  written.save(out);
  const auto file = std::make_shared<MemoryFile>(out.str());
  const auto zip = std::make_shared<util::Archive>(file);
  const auto other = std::make_shared<util::Archive>(file);
  EXPECT_NE(zip->begin(), other->begin());
  const auto filesystem = ZipArchive(zip).as_filesystem();
  for (const auto suffix : {"one", "two"}) {
    const auto entry = filesystem->open(AbsPath("/" + prefix + suffix));
    ASSERT_NE(entry, nullptr);
    EXPECT_EQ(MemoryFile(*entry).content(), suffix);
  }
}

TEST(ZipArchive, concurrent_corrupt_reads_fail_independently) {
  auto bytes = entry_archive(std::string(8192, 'x'), 0);
  const auto central = bytes.find("PK\x01\x02");
  ASSERT_NE(central, std::string::npos);
  bytes[central + 16] ^= 1;
  const auto zip =
      std::make_shared<util::Archive>(std::make_shared<MemoryFile>(bytes));
  const auto file = zip->begin()->file();
  std::vector<std::thread> readers;
  for (std::size_t i = 0; i < 8; ++i) {
    readers.emplace_back(
        [&file] { EXPECT_THROW((void)MemoryFile(*file), FileReadError); });
  }
  for (auto &reader : readers) {
    reader.join();
  }
  EXPECT_EQ(zip->reader().zip.m_last_error, MZ_ZIP_NO_ERROR);
}
