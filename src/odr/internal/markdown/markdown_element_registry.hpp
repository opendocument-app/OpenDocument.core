#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/common/element_registry.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_set>

namespace odr::internal::markdown {

class ElementRegistry final
    : public internal::ElementRegistry<ElementNode<ElementIdentifier>> {
public:
  struct Text final {
    std::string text;
  };

  struct Link final {
    std::string href;
  };

  /// How the source spells the list, so that one written anew keeps it.
  struct List final {
    ListType type{ListType::unordered};
    /// `-`, `*` or `+` for a bullet list; `.` or `)` after a number.
    char mark{'-'};
    std::uint32_t start{1};
    bool tight{true};
  };

  struct ListItem final {
    std::string marker;
    std::optional<std::uint32_t> number;
    /// Whether a task item is ticked; none for an item that is no task.
    std::optional<bool> checked;
  };

  /// The group a code block's lines are paragraphs of.
  struct CodeBlock final {
    std::string info;
  };

  /// Where a top-level block is in the source: from the start of a line to
  /// past the end of one.
  struct Source final {
    std::size_t begin{0};
    std::size_t end{0};
  };

  /// The columns hang off the table on a chain of their own, as they do in
  /// odf: the rows are the table's children, and one sibling chain cannot
  /// carry both.
  struct Table final {
    TableDimensions dimensions;
    ElementIdentifier first_column_id{null_element_id};
    ElementIdentifier last_column_id{null_element_id};
  };

  struct TableCell final {
    std::optional<HorizontalAlign> horizontal_align;
  };

  std::tuple<ElementIdentifier, Element &> create_element(ElementType type);
  std::tuple<ElementIdentifier, Element &, Text &> create_text_element();
  std::tuple<ElementIdentifier, Element &, Link &> create_link_element();
  std::tuple<ElementIdentifier, Element &, List &> create_list_element();
  std::tuple<ElementIdentifier, Element &, ListItem &>
  create_list_item_element();
  std::tuple<ElementIdentifier, Element &, Table &> create_table_element();
  std::tuple<ElementIdentifier, Element &, TableCell &>
  create_table_cell_element();
  std::tuple<ElementIdentifier, Element &, CodeBlock &>
  create_code_block_element();

  [[nodiscard]] auto &text_element_at(this auto &self,
                                      const ElementIdentifier id) {
    return self.m_texts.at(id);
  }
  [[nodiscard]] auto &table_element_at(this auto &self,
                                       const ElementIdentifier id) {
    return self.m_tables.at(id);
  }

  [[nodiscard]] const Link &link_element_at(const ElementIdentifier id) const {
    return m_links.at(id);
  }
  [[nodiscard]] auto &list_element_at(this auto &self,
                                      const ElementIdentifier id) {
    return self.m_lists.at(id);
  }
  [[nodiscard]] auto &list_item_element_at(this auto &self,
                                           const ElementIdentifier id) {
    return self.m_list_items.at(id);
  }
  /// Null for a group that is no code block, such as a quote.
  [[nodiscard]] const CodeBlock *
  code_block_element(const ElementIdentifier id) const {
    return m_code_blocks.find(id);
  }
  [[nodiscard]] const TableCell &
  table_cell_element_at(const ElementIdentifier id) const {
    return m_table_cells.at(id);
  }

  void append_column(ElementIdentifier table_id, ElementIdentifier column_id);

  /// Character style of an element, as an index into the document's
  /// `StyleRegistry` (0 is the default style).
  void set_element_text_style_index(ElementIdentifier id, std::uint32_t index);
  [[nodiscard]] std::uint32_t
  element_text_style_index(ElementIdentifier id) const;

  /// Paragraph style of an element, indexed the same way.
  void set_element_paragraph_style_index(ElementIdentifier id,
                                         std::uint32_t index);
  [[nodiscard]] std::uint32_t
  element_paragraph_style_index(ElementIdentifier id) const;

  /// The child of the root @p id is or is in; null for the root itself.
  [[nodiscard]] ElementIdentifier top_level_block(ElementIdentifier id) const;

  void set_source(ElementIdentifier id, Source source);
  /// Null for a block the source does not have, or has no text in.
  [[nodiscard]] const Source *source(ElementIdentifier id) const;

  /// A block whose source holds what the model does not, such as an image,
  /// so writing it anew would lose it.
  void set_lossy(ElementIdentifier id);
  [[nodiscard]] bool is_lossy(ElementIdentifier id) const;

  /// Marks the top-level block @p id is in for writing anew on save.
  void mark_edited(ElementIdentifier id);
  [[nodiscard]] bool is_edited(ElementIdentifier id) const;

private:
  SideTable<Text> m_texts;
  SideTable<Link> m_links;
  SideTable<List> m_lists;
  SideTable<ListItem> m_list_items;
  SideTable<Table> m_tables;
  SideTable<TableCell> m_table_cells;
  SideTable<CodeBlock> m_code_blocks;
  SideTable<Source> m_sources;
  std::unordered_set<ElementIdentifier> m_lossy;
  std::unordered_set<ElementIdentifier> m_edited;
  SideTable<std::uint32_t> m_text_style_indices;
  SideTable<std::uint32_t> m_paragraph_style_indices;
};

} // namespace odr::internal::markdown
