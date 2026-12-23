#include <odr/document_element.hpp>

#include <odr/internal/markdown/markdown_document.hpp>
#include <odr/internal/markdown/markdown_element_registry.hpp>
#include <odr/internal/util/file_util.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <array>
#include <string>
#include <string_view>

using odr::ElementIdentifier;
using odr::ElementType;
using odr::null_element_id;
using odr::internal::markdown::Document;
using odr::internal::markdown::ElementRegistry;

namespace {

/// The tree as text: what a block written anew has to keep.
std::string dump(const ElementRegistry &registry, const ElementIdentifier id,
                 const std::string &indent = "") {
  const auto &element = registry.element_at(id);
  std::string result = indent + std::to_string(static_cast<int>(element.type));
  result += " t" + std::to_string(registry.element_text_style_index(id));
  result += " p" + std::to_string(registry.element_paragraph_style_index(id));
  switch (element.type) {
  case ElementType::text:
    result += " '" + registry.text_element_at(id).text + "'";
    break;
  case ElementType::link:
    result += " " + registry.link_element_at(id).href;
    break;
  case ElementType::list: {
    const auto &list = registry.list_element_at(id);
    result += " " + std::string(1, list.mark) + std::to_string(list.start) +
              (list.tight ? " tight" : " loose");
  } break;
  case ElementType::list_item: {
    const auto &item = registry.list_item_element_at(id);
    result += " " + item.marker;
    if (item.checked.has_value()) {
      result += *item.checked ? " done" : " open";
    }
  } break;
  case ElementType::table_cell: {
    const auto align = registry.table_cell_element_at(id).horizontal_align;
    result += " a" + std::to_string(align ? static_cast<int>(*align) : -1);
  } break;
  case ElementType::group:
    if (const auto *code = registry.code_block_element(id)) {
      result += " code '" + code->info + "'";
    }
    break;
  default:
    break;
  }
  result += "\n";
  for (ElementIdentifier child = element.first_child_id;
       child != null_element_id;
       child = registry.element_at(child).next_sibling_id) {
    result += dump(registry, child, indent + "  ");
  }
  return result;
}

std::string dump(const Document &document) {
  return dump(document.element_registry(), document.root_element());
}

/// Every block that can be is written anew.
std::string rewritten(const std::string &markdown) {
  Document document(markdown);
  ElementRegistry &registry = document.element_registry();
  for (ElementIdentifier child =
           registry.element_at(document.root_element()).first_child_id;
       child != null_element_id;
       child = registry.element_at(child).next_sibling_id) {
    if (!registry.is_lossy(child)) {
      registry.mark_edited(child);
    }
  }
  return document.text();
}

/// One snippet per spelling the writer has to get right.
constexpr auto corpus = std::to_array<std::string_view>({
    "# Title\n\nSome *emphasis*, **strong**, ***both***, ~~gone~~.\n",
    "Setext\n======\n\nSub\n---\n\ntext\n",
    "Code `a`, ``a ` b``, `` `x` ``, and ` spaced `.\n",
    "[a](http://x.org/a(b)), [b](<a b>), <http://auto.org>\n",
    "[escaped](path\\\\_name) and [entity](path&amp;amp;name)\n",
    "[query](http://x.org/?a=1&b=2) and [number](path&amp;#38;name)\n",
    "\\*a\\* \\_b\\_ \\[x\\] \\<y\\> 1\\. \\# a\\|b &amp;copy; &copy;\n",
    "\\# not a heading\n\n\\- not an item\n\n1\\. not a list\n\n\\> no quote\n",
    "Hard\\\nbreak and soft\nbreak and two  \nspaces\n",
    "- a\n- b\n  - nested\n  - more\n- c\n",
    "* star\n* list\n\n+ plus\n+ list\n",
    "3) three\n4) four\n\n1. one\n\n2. loose\n",
    "- [ ] todo\n- [x] done\n",
    "> quote\n> with *style*\n>\n> > nested\n> - item\n",
    "```python\nprint('x')\n```\n\n~~~\ntilde\n~~~\n\n    indented\n    code\n",
    "````\n```\nfenced fence\n```\n````\n",
    "| a | b | c |\n|:--|:-:|--:|\n| 1 | *2* | 3 \\| 4 |\n",
    "- item\n\n  ```\n  code in item\n  ```\n- next\n",
    "**bold *nested* bold** and *a **b** c*\n",
    "text **  spaced  ** text\n",
    "Line one\r\nline two\r\n\r\n# Heading\r\n",
    "no newline at the end",
    "> ```js\n> let a;\n> ```\n> - x\n>\n>   y\n",
    "1. first\n\n   second paragraph\n\n   - inner\n2. next\n",
    "## Closed ##\n\nsnake_case_word and 2024. year\n",
    "| code |\n|---|\n| `a\\|b` |\n",
    "~one~ and ~~two~~ tildes\n",
    "*a*b and a*b* and **a**b\n",
    "a  \n  b\n",
    "- \n  item after an empty first line\n",
    "***\nafter a rule\n\n- - -\n- item\n",
    "bare https://example.com/a_b, www.example.com and a@example.com\n",
    "| | |\n|---|---|\n| **`x`** | y |\n",
    "```\ncode\n\n\n```\nafter\n",
    "# ends with \\#\n",
    "wow\\![link](x)\n",
    "**a\\\nb** and *c\\\nd*\n",
    "~~~ a`b\ncode\n~~~\n",
    "- [ ] a\n- [ ]\n- [x] c\n",
    "- a\n-\n",
    "- a\n  - b\n  -\n",
    "- a\n+\n+ b\n",
    "1. a\n  -\n",
    "- a\n+\n",
    "1. a\n2)\n",
    "1. a\n2.\n",
    "> a\n>\n> ---\n",
    "> a\n>\n> > \n",
    "> - a\n> -\n",
});

} // namespace

TEST(MarkdownWriter, an_unedited_save_is_the_source) {
  for (const std::string_view snippet : corpus) {
    const std::string markdown(snippet);
    EXPECT_EQ(Document(markdown).text(), markdown);
  }
  const std::string fixture = odr::internal::util::file::read(
      odr::test::TestData::test_file_path("odr-public/md/feature-matrix.md"));
  EXPECT_EQ(Document(fixture).text(), fixture);
}

TEST(MarkdownWriter, a_block_written_anew_reads_back_the_same) {
  for (const std::string_view snippet : corpus) {
    const std::string markdown(snippet);
    const std::string written = rewritten(markdown);
    EXPECT_EQ(dump(Document(written)), dump(Document(markdown)))
        << "source:\n"
        << markdown << "\nwritten:\n"
        << written;
  }
  const std::string fixture = odr::internal::util::file::read(
      odr::test::TestData::test_file_path("odr-public/md/feature-matrix.md"));
  EXPECT_EQ(dump(Document(rewritten(fixture))), dump(Document(fixture)));
}

/// An edit can put any two blocks side by side in an item of a tight list.
TEST(MarkdownWriter, blocks_in_an_item_of_a_tight_list_stay_apart) {
  constexpr auto blocks = std::to_array<std::string_view>({
      "text",
      "# heading",
      "> quote",
      "> # heading",
      "> - item",
      "> | a |\n  > |---|\n  > | b |",
      "> ```\n  > code\n  > ```",
      "```\n  code\n  ```",
      "| a |\n  |---|\n  | b |",
      "- item",
      "- # heading",
      "- > quote",
      "- | a |\n    |---|\n    | b |",
      "1. one",
      "2. two",
  });
  const auto without_spacing = [](std::string tree) {
    for (const std::string_view spacing : {" tight", " loose"}) {
      for (std::size_t at = tree.find(spacing); at != std::string::npos;
           at = tree.find(spacing, at)) {
        tree.erase(at, spacing.size());
      }
    }
    return tree;
  };
  for (const std::string_view first : blocks) {
    for (const std::string_view second : blocks) {
      const std::string markdown =
          "- " + std::string(first) + "\n\n  " + std::string(second) + "\n";
      Document document(markdown);
      ElementRegistry &registry = document.element_registry();
      const std::string tree = without_spacing(dump(document));
      for (ElementIdentifier id = 1; id <= registry.size(); ++id) {
        if (registry.element_at(id).type == ElementType::list) {
          registry.list_element_at(id).tight = true;
        }
      }
      registry.mark_edited(
          registry.element_at(document.root_element()).first_child_id);
      const std::string written = document.text();
      EXPECT_EQ(without_spacing(dump(Document(written))), tree)
          << "source:\n"
          << markdown << "\nwritten:\n"
          << written;
    }
  }
}

TEST(MarkdownWriter, what_ends_a_quote_stays_apart_from_it) {
  Document document("> a\n>\n> ---\n");
  ElementRegistry &registry = document.element_registry();
  registry.mark_edited(
      registry.element_at(document.root_element()).first_child_id);
  EXPECT_EQ(document.text(), "> a\n\n>\n> ---\n");
}

TEST(MarkdownWriter, only_the_edited_block_is_written_anew) {
  const std::string markdown = "Setext\n======\n\n*a*  \nb\n\n_c_\n";
  Document document(markdown);
  ElementRegistry &registry = document.element_registry();
  const ElementIdentifier second =
      registry
          .element_at(
              registry.element_at(document.root_element()).first_child_id)
          .next_sibling_id;
  registry.mark_edited(second);
  EXPECT_EQ(document.text(), "Setext\n======\n\n*a*\\\nb\n\n_c_\n");
}

TEST(MarkdownWriter, what_lies_between_blocks_stays) {
  const std::string markdown = "a\n\n[ref]: http://x\n\n---\n\n<div>\nhtml\n"
                               "</div>\n\nb [ref]\n";
  Document document(markdown);
  ElementRegistry &registry = document.element_registry();
  for (ElementIdentifier child =
           registry.element_at(document.root_element()).first_child_id;
       child != null_element_id;
       child = registry.element_at(child).next_sibling_id) {
    registry.mark_edited(child);
  }
  EXPECT_EQ(document.text(), "a\n\n[ref]: http://x\n\n---\n\n<div>\nhtml\n"
                             "</div>\n\nb [ref](http://x)\n");
}

TEST(MarkdownWriter, a_removed_block_takes_its_text_but_not_what_follows) {
  const std::string markdown = "a\n\nb\n\n[ref]: http://x\n\nc\n";
  Document document(markdown);
  ElementRegistry &registry = document.element_registry();
  const ElementIdentifier first =
      registry.element_at(document.root_element()).first_child_id;
  registry.park(registry.element_at(first).next_sibling_id);
  EXPECT_EQ(document.text(), "a\n\n[ref]: http://x\n\nc\n");
}

TEST(MarkdownWriter, a_new_block_is_set_apart) {
  const std::string markdown = "# a\nb\n";
  Document document(markdown);
  ElementRegistry &registry = document.element_registry();
  const ElementIdentifier heading =
      registry.element_at(document.root_element()).first_child_id;
  const auto [paragraph, element] =
      registry.create_element(ElementType::paragraph);
  const auto [text, text_element, payload] = registry.create_text_element();
  payload.text = "new";
  registry.append_child(paragraph, text);
  registry.insert_sibling_after(heading, paragraph);
  registry.mark_edited(paragraph);
  EXPECT_EQ(document.text(), "# a\n\nnew\n\nb\n");
}

TEST(MarkdownWriter, what_the_model_cannot_hold_is_lossy) {
  for (const std::string markdown :
       {"![image](x.png)\n", "a <b>html</b>\n", "[t](x \"title\")\n",
        "- a\n\n  ---\n", "- <div>\n  x\n  </div>\n", "```\n```\n"}) {
    const Document document(markdown);
    const ElementRegistry &registry = document.element_registry();
    EXPECT_TRUE(registry.is_lossy(
        registry.element_at(document.root_element()).first_child_id))
        << markdown;
  }
}
