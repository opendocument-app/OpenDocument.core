#include <test_util.hpp>

#include <test_info.hpp>

#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/path.hpp>
#include <odr/internal/csv/csv_util.hpp>
#include <odr/internal/util/stream_util.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

using namespace odr;
using namespace odr::internal;
namespace fs = std::filesystem;

namespace odr::test {

namespace {

/// The rows of a header-carrying csv, each keyed by column name. Absent columns
/// read as empty, so a row that stops short of the header is not an error.
std::vector<std::unordered_map<std::string, std::string>>
read_indexed_csv(const std::string &path) {
  std::ifstream in(path);
  const std::string content = internal::util::stream::read(in);
  csv::RecordReader reader(content, csv::Dialect{});

  std::vector<std::string> header;
  if (!reader.read(header)) {
    return {};
  }

  std::vector<std::unordered_map<std::string, std::string>> rows;
  std::vector<std::string> fields;
  while (reader.read(fields)) {
    std::unordered_map<std::string, std::string> row;
    for (std::size_t i = 0; i < header.size() && i < fields.size(); ++i) {
      row[header[i]] = fields[i];
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

TestFile get_test_file(const std::string &root_path,
                       std::string absolute_path) {
  const FileType type =
      file_type_by_file_extension(Path(absolute_path).extension());

  std::string short_path = absolute_path.substr(root_path.size() + 1);

  // `name$password$.ext` names the password in the file name itself.
  std::optional<std::string> password;
  const std::string filename = fs::path(absolute_path).filename().string();
  if (const auto left = filename.find('$'), right = filename.rfind('$');
      left != std::string::npos && left != right) {
    password = filename.substr(left + 1, right - left - 1);
  }

  return {std::move(absolute_path), std::move(short_path), type,
          std::move(password)};
}

std::vector<TestFile> get_test_files(const std::string &root_path,
                                     const std::string &input_path) {
  if (fs::is_regular_file(input_path)) {
    return {get_test_file(root_path, input_path)};
  }
  if (!fs::is_directory(input_path)) {
    return {};
  }

  std::vector<TestFile> result;

  const std::string index_path = input_path + "/index.csv";
  if (fs::is_regular_file(index_path)) {
    for (const auto &row : read_indexed_csv(index_path)) {
      const auto field = [&row](const std::string &name) {
        const auto it = row.find(name);
        return it == row.end() ? std::string() : it->second;
      };

      std::string absolute_path = input_path + "/" + field("path");
      std::string short_path = absolute_path.substr(root_path.size() + 1);
      FileType type = file_type_by_file_extension(field("type"));
      std::optional<std::string> password =
          field("encrypted") == "yes" ? std::optional(field("password"))
                                      : std::optional<std::string>();
      std::optional<std::string> error = field("error").empty()
                                             ? std::optional<std::string>()
                                             : std::optional(field("error"));

      if (type == FileType::unknown) {
        continue;
      }
      result.emplace_back(std::move(absolute_path), std::move(short_path), type,
                          std::move(password), std::move(error));
    }
  }

  for (auto &&p : fs::recursive_directory_iterator(input_path)) {
    if (!p.is_regular_file()) {
      continue;
    }
    const std::string path = p.path().string();
    if (path == index_path) {
      continue;
    }
    if (p.path().filename().string().starts_with(".")) {
      continue;
    }
    // the data repository's own documentation, not a fixture: it is markdown,
    // so it would otherwise render into the snapshot suite and move with every
    // edit to it
    if (p.path().filename() == "README.md") {
      continue;
    }
    if (const auto it = std::ranges::find_if(
            result, [&](auto &&file) { return file.absolute_path == path; });
        it != std::end(result)) {
      continue;
    }

    const auto file = get_test_file(root_path, path);

    if (file.type == FileType::unknown) {
      continue;
    }
    result.push_back(file);
  }

  return result;
}

std::vector<TestFile> get_test_files() {
  const std::string root = TestData::test_input_directory();
  if (!fs::is_directory(root)) {
    return {};
  }
  std::vector<TestFile> result;

  for (const auto &e : fs::directory_iterator(root)) {
    const auto files = get_test_files(root, e.path().string());
    result.insert(std::end(result), std::begin(files), std::end(files));
  }

  std::ranges::sort(result, [](const auto &lhs, const auto &rhs) {
    return lhs.short_path < rhs.short_path;
  });

  return result;
}

} // namespace

TestFile::TestFile(std::string absolute_path, std::string short_path,
                   const FileType type, std::optional<std::string> password,
                   std::optional<std::string> error)
    : absolute_path{std::move(absolute_path)},
      short_path{std::move(short_path)}, type{type},
      password{std::move(password)}, error{std::move(error)} {}

std::string TestData::test_input_directory() {
  return Path(info::odr_test_data_path()).join(RelPath("input")).string();
}

TestData &TestData::instance_() {
  static TestData instance;
  return instance;
}

std::vector<TestFile> TestData::test_files() {
  std::vector<TestFile> result;
  std::ranges::copy_if(instance_().m_test_files, std::back_inserter(result),
                       [](const TestFile &file) { return !file.error; });
  return result;
}

std::vector<TestFile> TestData::malformed_test_files() {
  std::vector<TestFile> result;
  std::ranges::copy_if(
      instance_().m_test_files, std::back_inserter(result),
      [](const TestFile &file) { return file.error.has_value(); });
  return result;
}

std::vector<TestFile> TestData::test_files(const FileType fileType) {
  return instance_().test_files_(fileType);
}

TestFile TestData::test_file(const std::string &short_path) {
  const auto &files = instance_().m_test_files;
  const auto it = std::ranges::find_if(
      files, [&](const auto &file) { return file.short_path == short_path; });
  if (it == std::end(files)) {
    throw std::runtime_error("Test file not found: " + short_path);
  }
  return *it;
}

std::string TestData::test_file_path(const std::string &short_path) {
  return test_file(short_path).absolute_path;
}

TestData::TestData() : m_test_files{get_test_files()} {}

std::vector<TestFile> TestData::test_files_(const FileType file_type) const {
  std::vector<TestFile> result;
  result.reserve(m_test_files.size());
  for (auto &&file : m_test_files) {
    if (file.type == file_type && !file.error) {
      result.push_back(file);
    }
  }
  return result;
}

} // namespace odr::test

namespace odr {

std::string test::compact_css(const std::string &page) {
  constexpr std::string_view space = " \n";
  constexpr std::string_view tight = "{}:;,!>";
  std::string result;
  for (std::size_t i = 0; i < page.size(); ++i) {
    if (space.contains(page[i])) {
      const std::size_t next = page.find_first_not_of(space, i);
      if (result.empty() || tight.contains(result.back()) ||
          next == std::string::npos || tight.contains(page[next])) {
        continue;
      }
    }
    if (page[i] == '}' && result.ends_with(';')) {
      result.pop_back();
    }
    result += page[i];
  }
  return result;
}

} // namespace odr
