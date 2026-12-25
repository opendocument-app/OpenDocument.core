#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>
#include <odr/html.hpp>
#include <odr/internal/abstract/document.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/temporary_file.hpp>
#include <odr/internal/odf/odf_crypto.hpp>
#include <odr/internal/odf/odf_file.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>
#include <odr/table_position.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace odr;
using namespace odr::test;

namespace {

Element find_paragraph_with_text_prefix(const Element root,
                                        const std::string &prefix) {
  for (const Element child : root.children()) {
    if (child.type() == ElementType::paragraph) {
      if (const Element first_child = child.first_child();
          first_child && first_child.type() == ElementType::text &&
          first_child.as_text().content().starts_with(prefix)) {
        return child;
      }
    }
    if (const Element match = find_paragraph_with_text_prefix(child, prefix)) {
      return match;
    }
  }
  return {};
}

std::size_t set_every_text(const Element element, const std::string &content) {
  std::size_t count = 0;
  for (const Element child : element.children()) {
    count += set_every_text(child, content);
  }
  if (const Text text = element.as_text(); text && !text.content().empty()) {
    text.set_content(content);
    ++count;
  }
  return count;
}

std::size_t expect_every_text(const Element element,
                              const std::string &content) {
  std::size_t count = 0;
  for (const Element child : element.children()) {
    count += expect_every_text(child, content);
  }
  if (const Text text = element.as_text(); text && !text.content().empty()) {
    EXPECT_EQ(content, text.content());
    ++count;
  }
  return count;
}

/// The element `/child:N/cell:A1/...` names under @p root: a child by its
/// index, a sheet cell by its reference. What the tests address by, since an
/// id is meaningless outside the decode that assigned it.
Element navigate(const Element &root, const std::string &path) {
  Element at = root;
  std::size_t pos = 0;
  while (at && pos < path.size()) {
    if (path[pos] == '/') {
      ++pos;
      continue;
    }
    const std::size_t end = path.find('/', pos);
    const std::string segment = path.substr(pos, end - pos);
    pos = end == std::string::npos ? path.size() : end;
    const std::size_t colon = segment.find(':');
    const std::string kind = segment.substr(0, colon);
    const std::string argument = segment.substr(colon + 1);
    if (kind == "child") {
      at = at.first_child();
      for (auto n = std::stoul(argument); n > 0 && at; --n) {
        at = at.next_sibling();
      }
    } else if (kind == "cell") {
      const TablePosition position(argument);
      at = at.as_sheet().cell(position.column, position.row);
    } else {
      return {};
    }
  }
  return at;
}

/// The `/child:N/...` path from the root down to @p element, which
/// `navigate` reads back.
std::string path_of(Element element) {
  std::string path;
  while (const Element parent = element.parent()) {
    std::uint32_t index = 0;
    for (Element sibling = element.previous_sibling(); sibling;
         sibling = sibling.previous_sibling()) {
      ++index;
    }
    path = "/child:" + std::to_string(index) + path;
    element = parent;
  }
  return path;
}

void expect_text_at(const Document &document, const std::string &path,
                    const std::string &expected) {
  EXPECT_EQ(expected,
            navigate(document.root_element(), path).as_text().content());
}

using TextEdits = std::vector<std::pair<std::string, std::string>>;

/// One `setText` op per @p edits entry. A test states the path because that is
/// what a reader can check; an op states the id the element carries.
std::string set_text_ops(const Document &document, const TextEdits &edits) {
  nlohmann::json ops = nlohmann::json::array();
  for (const auto &[path, text] : edits) {
    const Element element = navigate(document.root_element(), path);
    if (!element) {
      throw std::runtime_error("no element at " + path);
    }
    ops.push_back({{"op", "setText"},
                   {"id", element.identifier()},
                   {"from", element.as_text().content()},
                   {"text", text}});
  }
  return nlohmann::json{{"version", 3}, {"ops", ops}}.dump();
}

/// Applies what @p make_ops states against the opened document, saves to
/// `output_name` and reopens it, so the assertions see what was written.
Document
edit_and_reload(const std::string &path,
                const std::function<std::string(const Document &)> &make_ops,
                const std::string &output_name) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path(path), {}, logger).as_document_file();
  const Document document = document_file.document();

  document.edit(make_ops(document));

  const std::string output_path =
      (std::filesystem::current_path() / output_name).string();
  document.save(output_path);

  return open(output_path).as_document_file().document();
}

Document edit_and_reload(const std::string &path, const TextEdits &edits,
                         const std::string &output_name) {
  return edit_and_reload(
      path,
      [&](const Document &document) { return set_text_ops(document, edits); },
      output_name);
}

/// `pages.ods` is password-protected; every test that wants its content opens
/// it this way.
Document decrypted_pages_ods() {
  const std::string path = "odr-public/ods/pages.ods";
  return open(TestData::test_file_path(path))
      .as_document_file()
      .decrypt(TestData::test_file(path).password.value())
      .document();
}

} // namespace

TEST(Document, odt) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odt/about.odt"), {}, logger)
          .as_document_file();

  EXPECT_EQ(document_file.file_type(), FileType::opendocument_text);

  const Document document = document_file.document();

  EXPECT_EQ(document.document_type(), DocumentType::text);

  const PageLayout page_layout =
      document.root_element().as_text_root().page_layout();
  EXPECT_TRUE(page_layout.width.has_value());
  EXPECT_EQ(Measure("8.2673in"), page_layout.width);
  EXPECT_TRUE(page_layout.height.has_value());
  EXPECT_EQ(Measure("11.6925in"), page_layout.height);
  EXPECT_TRUE(page_layout.margin.top.has_value());
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.top);
}

TEST(Document, docx_page_layout) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/docx/sample3.docx"), {}, logger)
          .as_document_file();

  const Document document = document_file.document();

  const PageLayout page_layout =
      document.root_element().as_text_root().page_layout();
  // Two sections; the 0.5in bottom margin is the first one's, the body's own
  // `w:sectPr` says 1in.
  EXPECT_EQ(Measure("8.5in"), page_layout.width);
  EXPECT_EQ(Measure("11in"), page_layout.height);
  EXPECT_EQ(Measure("1in"), page_layout.margin.top);
  EXPECT_EQ(Measure("1in"), page_layout.margin.right);
  EXPECT_EQ(Measure("0.5in"), page_layout.margin.bottom);
  EXPECT_EQ(Measure("1in"), page_layout.margin.left);
}

// #816
TEST(Document, ods_sheet_page_layout) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/ods/file_example_ODS_100.ods"),
           {}, logger)
          .as_document_file();

  const Document document = document_file.document();
  const PageLayout page_layout =
      (*document.root_element().children().begin()).as_sheet().page_layout();
  EXPECT_EQ(Measure("8.2681in"), page_layout.width);
  EXPECT_EQ(Measure("11.6929in"), page_layout.height);
  EXPECT_EQ(PrintOrientation::portrait, page_layout.print_orientation);
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.top);
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.right);
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.bottom);
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.left);
}

// Producers commonly state margins only and leave the paper to the printer.
TEST(Document, ods_sheet_page_layout_without_a_paper_size) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/ods/file_example_ODS_10.ods"),
           {}, logger)
          .as_document_file();

  const Document document = document_file.document();
  const PageLayout page_layout =
      (*document.root_element().children().begin()).as_sheet().page_layout();

  EXPECT_FALSE(page_layout.width.has_value());
  EXPECT_FALSE(page_layout.height.has_value());
  EXPECT_EQ(Measure("0.7874in"), page_layout.margin.left);
}

TEST(Document, xlsx_sheet_names) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/xlsx/sampledatainsurance.xlsx"),
           {}, logger)
          .as_document_file();
  const Document document = document_file.document();

  std::vector<std::string> names;
  for (const Element child : document.root_element().children()) {
    names.push_back(child.as_sheet().name());
  }

  EXPECT_EQ((std::vector<std::string>{"Instructions", "PolicyData", "MyLinks"}),
            names);
}

TEST(Document, odt_element_round_trips_through_its_id_and_its_path) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odt/about.odt"), {}, logger)
          .as_document_file();

  EXPECT_EQ(document_file.file_type(), FileType::opendocument_text);

  const Document document = document_file.document();

  EXPECT_EQ(document.document_type(), DocumentType::text);

  const Element root = document.root_element();
  const Element p1 = root.first_child();
  EXPECT_EQ(p1.type(), ElementType::paragraph);
  const Element t1 = p1.first_child();
  EXPECT_EQ(t1.type(), ElementType::text);

  EXPECT_EQ(document.element_by_id(t1.identifier()), t1);
  EXPECT_EQ(navigate(root, path_of(t1)), t1);
}

TEST(Document, odt_element_at_a_path) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odt/style-various-1.odt"), {},
           logger)
          .as_document_file();

  EXPECT_EQ(document_file.file_type(), FileType::opendocument_text);

  const Document document = document_file.document();

  EXPECT_EQ(document.document_type(), DocumentType::text);

  const Element root = document.root_element();

  const Element cell_via_path =
      navigate(root, "/child:41/child:0/child:1/child:0/child:0");
  EXPECT_EQ(cell_via_path.type(), ElementType::text);
  EXPECT_EQ(cell_via_path.as_text().content(), "B1");
}

TEST(Document, odt_text_position) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odt/style-various-1.odt"), {},
           logger)
          .as_document_file();
  const Document document = document_file.document();
  const Element root = document.root_element();

  const Element superscript =
      find_paragraph_with_text_prefix(root, "Superscript");
  ASSERT_TRUE(superscript);
  const TextStyle superscript_style = superscript.as_paragraph().text_style();
  EXPECT_EQ(FontPosition::super, superscript_style.font_position);
  // `style:text-position="super 58%"` scales the inherited 12pt font
  ASSERT_TRUE(superscript_style.font_size.has_value());
  EXPECT_NEAR(6.96, superscript_style.font_size->magnitude(), 1e-9);

  const Element subscript = find_paragraph_with_text_prefix(root, "Subscript");
  ASSERT_TRUE(subscript);
  const TextStyle subscript_style = subscript.as_paragraph().text_style();
  EXPECT_EQ(FontPosition::sub, subscript_style.font_position);

  const Element normal = find_paragraph_with_text_prefix(root, "Default");
  ASSERT_TRUE(normal);
  EXPECT_FALSE(normal.as_paragraph().text_style().font_position.has_value());
}

TEST(Document, odt_line_height_and_text_indent) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odt/file-sample_100kB.odt"), {},
           logger)
          .as_document_file();
  const Document document = document_file.document();
  const Element root = document.root_element();

  const Element heading =
      find_paragraph_with_text_prefix(root, "Lorem ipsum dolor");
  ASSERT_TRUE(heading);
  EXPECT_EQ(Measure("0.25in"), heading.as_paragraph().style().text_indent);

  const Element body = find_paragraph_with_text_prefix(root, "Morbi viverra");
  ASSERT_TRUE(body);
  EXPECT_EQ(Measure("120%"), body.as_paragraph().style().line_height);
}

TEST(Document, odg) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/odg/sample.odg"), {}, logger)
          .as_document_file();

  EXPECT_EQ(document_file.file_type(), FileType::opendocument_graphics);

  const Document document = document_file.document();

  EXPECT_EQ(document.document_type(), DocumentType::drawing);

  for (const Element child : document.root_element().children()) {
    const PageLayout page_layout = child.as_page().page_layout();
    EXPECT_TRUE(page_layout.width.has_value());
    EXPECT_EQ(Measure("21cm"), page_layout.width);
    EXPECT_TRUE(page_layout.height.has_value());
    EXPECT_EQ(Measure("29.7cm"), page_layout.height);
    EXPECT_TRUE(page_layout.margin.top.has_value());
    EXPECT_EQ(Measure("1cm"), page_layout.margin.top);
  }
}

namespace {

void edit_every_text_and_reload(const std::string &path,
                                const std::string &output_name) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path(path), {}, logger).as_document_file();
  const Document document = document_file.document();

  const std::size_t edited =
      set_every_text(document.root_element(), "hello world!");
  ASSERT_GT(edited, 0u);

  const std::string output_path =
      (std::filesystem::current_path() / output_name).string();
  document.save(output_path);

  const Document reloaded = open(output_path).as_document_file().document();
  EXPECT_EQ(expect_every_text(reloaded.root_element(), "hello world!"), edited);
}

} // namespace

TEST(Document, edit_odt) {
  edit_every_text_and_reload("odr-public/odt/about.odt", "about_edit.odt");
}

TEST(Document, edit_docx) {
  edit_every_text_and_reload("odr-public/docx/style-various-1.docx",
                             "style-various-1_edit.docx");
}

TEST(Document, edit_odt_diff) {
  const Document document =
      edit_and_reload("odr-public/odt/style-various-1.odt",
                      {{"/child:16/child:0", "Outasdfsdafdline"},
                       {"/child:24/child:0", "Colorasdfasdfasdfed Line"},
                       {"/child:6/child:0", "Text hello world!"}},
                      "style-various-1_edit_diff.odt");

  expect_text_at(document, "/child:16/child:0", "Outasdfsdafdline");
  expect_text_at(document, "/child:24/child:0", "Colorasdfasdfasdfed Line");
  expect_text_at(document, "/child:6/child:0", "Text hello world!");
}

// Asserted in memory: `pages.ods` is password-protected, and a decrypted
// package is not savable — see `a_decrypted_package_is_not_savable`.
TEST(Document, edit_ods_diff) {
  const Document document = decrypted_pages_ods();

  document.edit(set_text_ops(
      document, {{"/child:0/cell:A1/child:0/child:0", "Page 1 hi"},
                 {"/child:1/cell:A1/child:0/child:0", "Page 2 hihi"},
                 {"/child:2/cell:A1/child:0/child:0", "Page 3 hihihi"},
                 {"/child:3/cell:A1/child:0/child:0", "Page 4 hihihihi"},
                 {"/child:4/cell:A1/child:0/child:0", "Page 5 hihihihihi"}}));

  expect_text_at(document, "/child:0/cell:A1/child:0/child:0", "Page 1 hi");
  expect_text_at(document, "/child:1/cell:A1/child:0/child:0", "Page 2 hihi");
  expect_text_at(document, "/child:2/cell:A1/child:0/child:0", "Page 3 hihihi");
  expect_text_at(document, "/child:3/cell:A1/child:0/child:0",
                 "Page 4 hihihihi");
  expect_text_at(document, "/child:4/cell:A1/child:0/child:0",
                 "Page 5 hihihihihi");
}

// Saving would rebuild the package from the decrypted filesystem, handing out
// what the password protects.
TEST(Document, a_decrypted_package_is_not_savable_without_a_password) {
  const Document document = decrypted_pages_ods();

  EXPECT_FALSE(document.is_savable());
  EXPECT_TRUE(document.is_savable(true));

  const std::string path =
      (std::filesystem::current_path() / "decrypted_save.ods").string();
  EXPECT_THROW(document.save(path), UnsupportedOperation);
  EXPECT_FALSE(std::filesystem::exists(path));

  std::ostringstream out;
  EXPECT_THROW(document.save(out), UnsupportedOperation);
  EXPECT_THROW((void)document.save_to_memory(), UnsupportedOperation);
}

namespace {

/// Every run under @p element, in document order, joined.
std::string text_of(const Element element) {
  std::string result;
  if (element.type() == ElementType::text) {
    result += element.as_text().content();
  }
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

/// Every run under @p element, in document order.
std::vector<Element> runs_of(const Element element) {
  std::vector<Element> runs;
  const auto walk = [&](this auto &&self, const Element at) -> void {
    if (at.type() == ElementType::text) {
      runs.push_back(at);
    }
    for (const Element child : at.children()) {
      self(child);
    }
  };
  walk(element);
  return runs;
}

/// The first paragraph of at least three runs - two ends and something
/// between them. Found rather than spelled: a data pin moves the index.
Element paragraph_of_several_runs(const Document &document) {
  for (const Element child : document.root_element().children()) {
    if (child.type() == ElementType::paragraph && runs_of(child).size() >= 3) {
      return child;
    }
  }
  return {};
}

/// A paragraph rewritten end to end, as an edit across its runs would.
std::string rewrite_paragraph_ops(const std::vector<Element> &runs) {
  nlohmann::json ops = nlohmann::json::array();
  ops.push_back({{"op", "setText"},
                 {"id", runs.front().identifier()},
                 {"from", runs.front().as_text().content()},
                 {"text", "head "}});
  for (std::size_t at = 1; at + 1 < runs.size(); ++at) {
    ops.push_back({{"op", "removeElement"}, {"id", runs[at].identifier()}});
  }
  ops.push_back({{"op", "setText"},
                 {"id", runs.back().identifier()},
                 {"from", runs.back().as_text().content()},
                 {"text", "tail"}});
  ops.push_back({{"op", "insertRun"},
                 {"after", runs.back().identifier()},
                 {"text", " and more"},
                 {"id", "0:1"}});
  return nlohmann::json{{"version", 3}, {"ops", ops}}.dump();
}

/// Rewrites a paragraph of @p path's document across its runs, saves and
/// reopens, and answers what that paragraph then reads.
std::string edit_across_runs(const std::string &path,
                             const std::string &output_name) {
  std::string paragraph_path;
  const Document document = edit_and_reload(
      path,
      [&](const Document &opened) {
        const Element paragraph = paragraph_of_several_runs(opened);
        if (!paragraph) {
          throw std::runtime_error(path + " holds no paragraph of three runs");
        }
        paragraph_path = path_of(paragraph);
        return rewrite_paragraph_ops(runs_of(paragraph));
      },
      output_name);

  // no paragraph came or went, so the path still names the one that was edited
  return text_of(navigate(document.root_element(), paragraph_path));
}

} // namespace

// Reopening is what proves the package the engine wrote is sound.
TEST(Document, edit_odt_across_runs) {
  EXPECT_EQ(edit_across_runs("odr-public/odt/style-various-1.odt",
                             "style-various-1_edit_runs.odt"),
            "head tail and more");
}

TEST(Document, edit_docx_across_runs) {
  EXPECT_EQ(edit_across_runs("odr-public/docx/style-various-1.docx",
                             "style-various-1_edit_runs.docx"),
            "head tail and more");
}

namespace {

/// Splits a paragraph of several runs after its first run and types on into
/// the new one - what Enter and then a keystroke produce.
std::pair<std::string, std::string>
split_a_paragraph(const std::string &path, const std::string &output_name) {
  std::string paragraph_path;
  const Document document = edit_and_reload(
      path,
      [&](const Document &opened) {
        const Element paragraph = paragraph_of_several_runs(opened);
        if (!paragraph) {
          throw std::runtime_error(path + " holds no paragraph of three runs");
        }
        paragraph_path = path_of(paragraph);
        const std::vector<Element> runs = runs_of(paragraph);
        return nlohmann::json{{"version", 3},
                              {"ops",
                               {{{"op", "setText"},
                                 {"id", runs.front().identifier()},
                                 {"from", runs.front().as_text().content()},
                                 {"text", "head"}},
                                {{"op", "splitParagraph"},
                                 {"paragraph", paragraph.identifier()},
                                 {"after", runs.front().identifier()},
                                 {"id", "0:1"}},
                                {{"op", "insertRun"},
                                 {"before", runs[1].identifier()},
                                 {"text", "tail "},
                                 {"id", "0:2"}}}}}
            .dump();
      },
      output_name);

  const Element head = navigate(document.root_element(), paragraph_path);
  return {text_of(head), text_of(head.next_sibling())};
}

} // namespace

// Reopening is what proves the package the engine wrote is sound.
TEST(Document, edit_odt_splits_a_paragraph) {
  const auto &[head, tail] = split_a_paragraph(
      "odr-public/odt/style-various-1.odt", "style-various-1_edit_split.odt");

  EXPECT_EQ(head, "head");
  EXPECT_TRUE(tail.starts_with("tail ")) << tail;
}

TEST(Document, edit_docx_splits_a_paragraph) {
  const auto &[head, tail] =
      split_a_paragraph("odr-public/docx/style-various-1.docx",
                        "style-various-1_edit_split.docx");

  EXPECT_EQ(head, "head");
  EXPECT_TRUE(tail.starts_with("tail ")) << tail;
}

namespace {

/// The first paragraph of at least three runs, found anywhere in the tree - a
/// presentation puts its text inside frames rather than under the root.
Element slide_paragraph_of_several_runs(const Document &document) {
  const auto walk = [](this auto &&self, const Element element) -> Element {
    if (element.type() == ElementType::paragraph &&
        runs_of(element).size() >= 3) {
      return element;
    }
    for (const Element child : element.children()) {
      if (const Element found = self(child)) {
        return found;
      }
    }
    return {};
  };
  return walk(document.root_element());
}

} // namespace

// Reopening is what proves the package the engine wrote is sound.
TEST(Document, edit_pptx_across_runs) {
  const std::string path = "odr-public/pptx/2025-09-11.15_35_15.pptx";
  std::string paragraph_path;
  const Document document = edit_and_reload(
      path,
      [&](const Document &opened) {
        EXPECT_TRUE(opened.is_editable());
        EXPECT_TRUE(opened.is_savable());
        const Element paragraph = slide_paragraph_of_several_runs(opened);
        if (!paragraph) {
          throw std::runtime_error(path + " holds no paragraph of three runs");
        }
        paragraph_path = path_of(paragraph);
        return rewrite_paragraph_ops(runs_of(paragraph));
      },
      "pptx_edit_runs.pptx");

  EXPECT_EQ(text_of(navigate(document.root_element(), paragraph_path)),
            "head tail and more");
}

// The same split as a text document, over `a:p` and `a:r`.
TEST(Document, edit_pptx_splits_a_paragraph) {
  const std::string path = "odr-public/pptx/2025-09-11.15_35_15.pptx";
  std::string paragraph_path;
  const Document document = edit_and_reload(
      path,
      [&](const Document &opened) {
        const Element paragraph = slide_paragraph_of_several_runs(opened);
        if (!paragraph) {
          throw std::runtime_error(path + " holds no paragraph of three runs");
        }
        paragraph_path = path_of(paragraph);
        const std::vector<Element> runs = runs_of(paragraph);
        return nlohmann::json{{"version", 3},
                              {"ops",
                               {{{"op", "setText"},
                                 {"id", runs.front().identifier()},
                                 {"from", runs.front().as_text().content()},
                                 {"text", "head"}},
                                {{"op", "splitParagraph"},
                                 {"paragraph", paragraph.identifier()},
                                 {"after", runs.front().identifier()},
                                 {"id", "0:1"}}}}}
            .dump();
      },
      "pptx_edit_split.pptx");

  const Element head = navigate(document.root_element(), paragraph_path);
  EXPECT_EQ(text_of(head), "head");
  EXPECT_EQ(head.next_sibling().type(), ElementType::paragraph);
  EXPECT_FALSE(text_of(head.next_sibling()).empty());
}

TEST(Document, edit_docx_diff) {
  const Document document = edit_and_reload(
      "odr-public/docx/style-various-1.docx",
      {{"/child:16/child:0/child:0", "Outasdfsdafdline"},
       {"/child:24/child:0/child:0", "Colorasdfasdfasdfed Line"},
       {"/child:6/child:0/child:0", "Text hello world!"}},
      "style-various-1_edit_diff.docx");

  expect_text_at(document, "/child:16/child:0/child:0", "Outasdfsdafdline");
  expect_text_at(document, "/child:24/child:0/child:0",
                 "Colorasdfasdfasdfed Line");
  expect_text_at(document, "/child:6/child:0/child:0", "Text hello world!");
}

namespace {

/// The one document `save` writes as xml rather than as a zip.
constexpr const char *flat_odt =
    R"(<?xml version="1.0" encoding="UTF-8"?>)"
    R"(<office:document office:mimetype=")"
    R"(application/vnd.oasis.opendocument.text">)"
    R"(<office:body><office:text><text:p>hello</text:p></office:text>)"
    R"(</office:body></office:document>)";

} // namespace

TEST(Document, save_to_memory_round_trips_a_flat_document) {
  const Document document =
      open(File::from_memory(flat_odt)).as_document_file().document();

  const std::size_t edited =
      set_every_text(document.root_element(), "hello world!");
  ASSERT_GT(edited, 0u);

  const File saved = document.save_to_memory();
  EXPECT_EQ(FileLocation::memory, saved.location());

  const Document reloaded = open(saved).as_document_file().document();
  EXPECT_EQ(expect_every_text(reloaded.root_element(), "hello world!"), edited);
}

TEST(Document, save_to_a_stream_writes_what_save_to_memory_holds) {
  const Document document =
      open(File::from_memory(flat_odt)).as_document_file().document();

  std::ostringstream out;
  document.save(out);

  EXPECT_EQ(out.str(), document.save_to_memory().memory_data().value());
}

TEST(Document, save_to_memory_round_trips_a_package) {
  const Document document =
      open(TestData::test_file_path("odr-public/odt/about.odt"))
          .as_document_file()
          .document();

  const std::size_t edited =
      set_every_text(document.root_element(), "hello world!");
  ASSERT_GT(edited, 0u);

  const Document reloaded =
      open(document.save_to_memory()).as_document_file().document();
  EXPECT_EQ(expect_every_text(reloaded.root_element(), "hello world!"), edited);
}

// `.doc` throws its source away as it parses, so there is nothing to write
// back.
TEST(Document, saving_an_unsavable_format_leaves_no_file) {
  const Document document =
      open(TestData::test_file_path("odr-public/doc/11KB.doc"))
          .as_document_file()
          .document();
  ASSERT_FALSE(document.is_savable());

  const std::string path =
      (std::filesystem::current_path() / "unsavable_save.doc").string();
  EXPECT_THROW(document.save(path), UnsupportedOperation);
  EXPECT_FALSE(std::filesystem::exists(path));

  std::ostringstream out;
  EXPECT_THROW(document.save(out), UnsupportedOperation);
  EXPECT_THROW((void)document.save_to_memory(), UnsupportedOperation);
}

namespace {

/// Bytes that do not compress, so the package reads them lazily from disk.
std::string incompressible_payload() {
  std::string payload(100000, '\0');
  std::uint32_t state = 1;
  for (char &byte : payload) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    byte = static_cast<char>(state);
  }
  return payload;
}

/// An `.odt` on disk with one paragraph and @p payload as a picture.
odr::internal::TemporaryDiskFile odt_with(const std::string &payload) {
  using namespace odr::internal;
  zip::ZipArchive archive;
  archive.insert_file(
      archive.end(), RelPath("mimetype"),
      std::make_shared<MemoryFile>("application/vnd.oasis.opendocument.text"),
      0);
  archive.insert_file(archive.end(), RelPath("content.xml"),
                      std::make_shared<MemoryFile>(
                          "<office:document-content><office:body><office:text>"
                          "<text:p>hello</text:p></office:text></office:body>"
                          "</office:document-content>"));
  archive.insert_file(archive.end(), RelPath("Pictures/data.bin"),
                      std::make_shared<MemoryFile>(payload));
  std::stringstream bytes;
  archive.save(bytes);
  return TemporaryDiskFileFactory::system_default().copy(bytes);
}

} // namespace

TEST(Document, repeated_saves_over_source_preserve_lazy_resources) {
  using namespace odr::internal;
  const std::string payload = incompressible_payload();
  const TemporaryDiskFile source = odt_with(payload);
  const std::string path = source.disk_path()->string();
  const odr::Document document = odr::open(path).as_document_file().document();
  const odr::File resource =
      document.as_filesystem().open("/Pictures/data.bin");
  const auto active = resource.stream();
  ASSERT_EQ(active->get(), static_cast<unsigned char>(payload[0]));
  std::filesystem::create_hard_link(path, path + ".alias");
  const TemporaryDiskFile alias(path + ".alias");
  for (const std::string &destination :
       {alias.disk_path().value().string(), path}) {
    for (const std::string &text :
         {std::string(2000, 'a'), std::string("bye")}) {
      ASSERT_EQ(set_every_text(document.root_element(), text), 1u);
      ASSERT_NO_THROW(document.save(destination));
      EXPECT_EQ(util::stream::read(*resource.stream()), payload);
      const odr::Document reopened =
          odr::open(destination).as_document_file().document();
      EXPECT_EQ(expect_every_text(reopened.root_element(), text), 1u);
      EXPECT_EQ(
          util::stream::read(
              *reopened.as_filesystem().open("/Pictures/data.bin").stream()),
          payload);
    }
  }
  EXPECT_EQ(util::stream::read(*active), payload.substr(1));
}

// The pooled read streams keep the replaced bytes readable on POSIX, so this
// truncates the source in place: only a released source survives that.
TEST(Document, a_released_source_reads_from_its_own_copy) {
  using namespace odr::internal;
  const std::string payload = incompressible_payload();
  const TemporaryDiskFile source = odt_with(payload);
  const AbsPath path = source.disk_path().value();
  const zip::ZipFile zip_file(std::make_shared<DiskFile>(path));
  const auto document =
      odf::OpenDocumentFile(zip_file.archive()->as_filesystem(), zip_file.zip())
          .document();
  const auto resource =
      document->as_filesystem()->open(AbsPath("/Pictures/data.bin"));
  ASSERT_EQ(util::stream::read(*resource->stream()), payload);

  document->release_source(path);
  std::ofstream(path.string(), std::ios::binary | std::ios::trunc) << "x";

  EXPECT_EQ(util::stream::read(*resource->stream()), payload);
}

TEST(Document, a_decrypted_document_saves_over_its_source) {
  using namespace odr::internal;
  const std::string payload = incompressible_payload();
  const TemporaryDiskFile clear = odt_with(payload);

  std::ostringstream by_file;
  odr::open(clear.disk_path()->string())
      .as_document_file()
      .document()
      .save(by_file, "secret");

  zip::ZipArchive wrapper;
  wrapper.insert_file(
      wrapper.end(), RelPath("mimetype"),
      std::make_shared<MemoryFile>("application/vnd.oasis.opendocument.text"),
      0);
  wrapper.insert_file(
      wrapper.end(), RelPath("encrypted-package"),
      std::make_shared<MemoryFile>(util::stream::read(*clear.stream())));
  std::ostringstream whole;
  odf::encrypt(wrapper, "secret").save(whole);

  for (const std::string &data : {by_file.str(), whole.str()}) {
    std::istringstream bytes(data);
    const TemporaryDiskFile source =
        TemporaryDiskFileFactory::system_default().copy(bytes);
    const AbsPath path = source.disk_path().value();
    const zip::ZipFile zip_file(std::make_shared<DiskFile>(path));
    const auto document =
        std::dynamic_pointer_cast<odf::OpenDocumentFile>(
            odf::OpenDocumentFile(zip_file.archive()->as_filesystem(),
                                  zip_file.zip())
                .decrypt("secret"))
            ->document();

    // truncated in place, as a pooled stream would keep replaced bytes readable
    document->release_source(path);
    std::ofstream(path.string(), std::ios::binary | std::ios::trunc) << "x";

    EXPECT_EQ(util::stream::read(*document->as_filesystem()
                                      ->open(AbsPath("/Pictures/data.bin"))
                                      ->stream()),
              payload);
    std::ostringstream again;
    ASSERT_NO_THROW(document->save(again, "secret"));
    EXPECT_NO_THROW(std::ignore = odr::open(odr::File::from_memory(again.str()))
                                      .as_document_file()
                                      .decrypt("secret")
                                      .document());
  }
}

TEST(Document, a_directory_in_place_of_the_manifest_is_none) {
  using namespace odr::internal;
  zip::ZipArchive archive;
  archive.insert_file(
      archive.end(), RelPath("mimetype"),
      std::make_shared<MemoryFile>("application/vnd.oasis.opendocument.text"),
      0);
  archive.insert_file(archive.end(), RelPath("content.xml"),
                      std::make_shared<MemoryFile>(
                          "<office:document-content><office:body><office:text/>"
                          "</office:body></office:document-content>"));
  archive.insert_directory(archive.end(), RelPath("META-INF/manifest.xml"));
  std::ostringstream out;
  archive.save(out);

  EXPECT_TRUE(odr::open(odr::File::from_memory(out.str()))
                  .as_document_file()
                  .document()
                  .root_element());
}

TEST(Document, a_password_that_cannot_open_the_file_is_refused) {
  const std::string path =
      (std::filesystem::current_path() / "refused_password").string();
  for (const FileType type :
       {FileType::opendocument_text, FileType::office_open_xml_document}) {
    const Document document = create_document(type);
    for (const std::string &password :
         {std::string(), std::string("a\0b", 3)}) {
      std::ostringstream out;
      EXPECT_THROW(document.save(out, password), std::invalid_argument);
      EXPECT_TRUE(out.str().empty());
      EXPECT_THROW(document.save(path, password), std::invalid_argument);
      EXPECT_THROW(std::ignore = document.save_to_memory(password),
                   std::invalid_argument);
    }
  }
  EXPECT_FALSE(std::filesystem::exists(path));
}
