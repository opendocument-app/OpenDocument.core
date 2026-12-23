#include <odr/internal/markdown/markdown_document.hpp>

#include <odr/style.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/list_numbering.hpp>
#include <odr/internal/markdown/markdown_parser.hpp>
#include <odr/internal/markdown/markdown_tree_edit.hpp>
#include <odr/internal/markdown/markdown_writer.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <ostream>
#include <ranges>
#include <stdexcept>
#include <string>
#include <vector>

namespace odr::internal::markdown {

namespace {
EngineAdapters create_adapters(ElementRegistry &registry,
                               const StyleRegistry &style_registry);
}

Document::Document(const std::string_view text)
    : internal::Document(FileType::markdown, DocumentType::text, nullptr),
      m_source{text} {
  m_root_element = parse_tree(m_element_registry, m_style_registry, m_source);

  set_adapters_(create_adapters(m_element_registry, m_style_registry));
}

bool Document::is_editable() const noexcept { return true; }

bool Document::is_savable(const bool encrypted) const noexcept {
  return !encrypted;
}

void Document::save(std::ostream &out) const { out << text(); }

std::string Document::text() const {
  return write(m_element_registry, m_style_registry, m_root_element, m_source);
}

const StyleRegistry &Document::style_registry() const {
  return m_style_registry;
}

namespace {

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::TextRootView, abstract::LineBreakView,
    abstract::ParagraphView, abstract::SpanView, abstract::TextView,
    abstract::LinkView, abstract::ListView, abstract::ListItemView,
    abstract::TableView, abstract::TableColumnView, abstract::TableRowView,
    abstract::TableCellView, abstract::ParagraphEditor, abstract::TextEditor>;

class ElementAdapter final : public AdapterBase {
public:
  ElementAdapter(ElementRegistry &registry, const StyleRegistry &style_registry)
      : AdapterBase(registry), m_style_registry(&style_registry) {}

  /// What the model cannot hold whole stays as the source has it.
  [[nodiscard]] bool
  element_is_editable(const ElementIdentifier element_id) const override {
    const ElementIdentifier block_id = m_registry->top_level_block(element_id);
    return block_id == null_element_id || !m_registry->is_lossy(block_id);
  }

  void element_remove(const ElementIdentifier element_id) override {
    editor_().remove(element_id);
  }
  ElementIdentifier
  element_restore(const ElementIdentifier element_id) override {
    return editor_().restore(element_id);
  }

  ElementIdentifier element_append_text(const ElementIdentifier element_id,
                                        const std::string &text) override {
    const ElementIdentifier text_id = new_text_(text);
    m_registry->append_child(element_id, text_id);
    m_registry->mark_edited(element_id);
    return text_id;
  }
  ElementIdentifier
  element_append_line_break(const ElementIdentifier element_id) override {
    const ElementIdentifier break_id =
        std::get<0>(m_registry->create_element(ElementType::line_break));
    m_registry->append_child(element_id, break_id);
    m_registry->mark_edited(element_id);
    return break_id;
  }

  /// The new paragraph opens an item of its own, as in odf.
  ElementIdentifier paragraph_split(const ElementIdentifier element_id,
                                    const ElementIdentifier after_id) override {
    const TreeEditor editor = editor_();
    const ElementIdentifier next_id = editor.split(element_id, after_id);
    if (const ElementIdentifier item_id = element_parent(element_id);
        element_type(item_id) == ElementType::list_item) {
      static_cast<void>(editor.split(item_id, element_id));
      editor.renumber(item_id);
    }
    return next_id;
  }
  void paragraph_merge_next(const ElementIdentifier element_id) override {
    const TreeEditor editor = editor_();
    const ElementIdentifier next_id = editor.next_across_lists(element_id);
    if (next_id == null_element_id ||
        element_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("no paragraph follows the one to merge into");
    }
    editor.merge(element_id, next_id);
  }
  void paragraph_unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) override {
    editor_().unmerge(element_id, after_id, next_id);
  }
  ElementIdentifier
  paragraph_insert_after(const ElementIdentifier element_id) override {
    return editor_().insert_sibling_after(element_id);
  }

  void text_set_content(const ElementIdentifier element_id,
                        const std::string &text) override {
    m_registry->text_element_at(element_id).text = text;
    m_registry->mark_edited(element_id);
  }
  ElementIdentifier text_insert(const ElementIdentifier element_id,
                                const Placement where,
                                const std::string &text) override {
    return insert_beside_(element_id, where, new_text_(text));
  }
  ElementIdentifier text_insert_line_break(const ElementIdentifier element_id,
                                           const Placement where) override {
    return insert_beside_(
        element_id, where,
        std::get<0>(m_registry->create_element(ElementType::line_break)));
  }

  /// Bold, italic and strikethrough, each a span, as markdown has them; the
  /// run leaves the spans it was in and gets a span for each it keeps.
  void text_set_style(const ElementIdentifier element_id,
                      const TextStyle &style) override {
    if (style.font_name || style.font_size || style.font_underline ||
        style.font_shadow || style.font_color || style.background_color ||
        style.font_position || in_code_block_(element_id)) {
      throw UnsupportedOperation();
    }
    std::vector<std::uint32_t> kept;
    const std::uint32_t monospace = m_style_registry->monospace_style();
    const auto wanted = [&](const std::uint32_t index,
                            const std::optional<bool> stated) {
      bool on = false;
      for (ElementIdentifier at_id = element_parent(element_id);
           element_type(at_id) == ElementType::span ||
           element_type(at_id) == ElementType::link;
           at_id = element_parent(at_id)) {
        on = on || (element_type(at_id) == ElementType::span &&
                    m_registry->element_text_style_index(at_id) == index);
      }
      if (stated.value_or(on)) {
        kept.push_back(index);
      }
    };
    wanted(m_style_registry->strong_style(),
           style.font_weight.transform([](const FontWeight weight) {
             return weight == FontWeight::bold;
           }));
    wanted(m_style_registry->emphasis_style(),
           style.font_style.transform([](const FontStyle slant) {
             return slant == FontStyle::italic;
           }));
    wanted(m_style_registry->strikethrough_style(), style.font_line_through);
    wanted(monospace, std::nullopt);

    const ElementIdentifier top_id = editor_().isolate(element_id);
    // the spans that now hold the run alone go, and the links stay
    std::vector<ElementIdentifier> wrappers;
    for (ElementIdentifier at_id = element_id; at_id != top_id;) {
      at_id = element_parent(at_id);
      wrappers.push_back(at_id);
    }
    for (const ElementIdentifier span_id : wrappers) {
      if (element_type(span_id) != ElementType::span) {
        continue;
      }
      const ElementIdentifier child_id = element_first_child(span_id);
      m_registry->unlink_child(child_id);
      m_registry->insert_sibling_before(span_id, child_id);
      m_registry->unlink_child(span_id);
      m_registry->invalidate(span_id);
    }
    ElementIdentifier wrapped_id = element_id;
    for (const std::uint32_t index : kept | std::views::reverse) {
      const ElementIdentifier span_id =
          std::get<0>(m_registry->create_element(ElementType::span));
      m_registry->set_element_text_style_index(span_id, index);
      m_registry->insert_sibling_before(wrapped_id, span_id);
      m_registry->unlink_child(wrapped_id);
      m_registry->append_child(span_id, wrapped_id);
      wrapped_id = span_id;
    }
    m_registry->mark_edited(element_id);
  }

  /// Markdown is flow content: it has no page, and the viewport is the width.
  /// The margin is ours, so that a paged view does not put the text on the
  /// edge of the page.
  [[nodiscard]] PageLayout
  text_root_page_layout(const ElementIdentifier element_id) const override {
    (void)element_id;
    PageLayout result;
    result.margin = DirectionalStyle<Measure>(Measure(2, DynamicUnit("em")));
    return result;
  }
  [[nodiscard]] ElementIdentifier text_root_first_master_page(
      const ElementIdentifier element_id) const override {
    (void)element_id;
    return null_element_id;
  }

  [[nodiscard]] TextStyle
  line_break_style(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {};
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return m_style_registry->paragraph_style(
        m_registry->element_paragraph_style_index(element_id));
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return stored_text_style(element_id);
  }

  [[nodiscard]] TextStyle
  span_style(const ElementIdentifier element_id) const override {
    return stored_text_style(element_id);
  }

  [[nodiscard]] std::string
  text_content(const ElementIdentifier element_id) const override {
    return m_registry->text_element_at(element_id).text;
  }
  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    // The enclosing span or paragraph carries the character style.
    (void)element_id;
    return {};
  }

  [[nodiscard]] std::string
  link_href(const ElementIdentifier element_id) const override {
    return m_registry->link_element_at(element_id).href;
  }

  [[nodiscard]] ListType
  list_type(const ElementIdentifier element_id) const override {
    return m_registry->list_element_at(element_id).type;
  }
  /// One style per kind and marker, as markdown tells its lists apart.
  [[nodiscard]] std::optional<ListDefinition>
  list_definition(const ElementIdentifier element_id) const override {
    const ElementRegistry::List &list = m_registry->list_element_at(element_id);
    std::vector<ListLevel> levels;
    levels.reserve(9);
    for (std::uint32_t level = 0; level < 9; ++level) {
      levels.push_back(level_of_(list.type, list.mark, level));
    }
    return ListDefinition(
        std::string(list.type == ListType::ordered ? "ordered" : "bullet") +
            list.mark,
        std::move(levels));
  }

  [[nodiscard]] TextStyle
  list_item_style(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {};
  }
  [[nodiscard]] std::string
  list_item_marker(const ElementIdentifier element_id) const override {
    return m_registry->list_item_element_at(element_id).marker;
  }
  [[nodiscard]] std::optional<std::uint32_t>
  list_item_number(const ElementIdentifier element_id) const override {
    return m_registry->list_item_element_at(element_id).number;
  }
  /// Each list counts on its own from its start; a task keeps its box.
  [[nodiscard]] std::optional<ListCount>
  list_item_count(const ElementIdentifier element_id) const override {
    if (m_registry->list_item_element_at(element_id).checked.has_value()) {
      return std::nullopt;
    }
    const ElementIdentifier list_id = element_parent(element_id);
    const ElementRegistry::List &list = m_registry->list_element_at(list_id);
    std::vector<ElementIdentifier> outer;
    for (ElementIdentifier at_id = element_parent(list_id);
         element_type(at_id) == ElementType::list_item;
         at_id = element_parent(element_parent(at_id))) {
      outer.insert(outer.begin(), element_parent(at_id));
    }
    std::vector<ListLevel> above;
    for (const ElementIdentifier outer_id : outer) {
      const ElementRegistry::List &at = m_registry->list_element_at(outer_id);
      above.push_back(level_of_(at.type, at.mark,
                                static_cast<std::uint32_t>(above.size())));
    }
    const auto level = static_cast<std::uint32_t>(above.size());
    ListCount result(
        "list" + std::to_string(list_id), level,
        level_of_(list.type, list.mark, level).with_start(list.start),
        std::move(above));
    return element_first_child(list_id) == element_id ? result.with_restart()
                                                      : result;
  }

  [[nodiscard]] std::optional<ParagraphList>
  paragraph_list(const ElementIdentifier element_id) const override {
    return markdown::paragraph_list(*m_registry, element_id);
  }
  void paragraph_set_list(const ElementIdentifier element_id,
                          const std::optional<ParagraphList> &list) override {
    if (list.has_value() && list->has_indent()) {
      throw UnsupportedOperation();
    }
    editor_().set_list(element_id, list);
  }
  [[nodiscard]] std::optional<std::uint32_t>
  paragraph_list_start(const ElementIdentifier element_id) const override {
    return markdown::list_start(*m_registry, element_id);
  }
  void
  paragraph_set_list_start(const ElementIdentifier element_id,
                           const std::optional<std::uint32_t> start) override {
    editor_().set_list_start(element_id, start);
  }

  [[nodiscard]] TableDimensions
  table_dimensions(const ElementIdentifier element_id) const override {
    return m_registry->table_element_at(element_id).dimensions;
  }
  [[nodiscard]] ElementIdentifier
  table_first_column(const ElementIdentifier element_id) const override {
    return m_registry->table_element_at(element_id).first_column_id;
  }
  /// The rows are the table's children; the columns hang off a chain of their
  /// own, as they do in odf.
  [[nodiscard]] ElementIdentifier
  table_first_row(const ElementIdentifier element_id) const override {
    return element_first_child(element_id);
  }
  [[nodiscard]] TableStyle
  table_style(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {};
  }

  [[nodiscard]] TableColumnStyle
  table_column_style(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {};
  }

  [[nodiscard]] TableRowStyle
  table_row_style(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {};
  }

  /// A markdown table is a grid of single cells: no merging, no formulas.
  [[nodiscard]] bool
  table_cell_is_covered(const ElementIdentifier element_id) const override {
    (void)element_id;
    return false;
  }
  [[nodiscard]] TableDimensions
  table_cell_span(const ElementIdentifier element_id) const override {
    (void)element_id;
    return {1, 1};
  }
  [[nodiscard]] ValueType
  table_cell_value_type(const ElementIdentifier element_id) const override {
    (void)element_id;
    return ValueType::string;
  }
  [[nodiscard]] TableCellStyle
  table_cell_style(const ElementIdentifier element_id) const override {
    TableCellStyle result;
    result.horizontal_align =
        m_registry->table_cell_element_at(element_id).horizontal_align;
    return result;
  }

private:
  const StyleRegistry *m_style_registry{nullptr};

  [[nodiscard]] TreeEditor editor_() { return TreeEditor(*m_registry); }

  /// How markdown marks a list of @p type and @p mark at @p level.
  [[nodiscard]] static ListLevel level_of_(const ListType type, const char mark,
                                           const std::uint32_t level) {
    if (type == ListType::unordered) {
      return {ListNumberFormat::bullet, "•", 1};
    }
    return {ListNumberFormat::decimal,
            std::string{ListLevel::level_placeholder,
                        static_cast<char>(level + 1), mark},
            1};
  }

  [[nodiscard]] ElementIdentifier new_text_(const std::string &text) const {
    const auto [text_id, element, payload] = m_registry->create_text_element();
    payload.text = text;
    return text_id;
  }

  ElementIdentifier insert_beside_(const ElementIdentifier element_id,
                                   const Placement where,
                                   const ElementIdentifier new_id) const {
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, new_id);
    } else {
      m_registry->insert_sibling_before(element_id, new_id);
    }
    m_registry->mark_edited(element_id);
    return new_id;
  }

  /// A code block holds text as it is, with no style in it.
  [[nodiscard]] bool in_code_block_(const ElementIdentifier element_id) const {
    for (ElementIdentifier at_id = element_id; at_id != null_element_id;
         at_id = element_parent(at_id)) {
      if (m_registry->code_block_element(at_id) != nullptr) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] TextStyle
  stored_text_style(const ElementIdentifier element_id) const {
    return m_style_registry->text_style(
        m_registry->element_text_style_index(element_id));
  }
};

EngineAdapters create_adapters(ElementRegistry &registry,
                               const StyleRegistry &style_registry) {
  auto adapter = std::make_unique<ElementAdapter>(registry, style_registry);
  ElementAdapter *raw = adapter.get();
  return {.element = std::move(adapter), .element_editor = raw};
}

} // namespace

} // namespace odr::internal::markdown
