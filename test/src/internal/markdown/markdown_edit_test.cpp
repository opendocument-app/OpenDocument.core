#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/edit_replay.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace odr;
using odr::internal::EditReplay;

namespace {

Document document(const std::string &markdown) {
  return open(File::from_memory(markdown),
              DecodeOptions::as(FileType::markdown))
      .as_markdown_file()
      .document();
}

std::string saved(const Document &document) {
  std::ostringstream out;
  document.save(out);
  return out.str();
}

/// Every element under @p element, depth first.
std::vector<Element> all(const Element &element) {
  std::vector<Element> result;
  for (const Element child : element.children()) {
    result.push_back(child);
    for (const Element &descendant : all(child)) {
      result.push_back(descendant);
    }
  }
  return result;
}

std::vector<ElementIdentifier> ids_of(const Document &document,
                                      const ElementType type) {
  std::vector<ElementIdentifier> result;
  for (const Element &element : all(document.root_element())) {
    if (element.type() == type) {
      result.push_back(element.identifier());
    }
  }
  return result;
}

std::vector<ElementIdentifier> runs(const Document &document) {
  return ids_of(document, ElementType::text);
}
std::vector<ElementIdentifier> paragraphs(const Document &document) {
  return ids_of(document, ElementType::paragraph);
}

nlohmann::json envelope(nlohmann::json ops) {
  return {{"version", 3}, {"ops", std::move(ops)}};
}

/// Cuts the paragraph @p paragraph after the first byte of its only run.
nlohmann::json split_after_first(const ElementIdentifier paragraph,
                                 const ElementIdentifier run,
                                 const std::string &rest) {
  return {{{"op", "deleteText"}, {"id", run}, {"offset", 1}, {"text", rest}},
          {{"op", "insertRun"}, {"after", run}, {"text", rest}, {"id", "0:1"}},
          {{"op", "splitParagraph"},
           {"paragraph", paragraph},
           {"after", run},
           {"id", "0:2"}}};
}

} // namespace

TEST(MarkdownEdit, a_markdown_document_is_editable) {
  EXPECT_TRUE(document("text\n").is_editable());
}

TEST(MarkdownEdit, only_the_typed_block_is_written_anew) {
  const std::string markdown =
      "Title\n=====\n\n_some_ text\n\n[ref]: http://x\n\n* a\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  const ElementIdentifier text = runs(doc)[2];
  replay.apply(envelope({{{"op", "setText"},
                          {"id", text},
                          {"from", " text"},
                          {"text", " words"}}}));
  EXPECT_EQ(saved(doc),
            "Title\n=====\n\n*some* words\n\n[ref]: http://x\n\n* a\n");
}

TEST(MarkdownEdit, a_split_list_paragraph_opens_an_item_numbered_on) {
  const Document doc = document("3. ab\n4. c\n");
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(
      envelope(split_after_first(paragraphs(doc)[0], runs(doc)[0], "b")));
  EXPECT_EQ(saved(doc), "3. a\n4. b\n5. c\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "3. ab\n4. c\n");
}

TEST(MarkdownEdit, a_merge_into_a_list_item_takes_the_emptied_list) {
  const std::string markdown = "para\n\n- item\n\nafter\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "mergeParagraph"},
                              {"paragraph", paragraphs(doc)[0]},
                              {"next", paragraphs(doc)[1]}}}));
  EXPECT_EQ(saved(doc), "paraitem\n\nafter\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), markdown);
}

TEST(MarkdownEdit, a_removed_block_goes_with_its_source_and_comes_back) {
  const std::string markdown = "a\n\n_b_\n\nc\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(
      envelope({{{"op", "removeElement"}, {"id", paragraphs(doc)[1]}}}));
  EXPECT_EQ(saved(doc), "a\n\nc\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), markdown);
}

TEST(MarkdownEdit, a_run_takes_and_drops_bold_italic_and_strikethrough) {
  const Document doc = document("*x* y [z](u)\n");
  EditReplay replay(doc);
  const std::vector<ElementIdentifier> run = runs(doc);
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "setTextStyle"},
                              {"id", run[0]},
                              {"from", {{"italic", true}}},
                              {"style", {{"italic", false}}}},
                             {{"op", "setTextStyle"},
                              {"id", run[1]},
                              {"from", {{"strikethrough", false}}},
                              {"style", {{"strikethrough", true}}}},
                             {{"op", "setTextStyle"},
                              {"id", run[2]},
                              {"from", {{"bold", false}}},
                              {"style", {{"bold", true}}}}}));
  EXPECT_EQ(saved(doc), "x ~~y~~ [**z**](u)\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "*x* y [z](u)\n");
}

TEST(MarkdownEdit, a_style_on_part_of_a_span_cuts_it) {
  const Document doc = document("**a *b* c**\n");
  EditReplay replay(doc);
  replay.apply(envelope({{{"op", "setTextStyle"},
                          {"id", runs(doc)[1]},
                          {"from", {{"bold", true}}},
                          {"style", {{"bold", false}}}}}));
  EXPECT_EQ(saved(doc), "**a** *b* **c**\n");
}

TEST(MarkdownEdit, markdown_has_no_underline) {
  const Document doc = document("a\n");
  EditReplay replay(doc);
  EXPECT_THROW(replay.apply(envelope({{{"op", "setTextStyle"},
                                       {"id", runs(doc)[0]},
                                       {"from", {{"underline", false}}},
                                       {"style", {{"underline", true}}}}})),
               UnsupportedOperation);
  EXPECT_EQ(saved(doc), "a\n");
}

TEST(MarkdownEdit, a_split_heading_is_two_headings) {
  const Document doc = document("## ab\n");
  EditReplay replay(doc);
  replay.apply(
      envelope(split_after_first(paragraphs(doc)[0], runs(doc)[0], "b")));
  EXPECT_EQ(saved(doc), "## a\n\n## b\n");
}

TEST(MarkdownEdit, a_new_paragraph_in_a_list_item_loosens_the_list) {
  const Document doc = document("- a\n- b\n");
  EditReplay replay(doc);
  replay.apply(envelope({{{"op", "insertParagraph"},
                          {"after", paragraphs(doc)[0]},
                          {"id", "0:1"}},
                         {{"op", "insertRun"},
                          {"parent", "0:1"},
                          {"text", "more"},
                          {"id", "0:2"}}}));
  EXPECT_EQ(saved(doc), "- a\n\n  more\n\n- b\n");
}

TEST(MarkdownEdit, a_hard_break_is_typed) {
  const Document doc = document("a\n");
  EditReplay replay(doc);
  replay.apply(envelope(
      {{{"op", "insertLineBreak"}, {"after", runs(doc)[0]}, {"id", "0:1"}}}));
  // markdown has no break at the end of a paragraph
  EXPECT_EQ(saved(doc), "a\n");
  replay.apply(envelope({{{"op", "insertRun"},
                          {"parent", paragraphs(doc)[0]},
                          {"text", "b"},
                          {"id", "0:2"}}}));
  EXPECT_EQ(saved(doc), "a\\\nb\n");
}

TEST(MarkdownEdit, what_the_model_cannot_hold_is_not_editable) {
  const Document doc = document("![i](x.png) a\n\nb\n");
  std::vector<bool> editable;
  for (const Element &element : all(doc.root_element())) {
    if (element.type() == ElementType::paragraph) {
      editable.push_back(element.is_editable());
    }
  }
  EXPECT_EQ(editable, (std::vector<bool>{false, true}));
}

TEST(MarkdownEdit, a_paragraph_split_off_comes_before_what_followed) {
  const Document doc = document("ab\n\n[r]: http://x\n\n- i\n");
  EditReplay replay(doc);
  replay.apply(
      envelope(split_after_first(paragraphs(doc)[0], runs(doc)[0], "b")));
  EXPECT_EQ(saved(doc), "a\n\nb\n\n[r]: http://x\n\n- i\n");
}

TEST(MarkdownEdit, emphasis_typed_against_keeps_its_delimiters_working) {
  const auto text_of = [](const Document &doc) {
    std::string result;
    for (const Element &element : all(doc.root_element())) {
      if (element.type() == ElementType::text) {
        result += element.as_text().content();
      }
    }
    return result;
  };
  const auto spans_of = [](const Document &doc) {
    return ids_of(doc, ElementType::span).size();
  };
  const auto type_around = [](const std::string &markdown,
                              const std::string &before,
                              const std::string &after) {
    const Document doc = document(markdown);
    EditReplay replay(doc);
    std::vector<Element> text;
    for (const Element &element : all(doc.root_element())) {
      if (element.type() == ElementType::text) {
        text.push_back(element);
      }
    }
    const std::string first = text.front().as_text().content();
    const std::string last = text.back().as_text().content();
    replay.apply(envelope({{{"op", "setText"},
                            {"id", text.front().identifier()},
                            {"from", first},
                            {"text", first + before}},
                           {{"op", "setText"},
                            {"id", text.back().identifier()},
                            {"from", last},
                            {"text", after + last}}}));
    return doc;
  };

  // `x*"This"*y` opens and closes no emphasis: the delimiters go inside the
  // quotes instead
  const Document quoted = type_around("footer *\"This\"* as\n", "x", "y");
  EXPECT_EQ(saved(quoted), "footer x\"*This*\"y as\n");
  const Document quoted_read = document(saved(quoted));
  EXPECT_EQ(text_of(quoted_read), text_of(quoted));
  EXPECT_EQ(spans_of(quoted_read), 1);

  // nothing but punctuation has no letter for a delimiter to sit at
  const Document hash = type_around("ends at **#** now\n", "x", "");
  EXPECT_EQ(saved(hash), "ends at x# now\n");
  EXPECT_EQ(text_of(document(saved(hash))), text_of(hash));

  // an escaped character moves whole
  const Document escaped = type_around("a **\\*x** b\n", "y", "");
  EXPECT_EQ(saved(escaped), "a y\\***x** b\n");
  const Document escaped_read = document(saved(escaped));
  EXPECT_EQ(text_of(escaped_read), text_of(escaped));
  EXPECT_EQ(spans_of(escaped_read), 1);
}

TEST(MarkdownEdit, an_autolink_typed_into_stays_one_link) {
  for (const auto &[markdown, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {"see https://example.com/x here\n",
            "see [https\\://example.com/xy](https://example.com/x) here\n"},
           {"see www.example.com here\n",
            "see [www\\.example.comy](http://www.example.com) here\n"},
           {"see a@b.co here\n", "see [a\\@b.coy](mailto:a@b.co) here\n"},
           // md4c reads a url as the text of a link as a link in a link
           {"see [https://a.org/x](https://a.org/x) here\n",
            "see [https\\://a.org/xy](https://a.org/x) here\n"}}) {
    const Document doc = document(markdown);
    EditReplay replay(doc);
    const std::vector<Element> links = [&] {
      std::vector<Element> result;
      for (const Element &element : all(doc.root_element())) {
        if (element.type() == ElementType::link) {
          result.push_back(element);
        }
      }
      return result;
    }();
    ASSERT_FALSE(links.empty()) << markdown;
    Element text = links.front().first_child();
    while (text.type() != ElementType::text) {
      text = text.first_child();
    }
    const std::string before = text.as_text().content();
    replay.apply(envelope({{{"op", "setText"},
                            {"id", text.identifier()},
                            {"from", before},
                            {"text", before + "y"}}}));
    EXPECT_EQ(saved(doc), expected);
    const Document read = document(saved(doc));
    EXPECT_EQ(ids_of(read, ElementType::link).size(), 1) << saved(doc);
    EXPECT_EQ(runs(read).size(), 3) << saved(doc);
  }
}

TEST(MarkdownEdit, a_code_block_opening_on_empty_lines_is_written_whole) {
  const Document doc = document("a\n\n```\n\ncode\n\n```\n\nb\n");
  EditReplay replay(doc);
  const std::vector<ElementIdentifier> text = runs(doc);
  replay.apply(envelope({{{"op", "setText"},
                          {"id", text[1]},
                          {"from", "code"},
                          {"text", "edited"}}}));
  EXPECT_EQ(saved(doc), "a\n\n```\n\nedited\n\n```\n\nb\n");
}

namespace {

nlohmann::json set_list(const ElementIdentifier paragraph,
                        const nlohmann::json &from,
                        const nlohmann::json &list) {
  return {{"op", "setParagraphList"},
          {"id", paragraph},
          {"from", from},
          {"list", list}};
}

nlohmann::json list_of(const std::string &type, const std::uint32_t level) {
  return {{"type", type}, {"level", level}};
}

} // namespace

TEST(MarkdownEdit, a_paragraph_joins_the_list_before_it_and_leaves_again) {
  const std::string markdown = "- a\n\nb\n\nc\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(envelope(
      {set_list(paragraphs(doc)[1], nullptr, list_of("unordered", 0))}));
  EXPECT_EQ(saved(doc), "- a\n- b\n\nc\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "- a\n\nb\n\nc\n");
}

TEST(MarkdownEdit, a_paragraph_opens_a_list_of_its_own) {
  const Document doc = document("a\n\nb\n");
  EditReplay replay(doc);
  replay.apply(
      envelope({set_list(paragraphs(doc)[1], nullptr, list_of("ordered", 0))}));
  EXPECT_EQ(saved(doc), "a\n\n1. b\n");
}

TEST(MarkdownEdit, an_item_taken_out_leaves_the_rest_counting_on) {
  const Document doc = document("1. a\n2. b\n3. c\n");
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(
      envelope({set_list(paragraphs(doc)[1], list_of("ordered", 0), nullptr)}));
  EXPECT_EQ(saved(doc), "1. a\n\nb\n\n2. c\n");
  std::vector<std::string> markers;
  for (const Element &element : all(doc.root_element())) {
    if (element.type() == ElementType::list_item) {
      markers.push_back(element.as_list_item().marker());
    }
  }
  EXPECT_EQ(markers, (std::vector<std::string>{"1.", "2."}));

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "1. a\n2. b\n3. c\n");
}

TEST(MarkdownEdit, an_item_goes_a_level_down_and_up) {
  const Document doc = document("- a\n- b\n- c\n");
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(envelope({set_list(
      paragraphs(doc)[1], list_of("unordered", 0), list_of("unordered", 1))}));
  EXPECT_EQ(saved(doc), "- a\n  - b\n- c\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "- a\n- b\n- c\n");
}

TEST(MarkdownEdit, an_item_goes_back_into_a_list_of_the_other_kind) {
  const std::string markdown = "1. a\n   - b\n   - c\n2. d\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  nlohmann::json ops = nlohmann::json::array();
  for (const ElementIdentifier id : paragraphs(doc)) {
    ops.push_back(set_list(id, nullptr, list_of("unordered", 0)));
  }
  const nlohmann::json result = replay.apply(envelope(ops));
  EXPECT_EQ(saved(doc), "- a\n- b\n- c\n- d\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), markdown);
}

TEST(MarkdownEdit, a_level_needs_an_item_above) {
  const Document doc = document("- a\n- b\n");
  EditReplay replay(doc);
  EXPECT_THROW(replay.apply(envelope(
                   {set_list(paragraphs(doc)[0], list_of("unordered", 0),
                             list_of("unordered", 1))})),
               UnsupportedOperation);
  EXPECT_EQ(saved(doc), "- a\n- b\n");
}

TEST(MarkdownEdit, a_level_counts_from_the_item_the_list_ends_with) {
  struct Case final {
    std::string markdown;
    /// The paragraphs that go first.
    std::vector<std::size_t> removed;
    std::size_t paragraph{0};
    std::uint32_t level{0};
    /// What is saved, as before the change where it is refused.
    std::optional<std::string> expected;
  };
  for (const auto &[markdown, removed, paragraph, level, expected] :
       std::vector<Case>{
           {"- a\n  - x\n- b\n\np\n", {2}, 3, 2, std::nullopt},
           {"- a\n  - x\n- b\n- c\n", {2}, 3, 2, std::nullopt},
           {"- a\n  - x\n    - y\n  - z\n\np\n", {3}, 4, 3, std::nullopt},
           {"- a\n- b\n- c\n", {1}, 2, 1, std::nullopt},
           {"- a\n  - x\n- b\n\np\n", {}, 3, 1, "- a\n  - x\n- b\n  - p\n"},
           {"- a\n  - x\n\np\n", {}, 2, 2, "- a\n  - x\n    - p\n"}}) {
    const Document doc = document(markdown);
    const std::vector<ElementIdentifier> ids = paragraphs(doc);
    ASSERT_GT(ids.size(), paragraph) << markdown;
    EditReplay replay(doc);
    for (const std::size_t each : removed) {
      replay.apply(envelope({{{"op", "removeElement"}, {"id", ids[each]}}}));
    }
    const std::string before = saved(doc);
    const std::size_t elements = all(doc.root_element()).size();

    const nlohmann::json change = envelope(
        {set_list(ids[paragraph], nullptr, list_of("unordered", level))});
    if (expected.has_value()) {
      replay.apply(change);
      EXPECT_EQ(saved(doc), *expected) << markdown;
      continue;
    }
    EXPECT_THROW(replay.apply(change), UnsupportedOperation) << markdown;
    EXPECT_EQ(saved(doc), before) << markdown;
    EXPECT_EQ(all(doc.root_element()).size(), elements) << markdown;
  }
}

TEST(MarkdownEdit, an_item_left_with_an_empty_quote_saves) {
  const Document doc = document("- a\n  - > b\n- c\n");
  EditReplay replay(doc);
  const nlohmann::json result = replay.apply(
      envelope({{{"op", "removeElement"}, {"id", paragraphs(doc)[1]}}}));
  EXPECT_EQ(paragraphs(document(saved(doc))).size(), 2);

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "- a\n  - > b\n- c\n");
}

TEST(MarkdownEdit, a_list_starts_again_where_it_is_cut) {
  const Document doc = document("1. a\n2. b\n");
  EditReplay replay(doc);
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "setListStart"},
                              {"id", paragraphs(doc)[1]},
                              {"from", nullptr},
                              {"start", 7}}}));
  // markdown would read two lists of one delimiter side by side as one
  EXPECT_EQ(saved(doc), "1. a\n\n7) b\n");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(saved(doc), "1. a\n2. b\n");
}

TEST(MarkdownEdit, white_space_markdown_drops_is_kept) {
  const auto reopened = [](const std::string &markdown, const std::size_t run,
                           const std::string &text) {
    const Document doc = document(markdown);
    doc.element_by_id(runs(doc).at(run)).as_text().set_content(text);
    const Document again = document(saved(doc));
    std::string result;
    for (const ElementIdentifier id : runs(again)) {
      result += again.element_by_id(id).as_text().content() + "|";
    }
    return result;
  };

  EXPECT_EQ(reopened("a\n", 0, "\ta"), "\ta|");
  EXPECT_EQ(reopened("a\n", 0, "    a"), "    a|");
  EXPECT_EQ(reopened("a\n", 0, "\t- a"), "\t- a|");
  EXPECT_EQ(reopened("a\n", 0, "a\tb"), "a\tb|");
  EXPECT_EQ(reopened("- a\n- b\n", 1, "\tb"), "a|\tb|");
  EXPECT_EQ(reopened("a **b** c\n", 1, "\tb"), "a \t|b| c|");
  EXPECT_EQ(reopened("a\\\nb\n", 1, "  b"), "a|  b|");
  EXPECT_EQ(reopened("# a\n", 0, "\ta"), "\ta|");
  EXPECT_EQ(reopened("| a |\n|---|\n| b |\n", 1, "\tb"), "a|\tb|");
  EXPECT_EQ(reopened("x `a` b\n", 2, "\tb"), "x |a|\tb|");
  EXPECT_EQ(reopened("a\n", 0, "www.example.com\tb"), "www.example.com\tb|");
}

TEST(MarkdownEdit, a_list_in_a_table_cell_is_refused) {
  const Document doc = document("| a |\n|---|\n| b |\n");
  EditReplay replay(doc);
  EXPECT_THROW(replay.apply(envelope({set_list(paragraphs(doc)[1], nullptr,
                                               list_of("unordered", 0))})),
               UnsupportedOperation);
}

TEST(MarkdownEdit, lists_brought_together_stay_apart) {
  for (const auto &[markdown, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {"1. a\n\nP\n\n1. b\n", "1. a\n\n1) b\n"},
           {"- a\n\nP\n\n- b\n* c\n", "- a\n\n* b\n\n- c\n"},
           // what the model does not hold parts them still
           {"- a\n\nP\n\n<!-- x -->\n\n- b\n", "- a\n\n<!-- x -->\n\n- b\n"}}) {
    const Document doc = document(markdown);
    EditReplay replay(doc);
    replay.apply(
        envelope({{{"op", "removeElement"}, {"id", paragraphs(doc)[1]}}}));
    EXPECT_EQ(saved(doc), expected) << markdown;
  }
}

TEST(MarkdownEdit, a_paragraph_moved_into_a_list_keeps_what_follows_apart) {
  struct Case final {
    std::string markdown;
    std::size_t paragraph{0};
    std::string expected;
  };
  for (const auto &[markdown, paragraph, expected] : std::vector<Case>{
           // an indented code block would go into the item
           {"# a\n\n    code\n\n# b\n", 0, "- # a\n\n```\ncode\n```\n\n# b\n"},
           // link definitions would go on its paragraph
           {"## a\nb\n\n[1]: https://x.org\n", 1,
            "## a\n\n- b\n\n[1]: https://x.org\n"},
           // a line with nothing but a link's bracket is the paragraph's
           {"a\n\n[\n![b](https://x.org/b.png)\n](https://x.org)\n", 1,
            "a\n\n- [ b ](https://x.org)\n"}}) {
    const Document doc = document(markdown);
    EditReplay replay(doc);
    replay.apply(envelope({set_list(paragraphs(doc)[paragraph], nullptr,
                                    list_of("unordered", 0))}));
    EXPECT_EQ(saved(doc), expected) << markdown;
  }
}

TEST(MarkdownEdit, a_task_taken_out_leaves_its_sublist_without_a_box) {
  const Document doc = document("- [x] a\n  - [x] b\n");
  EditReplay replay(doc);
  replay.apply(envelope(
      {set_list(paragraphs(doc)[0], list_of("unordered", 0), nullptr)}));
  EXPECT_EQ(saved(doc), "a\n\n- - [x] b\n");
}

TEST(MarkdownEdit, a_merge_passes_an_item_a_removal_left_empty) {
  const std::string markdown = "- a\n- b\n- c\n\nafter\n";
  const Document doc = document(markdown);
  EditReplay replay(doc);
  const std::vector<ElementIdentifier> ids = paragraphs(doc);
  const nlohmann::json removed =
      replay.apply(envelope({{{"op", "removeElement"}, {"id", ids[1]}},
                             {{"op", "removeElement"}, {"id", ids[2]}}}));

  const nlohmann::json merged = replay.apply(envelope(
      {{{"op", "mergeParagraph"}, {"paragraph", ids[0]}, {"next", ids[3]}}}));
  EXPECT_EQ(paragraphs(doc).size(), 1);

  replay.apply(envelope(merged.at("inverse")));
  replay.apply(envelope(removed.at("inverse")));
  EXPECT_EQ(paragraphs(doc), ids);
  EXPECT_EQ(saved(doc), markdown);
}

TEST(MarkdownEdit, a_deletion_across_paragraphs_puts_every_run_back) {
  const Document doc = document("a **b** c\n\n**d** e\n");
  const std::vector<ElementIdentifier> run = runs(doc);
  const std::vector<ElementIdentifier> paragraph = paragraphs(doc);
  EditReplay replay(doc);

  replay.apply(envelope({{{"op", "removeElement"}, {"id", run[1]}},
                         {{"op", "removeElement"}, {"id", run[2]}},
                         {{"op", "removeElement"}, {"id", run[3]}},
                         {{"op", "mergeParagraph"},
                          {"paragraph", paragraph[0]},
                          {"next", paragraph[1]}}}));
  replay.apply(envelope({{{"op", "splitParagraph"},
                          {"paragraph", paragraph[0]},
                          {"after", run[0]},
                          {"id", paragraph[1]}},
                         {{"op", "restoreElement"}, {"id", run[3]}},
                         {{"op", "restoreElement"}, {"id", run[2]}},
                         {{"op", "restoreElement"}, {"id", run[1]}}}));

  EXPECT_EQ(saved(doc), "a **b** c\n\n**d** e\n");
}

TEST(MarkdownEdit, unmerge_refuses_a_removed_table) {
  const Document doc = document("first\n\n| a |\n| --- |\n| b |\n");
  const Paragraph first = doc.root_element().first_child().as_paragraph();
  const Element table = first.next_sibling();
  ASSERT_EQ(table.type(), ElementType::table);
  const ElementIdentifier id = table.identifier();
  doc.remove(table);
  const std::string before = saved(doc);
  EXPECT_THROW(std::ignore = doc.unmerge_paragraph(first, {}, id),
               std::invalid_argument);
  EXPECT_EQ(saved(doc), before);
  EXPECT_EQ(doc.restore(id).type(), ElementType::table);
}

TEST(MarkdownEdit, a_styled_run_may_start_and_end_with_line_breaks) {
  for (const auto &[text, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {"x\n", "**x**\n\n"},
           {"\nx", "\n**x**\n"},
           {"x\\\n", "**x\\\\**\n\n"},
           {"a\nb", "**a\nb**\n"}}) {
    const Document doc = document("**a**\n");
    all(doc.root_element()).back().as_text().set_content(text);
    EXPECT_EQ(saved(doc), expected);
  }
}
