#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>

#include <odr/internal/abstract/document.hpp>

#include <type_traits>

namespace odr::internal {

/// Answers the `*_view(id)` and `*_editor(id)` hooks for the views and
/// editors in @p Interfaces, and inherits them: a hook whose interface is in
/// the pack returns `this` for its element type, the rest keep nullptr.
template <typename... Interfaces>
class ElementAdapter : public abstract::ElementView,
                       public abstract::ElementEditor,
                       public Interfaces... {
public:
  [[nodiscard]] bool element_is_unique(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return true;
  }
  [[nodiscard]] bool element_is_self_locatable(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return true;
  }
  [[nodiscard]] bool element_is_editable(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return false;
  }

  [[nodiscard]] const abstract::TextRootView *
  text_root_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TextRootView, ElementType::root>(element_id);
  }
  [[nodiscard]] const abstract::SlideView *
  slide_view(const ElementIdentifier element_id) const override {
    return view_<abstract::SlideView, ElementType::slide>(element_id);
  }
  [[nodiscard]] const abstract::PageView *
  page_view(const ElementIdentifier element_id) const override {
    return view_<abstract::PageView, ElementType::page>(element_id);
  }
  [[nodiscard]] const abstract::SheetView *
  sheet_view(const ElementIdentifier element_id) const override {
    return view_<abstract::SheetView, ElementType::sheet>(element_id);
  }
  [[nodiscard]] const abstract::SheetCellView *
  sheet_cell_view(const ElementIdentifier element_id) const override {
    return view_<abstract::SheetCellView, ElementType::sheet_cell>(element_id);
  }
  [[nodiscard]] const abstract::MasterPageView *
  master_page_view(const ElementIdentifier element_id) const override {
    return view_<abstract::MasterPageView, ElementType::master_page>(
        element_id);
  }
  [[nodiscard]] const abstract::LineBreakView *
  line_break_view(const ElementIdentifier element_id) const override {
    return view_<abstract::LineBreakView, ElementType::line_break>(element_id);
  }
  [[nodiscard]] const abstract::ParagraphView *
  paragraph_view(const ElementIdentifier element_id) const override {
    return view_<abstract::ParagraphView, ElementType::paragraph>(element_id);
  }
  [[nodiscard]] const abstract::SpanView *
  span_view(const ElementIdentifier element_id) const override {
    return view_<abstract::SpanView, ElementType::span>(element_id);
  }
  [[nodiscard]] const abstract::TextView *
  text_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TextView, ElementType::text>(element_id);
  }
  [[nodiscard]] const abstract::LinkView *
  link_view(const ElementIdentifier element_id) const override {
    return view_<abstract::LinkView, ElementType::link>(element_id);
  }
  [[nodiscard]] const abstract::BookmarkView *
  bookmark_view(const ElementIdentifier element_id) const override {
    return view_<abstract::BookmarkView, ElementType::bookmark>(element_id);
  }
  [[nodiscard]] const abstract::AnnotationView *
  annotation_view(const ElementIdentifier element_id) const override {
    return view_<abstract::AnnotationView, ElementType::annotation>(element_id);
  }
  [[nodiscard]] const abstract::ListView *
  list_view(const ElementIdentifier element_id) const override {
    return view_<abstract::ListView, ElementType::list>(element_id);
  }
  [[nodiscard]] const abstract::ListItemView *
  list_item_view(const ElementIdentifier element_id) const override {
    return view_<abstract::ListItemView, ElementType::list_item>(element_id);
  }
  [[nodiscard]] const abstract::TableView *
  table_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TableView, ElementType::table>(element_id);
  }
  [[nodiscard]] const abstract::TableColumnView *
  table_column_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TableColumnView, ElementType::table_column>(
        element_id);
  }
  [[nodiscard]] const abstract::TableRowView *
  table_row_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TableRowView, ElementType::table_row>(element_id);
  }
  [[nodiscard]] const abstract::TableCellView *
  table_cell_view(const ElementIdentifier element_id) const override {
    return view_<abstract::TableCellView, ElementType::table_cell>(element_id);
  }
  [[nodiscard]] const abstract::FrameView *
  frame_view(const ElementIdentifier element_id) const override {
    return view_<abstract::FrameView, ElementType::frame>(element_id);
  }
  [[nodiscard]] const abstract::ImageView *
  image_view(const ElementIdentifier element_id) const override {
    return view_<abstract::ImageView, ElementType::image>(element_id);
  }

  [[nodiscard]] abstract::SheetEditor *
  sheet_editor(const ElementIdentifier element_id) override {
    return editor_<abstract::SheetEditor, ElementType::sheet>(element_id);
  }
  [[nodiscard]] abstract::ParagraphEditor *
  paragraph_editor(const ElementIdentifier element_id) override {
    return editor_<abstract::ParagraphEditor, ElementType::paragraph>(
        element_id);
  }
  [[nodiscard]] abstract::TextEditor *
  text_editor(const ElementIdentifier element_id) override {
    return editor_<abstract::TextEditor, ElementType::text>(element_id);
  }
  [[nodiscard]] abstract::TableEditor *
  table_editor(const ElementIdentifier element_id) override {
    return editor_<abstract::TableEditor, ElementType::table>(element_id);
  }
  [[nodiscard]] abstract::FrameEditor *
  frame_editor(const ElementIdentifier element_id) override {
    return editor_<abstract::FrameEditor, ElementType::frame>(element_id);
  }

private:
  template <typename Editor, ElementType type>
  [[nodiscard]] Editor *editor_(const ElementIdentifier element_id) {
    if constexpr ((std::is_same_v<Editor, Interfaces> || ...)) {
      return element_type(element_id) == type ? this : nullptr;
    } else {
      return nullptr;
    }
  }

  template <typename View, ElementType type>
  [[nodiscard]] const View *view_(const ElementIdentifier element_id) const {
    if constexpr ((std::is_same_v<View, Interfaces> || ...)) {
      return element_type(element_id) == type ? this : nullptr;
    } else {
      return nullptr;
    }
  }
};

/// Navigates the tree of a registry whose `element_at(id)` yields the links.
template <typename Registry, typename... Interfaces>
class RegistryElementAdapter : public ElementAdapter<Interfaces...> {
public:
  explicit RegistryElementAdapter(Registry &registry) : m_registry(&registry) {}

  [[nodiscard]] ElementType
  element_type(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).type;
  }

  [[nodiscard]] ElementIdentifier
  element_parent(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).parent_id;
  }
  [[nodiscard]] ElementIdentifier
  element_first_child(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).first_child_id;
  }
  [[nodiscard]] ElementIdentifier
  element_last_child(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).last_child_id;
  }
  [[nodiscard]] ElementIdentifier
  element_previous_sibling(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).previous_sibling_id;
  }
  [[nodiscard]] ElementIdentifier
  element_next_sibling(const ElementIdentifier element_id) const override {
    return m_registry->element_at(element_id).next_sibling_id;
  }

protected:
  /// Whether a link of its paragraph holds @p element_id.
  [[nodiscard]] bool is_in_link(const ElementIdentifier element_id) const {
    for (ElementIdentifier id = element_id; id != null_element_id;
         id = element_parent(id)) {
      const ElementType type = element_type(id);
      if (type == ElementType::link || type == ElementType::paragraph) {
        return type == ElementType::link;
      }
    }
    return false;
  }

  Registry *m_registry{nullptr};
};

} // namespace odr::internal
