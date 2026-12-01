#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/logger.hpp>
#include <odr/odr.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/open_strategy.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace odr;

namespace {

class DocumentRestore : public testing::TestWithParam<FileType> {};

std::vector<Element> paragraphs(const Document &document) {
  std::vector<Element> result;
  for (const Element child : document.root_element().children()) {
    if (child.type() == ElementType::paragraph) {
      result.push_back(child);
    }
  }
  return result;
}

std::string text_of(const Element &element) {
  std::string result;
  if (element.type() == ElementType::text) {
    result += element.as_text().content();
  }
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

/// The runs under @p element, in document order.
std::vector<Element> runs(const Element &element) {
  std::vector<Element> result;
  for (const Element child : element.children()) {
    if (child.type() == ElementType::text) {
      result.push_back(child);
    }
    for (const Element &run : runs(child)) {
      result.push_back(run);
    }
  }
  return result;
}

/// The last child of @p element.
Element last_child(const Element &element) {
  Element result;
  for (const Element child : element.children()) {
    result = child;
  }
  return result;
}

std::vector<std::string> texts(const Document &document) {
  std::vector<std::string> result;
  for (const Element &paragraph : paragraphs(document)) {
    result.push_back(text_of(paragraph));
  }
  return result;
}

/// Three paragraphs: `a` and `b` as two runs in the first, `c`, `d`.
Document three_paragraphs(const FileType type) {
  const Document document = create_document(type);
  const Paragraph first = paragraphs(document).front().as_paragraph();
  const Text a = document.append_text(first, "a");
  std::ignore = document.insert_text_after(a, "b");
  const Paragraph second = document.insert_paragraph_after(first);
  std::ignore = document.append_text(second, "c");
  const Paragraph third = document.insert_paragraph_after(second);
  std::ignore = document.append_text(third, "d");
  return document;
}

std::string saved(const Document &document) {
  std::ostringstream out;
  document.save(out);
  return out.str();
}

Document reopen(const Document &document) {
  return open(document.save_to_memory(),
              DecodeOptions::as(document.file_type()))
      .as_document_file()
      .document();
}

} // namespace

INSTANTIATE_TEST_SUITE_P(DocumentRestore, DocumentRestore,
                         testing::Values(FileType::opendocument_text,
                                         FileType::office_open_xml_document),
                         [](const testing::TestParamInfo<FileType> &info) {
                           return file_type_to_string(info.param);
                         });

TEST_P(DocumentRestore, a_removed_run_returns_under_its_id) {
  const Document document = three_paragraphs(GetParam());
  const Element run = runs(paragraphs(document).front()).front();
  const ElementIdentifier id = run.identifier();

  document.remove(run);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"b", "c", "d"}));
  EXPECT_FALSE(document.element_by_id(id));

  const Element restored = document.restore(id);

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_EQ(restored.identifier(), id);
  EXPECT_EQ(restored.as_text().content(), "a");
}

TEST_P(DocumentRestore, a_removed_paragraph_returns_between_its_neighbours) {
  const Document document = three_paragraphs(GetParam());
  const Element second = paragraphs(document)[1];
  const ElementIdentifier run_id = runs(second).front().identifier();

  document.remove(second);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"ab", "d"}));
  EXPECT_FALSE(document.element_by_id(run_id));

  std::ignore = document.restore(second.identifier());

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_TRUE(document.element_by_id(run_id));
  EXPECT_EQ(texts(reopen(document)),
            (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, the_only_run_returns_into_its_empty_paragraph) {
  const Document document = three_paragraphs(GetParam());
  const Element run = runs(paragraphs(document)[1]).front();

  document.remove(run);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"ab", "", "d"}));
  std::ignore = document.restore(run.identifier());

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_EQ(texts(reopen(document)),
            (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, a_descendant_brings_back_what_was_removed) {
  const Document document = three_paragraphs(GetParam());
  const Element third = paragraphs(document)[2];
  const ElementIdentifier run_id = runs(third).front().identifier();

  document.remove(third);
  std::ignore = document.restore(run_id);

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, what_was_removed_is_not_saved) {
  const Document document = three_paragraphs(GetParam());
  document.remove(paragraphs(document)[1]);

  EXPECT_EQ(saved(document).find("odr:parked"), std::string::npos);
  EXPECT_EQ(texts(reopen(document)), (std::vector<std::string>{"ab", "d"}));
}

TEST_P(DocumentRestore, refuses_what_was_not_removed) {
  const Document document = three_paragraphs(GetParam());

  EXPECT_THROW(std::ignore =
                   document.restore(paragraphs(document)[1].identifier()),
               std::invalid_argument);
}

TEST_P(DocumentRestore, refuses_where_the_neighbour_it_followed_is_gone) {
  const Document document = three_paragraphs(GetParam());
  const Element second = paragraphs(document)[1];
  const Element third = paragraphs(document)[2];

  document.remove(third);
  document.remove(second);

  EXPECT_THROW(std::ignore = document.restore(third.identifier()),
               std::invalid_argument);
  std::ignore = document.restore(second.identifier());
  std::ignore = document.restore(third.identifier());
  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, an_unmerge_takes_a_merge_back) {
  const Document document = three_paragraphs(GetParam());
  const Paragraph first = paragraphs(document)[0].as_paragraph();
  const Element second = paragraphs(document)[1];
  const Element cut = last_child(first);
  const ElementIdentifier c_id = runs(second).front().identifier();

  document.merge_paragraph_with_next(first);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"abc", "d"}));

  const Paragraph back =
      document.unmerge_paragraph(first, cut, second.identifier());

  EXPECT_EQ(back.identifier(), second.identifier());
  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_EQ(runs(back).front().identifier(), c_id);
  EXPECT_EQ(texts(reopen(document)),
            (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, an_unmerge_cuts_after_a_run_as_a_split_does) {
  const Document document = three_paragraphs(GetParam());
  const Paragraph first = paragraphs(document)[0].as_paragraph();
  const Element second = paragraphs(document)[1];
  const Element b = runs(first).back();

  document.merge_paragraph_with_next(first);
  std::ignore = document.unmerge_paragraph(first, b, second.identifier());

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_EQ(texts(reopen(document)),
            (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, an_unmerge_without_a_cut_takes_every_child) {
  const Document document = three_paragraphs(GetParam());
  const Paragraph first = paragraphs(document)[0].as_paragraph();
  const Element second = paragraphs(document)[1];
  while (const Element child = last_child(first)) {
    document.remove(child);
  }

  document.merge_paragraph_with_next(first);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"c", "d"}));
  std::ignore =
      document.unmerge_paragraph(first, Element(), second.identifier());

  EXPECT_EQ(texts(document), (std::vector<std::string>{"", "c", "d"}));
}

TEST_P(DocumentRestore, an_unmerge_refuses_a_paragraph_that_is_there) {
  const Document document = three_paragraphs(GetParam());
  const Paragraph first = paragraphs(document)[0].as_paragraph();

  EXPECT_THROW(std::ignore = document.unmerge_paragraph(
                   first, Element(), paragraphs(document)[1].identifier()),
               std::invalid_argument);
  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
}

TEST_P(DocumentRestore, refuses_a_restore_out_of_order) {
  const Document document = three_paragraphs(GetParam());
  const Element second = paragraphs(document)[1];
  const Element third = paragraphs(document)[2];

  document.remove(second);
  document.remove(third);

  // both sat after the first paragraph, and only the order taken back keeps
  // them where they were
  EXPECT_THROW(std::ignore = document.restore(second.identifier()),
               std::invalid_argument);
  std::ignore = document.restore(third.identifier());
  std::ignore = document.restore(second.identifier());
  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
}

namespace {

using Part = std::pair<std::string, std::string>;

Document package_of(const std::vector<Part> &parts) {
  internal::zip::ZipArchive archive;
  for (const auto &[path, content] : parts) {
    archive.insert_file(std::end(archive), internal::RelPath(path),
                        std::make_shared<internal::MemoryFile>(content));
  }
  std::stringstream out;
  archive.save(out);
  return DecodedFile(internal::open_strategy::open_file(
                         std::make_shared<internal::MemoryFile>(out.str()), {},
                         Logger::null()))
      .as_document_file()
      .document();
}

Document docx_of(const std::string &body) {
  return package_of(
      {{"_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)"
        R"(</Relationships>)"},
       {"word/document.xml",
        R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>)" +
            body + R"(</w:body></w:document>)"}});
}

Document pptx_of(const std::string &paragraphs) {
  return package_of(
      {{"ppt/presentation.xml",
        R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
        R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst></p:presentation>)"},
       {"ppt/_rels/presentation.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/></Relationships>)"},
       {"ppt/slides/slide1.xml",
        R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main">)"
        R"(<p:cSld><p:spTree><p:sp><p:txBody>)" +
            paragraphs + R"(</p:txBody></p:sp></p:spTree></p:cSld></p:sld>)"}});
}

std::string part_of(const Document &document, const std::string &path) {
  const std::shared_ptr<internal::abstract::File> saved =
      std::make_shared<internal::MemoryFile>(
          std::string(document.save_to_memory().memory_data().value()));
  return internal::util::stream::read(*internal::zip::ZipFile(saved)
                                           .archive()
                                           ->as_filesystem()
                                           ->open(internal::AbsPath("/" + path))
                                           ->stream());
}

Element nth_of_type(const Element &root, const ElementType type,
                    std::uint32_t &ordinal) {
  if (root.type() == type && ordinal-- == 0) {
    return root;
  }
  for (const Element child : root.children()) {
    if (const Element found = nth_of_type(child, type, ordinal)) {
      return found;
    }
  }
  return {};
}

Element nth_of_type(const Document &document, const ElementType type,
                    std::uint32_t ordinal) {
  return nth_of_type(document.root_element(), type, ordinal);
}

} // namespace

TEST(DocumentRestore, docx_a_paragraph_after_a_list_returns_after_it) {
  const std::string item =
      R"(<w:pPr><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr></w:pPr>)";
  const Document document = docx_of(
      R"(<w:p><w:r><w:t>P1</w:t></w:r></w:p>)"
      "<w:p>" +
      item + R"(<w:r><w:t>A</w:t></w:r></w:p>)" + "<w:p>" + item +
      R"(<w:r><w:t>B</w:t></w:r></w:p><w:p><w:r><w:t>P2</w:t></w:r></w:p>)");
  Element last;
  for (const Element child : document.root_element().children()) {
    last = child;
  }

  document.remove(last);
  std::ignore = document.restore(last.identifier());

  const std::string saved = part_of(document, "word/document.xml");
  EXPECT_LT(saved.find(">B<"), saved.find(">P2<"));
}

TEST(DocumentRestore, docx_the_only_paragraph_returns_ahead_of_sect_pr) {
  const Document document =
      docx_of(R"(<w:p><w:r><w:t>P1</w:t></w:r></w:p><w:sectPr/>)");
  const Element paragraph = nth_of_type(document, ElementType::paragraph, 0);

  document.remove(paragraph);
  std::ignore = document.restore(paragraph.identifier());

  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:p><w:r><w:t>P1</w:t></w:r></w:p><w:sectPr/>)"),
            std::string::npos);
}

TEST(DocumentRestore, pptx_the_only_run_returns_ahead_of_end_para_r_pr) {
  const Document document = pptx_of(
      R"(<a:p><a:r><a:t>one</a:t></a:r><a:endParaRPr lang="en"/></a:p>)");
  const Element run = nth_of_type(document, ElementType::text, 0);

  document.remove(run);
  std::ignore = document.restore(run.identifier());

  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:p><a:r><a:t>one</a:t></a:r>)"
                      R"(<a:endParaRPr lang="en"/></a:p>)"),
            std::string::npos);
}

TEST(DocumentRestore, pptx_a_merge_and_an_unmerge_keep_end_para_r_pr_last) {
  const Document document = pptx_of(
      R"(<a:p><a:r><a:t>one</a:t></a:r><a:endParaRPr lang="en"/></a:p>)"
      R"(<a:p><a:r><a:t>two</a:t></a:r><a:endParaRPr lang="de"/></a:p>)");
  const Paragraph first =
      nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
  const Element second = nth_of_type(document, ElementType::paragraph, 1);
  const Element cut = nth_of_type(document, ElementType::span, 0);

  document.merge_paragraph_with_next(first);
  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:r><a:t>two</a:t></a:r><a:endParaRPr lang="en"/>)"),
            std::string::npos);
  std::ignore = document.unmerge_paragraph(first, cut, second.identifier());

  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:p><a:r><a:t>one</a:t></a:r>)"
                      R"(<a:endParaRPr lang="en"/></a:p>)"
                      R"(<a:p><a:r><a:t>two</a:t></a:r>)"
                      R"(<a:endParaRPr lang="de"/></a:p>)"),
            std::string::npos);
}

TEST_P(DocumentRestore,
       a_run_removed_before_a_merge_returns_in_place_after_it) {
  const Document document = three_paragraphs(GetParam());
  const Paragraph first = paragraphs(document)[0].as_paragraph();
  const Element b = runs(first).back();
  const Element cut = runs(first).front();

  // the merge goes the other way: the second paragraph takes nothing, the
  // first loses `b` and then takes `c`
  document.remove(b);
  const Element second = paragraphs(document)[1];
  document.merge_paragraph_with_next(first);
  ASSERT_EQ(texts(document), (std::vector<std::string>{"ac", "d"}));

  std::ignore = document.unmerge_paragraph(first, cut, second.identifier());
  std::ignore = document.restore(b.identifier());

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab", "c", "d"}));
  EXPECT_EQ(texts(reopen(document)),
            (std::vector<std::string>{"ab", "c", "d"}));
}
