#include <test_util.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/table_dimension.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

using namespace odr;
using namespace odr::test;

namespace {

/// A few words, as a user changes them: the runs are spread over the document.
constexpr std::size_t edited_runs = 5;
constexpr const char *edit_mark = " odr-edited";

void collect_runs(const Element &element, std::vector<Text> &runs) {
  for (Element child = element.first_child(); child;
       child = child.next_sibling()) {
    if (const Text text = child.as_text();
        text && text.is_editable() && !text.content().empty()) {
      runs.push_back(text);
    }
    collect_runs(child, runs);
  }
}

std::string all_text(const Element &element) {
  std::string result;
  for (Element child = element.first_child(); child;
       child = child.next_sibling()) {
    if (const Text text = child.as_text()) {
      result += text.content();
    }
    result += all_text(child);
  }
  return result;
}

Sheet first_sheet(const Document &document) {
  return document.root_element().first_child().as_sheet();
}

/// The cell right of the content of the first sheet: it is empty, so nothing
/// locks it, and the write has to create it.
std::uint32_t edited_column(const Document &document) {
  return first_sheet(document).content(std::nullopt).columns;
}

/// The texts the saved file has to hold.
std::vector<std::string> edit(const Document &document) {
  if (document.document_type() == DocumentType::spreadsheet) {
    first_sheet(document).set_cell(edited_column(document), 0,
                                   CellValue("odr-edited"));
    return {"odr-edited"};
  }

  std::vector<Text> runs;
  collect_runs(document.root_element(), runs);
  std::vector<std::string> result;
  const std::size_t count = std::min(edited_runs, runs.size());
  for (std::size_t i = 0; i < count; ++i) {
    const Text &run = runs[i * runs.size() / count];
    const std::string content = run.content() + edit_mark;
    run.set_content(content);
    result.push_back(content);
  }
  return result;
}

/// The document of @p test_file, where it decodes into one that can edit and
/// save.
std::optional<Document> editable_document(const TestFile &test_file) {
  try {
    DecodedFile file = open(test_file.absolute_path);
    if (file.password_encrypted()) {
      file = file.decrypt(test_file.password.value());
    }
    if (!file.is_document_file()) {
      return std::nullopt;
    }
    Document document = file.as_document_file().document();
    if (!document.is_editable() ||
        !document.is_savable(test_file.password.has_value())) {
      return std::nullopt;
    }
    return document;
  } catch (const std::exception &) {
    return std::nullopt;
  }
}

/// Edits @p document, saves it to @p path, with @p password if there is one,
/// and opens the file again.
void round_trip(const Document &document, const std::filesystem::path &path,
                const std::optional<std::string> &password) {
  const bool sheet = document.document_type() == DocumentType::spreadsheet;
  const std::uint32_t column = sheet ? edited_column(document) : 0;
  const std::vector<std::string> expected = edit(document);
  std::filesystem::create_directories(path.parent_path());
  const DocumentFile file = [&] {
    if (!password.has_value()) {
      document.save(path.string());
      const DocumentFile clear = open(path.string()).as_document_file();
      EXPECT_EQ(clear.encryption_state(), EncryptionState::not_encrypted);
      return clear;
    }
    document.save(path.string(), *password);
    const DocumentFile encrypted = open(path.string()).as_document_file();
    EXPECT_EQ(encrypted.encryption_state(), EncryptionState::encrypted);
    EXPECT_THROW(std::ignore = encrypted.decrypt(*password + "x"),
                 WrongPasswordError);
    return encrypted.decrypt(*password);
  }();

  const Document reopened = file.document();
  EXPECT_EQ(reopened.document_type(), document.document_type());

  if (sheet) {
    EXPECT_EQ(first_sheet(reopened).cell(column, 0).value().text(),
              expected.front());
    return;
  }
  const std::string text = all_text(reopened.root_element());
  for (const std::string &content : expected) {
    EXPECT_NE(text.find(content), std::string::npos) << content;
  }
  // a save that loses a part the edit did not touch reads back short
  EXPECT_EQ(text, all_text(document.root_element()));
}

} // namespace

/// Every editable document of the corpus takes a small edit, saves, and opens
/// again with the edit in it. The saved files stay under `output/saved` for
/// `test/scripts/check_saved_files.py`, which loads them in LibreOffice.
TEST(SaveCorpus, a_small_edit_saves_and_opens_again) {
  const std::filesystem::path saved_root =
      std::filesystem::current_path() / "output" / "saved";
  std::size_t saved = 0;
  std::size_t encrypted = 0;

  for (const TestFile &test_file : TestData::test_files()) {
    const std::optional<Document> document = editable_document(test_file);
    if (!document.has_value()) {
      continue;
    }
    SCOPED_TRACE(test_file.short_path);
    try {
      round_trip(*document, saved_root / test_file.short_path,
                 test_file.password);
      if (test_file.password.has_value()) {
        document->remove_password();
        round_trip(*document, saved_root / "clear" / test_file.short_path,
                   std::nullopt);
      }
    } catch (const std::exception &e) {
      ADD_FAILURE() << e.what();
    }
    ++saved;
    encrypted += test_file.password.has_value() ? 1 : 0;
  }

  if (saved == 0) {
    GTEST_SKIP() << "No editable corpus files available";
  }
  EXPECT_GT(encrypted, 0u);
}
