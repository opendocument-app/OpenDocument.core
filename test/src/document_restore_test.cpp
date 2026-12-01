#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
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
