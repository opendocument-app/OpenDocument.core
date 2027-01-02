#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>

#include <odr/internal/common/style.hpp>

#include <any>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <pugixml.hpp>

namespace odr {
struct PageLayout;
struct GraphicStyle;
struct ParagraphStyle;
struct TableCellStyle;
struct TableColumnStyle;
struct TableRowStyle;
struct TableStyle;
struct TextStyle;
} // namespace odr

namespace odr::internal::odf {
class Document;
class StyleRegistry;

/// LibreOffice's `XFillColorItem` default, where no color is stated.
Color default_fill_color();

class Style final {
public:
  Style();
  Style(const StyleRegistry *registry, std::string family, pugi::xml_node node);
  /// `parent`/`family` are the already resolved bases to copy from; neither is
  /// retained.
  Style(const StyleRegistry *registry, std::string name, pugi::xml_node node,
        const Style *parent, const Style *family);

  [[nodiscard]] std::string name() const;

  [[nodiscard]] const ResolvedStyle &resolved() const;

private:
  std::string m_name;
  pugi::xml_node m_node;

  ResolvedStyle m_resolved;

  void resolve_style_(const StyleRegistry *registry);

  static void resolve_text_style_(const StyleRegistry *registry,
                                  pugi::xml_node node, TextStyle &result);
  static void resolve_paragraph_style_(pugi::xml_node node,
                                       ParagraphStyle &result);
  static void resolve_table_style_(pugi::xml_node node, TableStyle &result);
  static void resolve_table_column_style_(pugi::xml_node node,
                                          TableColumnStyle &result);
  static void resolve_table_row_style_(pugi::xml_node node,
                                       TableRowStyle &result);
  static void resolve_table_cell_style_(pugi::xml_node node,
                                        TableCellStyle &result);
  static void resolve_graphic_style_(const StyleRegistry *registry,
                                     pugi::xml_node node, GraphicStyle &result);
};

/// The `draw:fill` of @p drawing_page_properties: `solid` where it states only
/// a `draw:fill-color`, `none` where it states neither.
[[nodiscard]] std::string_view
drawing_page_fill_kind(pugi::xml_node drawing_page_properties);

class StyleRegistry final {
public:
  StyleRegistry();
  /// @p gradient_angles_in_tenths says whether a unitless gradient angle
  /// counts tenths of a degree.
  StyleRegistry(Document &document, pugi::xml_node content_root,
                pugi::xml_node styles_root, bool gradient_angles_in_tenths);

  [[nodiscard]] Style *style(const char *name) const;
  /// The data style (`number:number-style` and its kin) named @p name, null
  /// where there is none.
  [[nodiscard]] pugi::xml_node data_style_node(std::string_view name) const;
  /// Resolves a cell data style through its parents and the default
  /// `table-cell` style; null if absent.
  [[nodiscard]] pugi::xml_node cell_data_style(const char *style_name) const;
  /// The `style:default-style` of @p family, null where there is none.
  [[nodiscard]] pugi::xml_node
  default_style_node(const std::string &family) const;

  /// Falls back to the bases of @p style, then to the `graphic` default style.
  [[nodiscard]] pugi::xml_attribute graphic_attribute(pugi::xml_node style,
                                                      const char *name) const;
  [[nodiscard]] pugi::xml_attribute graphic_attribute(const char *style_name,
                                                      const char *name) const;

  [[nodiscard]] PageLayout page_layout(const std::string &name) const;

  [[nodiscard]] pugi::xml_node font_face_node(const std::string &name) const;

  [[nodiscard]] pugi::xml_node list_style_node(const std::string &name) const;
  /// The document's `text:outline-style`, which numbers its headings.
  [[nodiscard]] pugi::xml_node outline_style_node() const;

  /// The `draw:gradient` named @p name, null where there is none.
  [[nodiscard]] pugi::xml_node gradient_node(const std::string &name) const;
  /// The `draw:hatch` named @p name, null where there is none.
  [[nodiscard]] pugi::xml_node hatch_node(const std::string &name) const;
  /// The `draw:fill-image` named @p name, null where there is none.
  [[nodiscard]] pugi::xml_node fill_image_node(const std::string &name) const;
  /// The `style:drawing-page-properties` of the style named @p style_name,
  /// null where there is none.
  [[nodiscard]] pugi::xml_node
  drawing_page_properties(const char *style_name) const;
  /// The color, gradient or hatch that @p drawing_page_properties fill with.
  /// A bitmap is left to the caller, which can open its file.
  [[nodiscard]] GraphicStyle
  drawing_page_fill(pugi::xml_node drawing_page_properties) const;
  /// Whether a unitless gradient angle counts tenths of a degree.
  [[nodiscard]] bool gradient_angles_in_tenths() const {
    return m_gradient_angles_in_tenths;
  }

  [[nodiscard]] ElementIdentifier master_page(const std::string &name) const;
  [[nodiscard]] ElementIdentifier first_master_page() const;
  /// Every master page's element by its name.
  [[nodiscard]] const std::unordered_map<std::string, ElementIdentifier> &
  master_pages() const;
  /// The master page a style or one of its bases names (20.283); null if none.
  /// An empty name defers to the base, or opens none with @p empty_opens_none,
  /// as LibreOffice reads a paragraph style.
  [[nodiscard]] ElementIdentifier
  master_page_of_style(const char *style_name,
                       bool empty_opens_none = false) const;

  /// A text style under @p automatic_styles carrying @p style, under a fresh
  /// name it answers: a copy of the automatic style @p base_name names, a
  /// child of a named one, the delta alone where it is null. With @p in_link
  /// an automatic colour is none, so the link's shows.
  std::string create_text_style(pugi::xml_node automatic_styles,
                                const char *base_name, const TextStyle &style,
                                bool in_link);
  /// A table-cell style carrying @p cell and @p text, made as a text style is.
  /// Two calls with one base and one delta answer one style.
  std::string create_cell_style(pugi::xml_node automatic_styles,
                                const char *base_name,
                                const TableCellStyle &cell,
                                const TextStyle &text);
  /// A paragraph style carrying the `text_align`, `margin.left` and
  /// `text_indent` of @p style.
  std::string create_paragraph_style(pugi::xml_node automatic_styles,
                                     const char *base_name,
                                     const ParagraphStyle &style);
  /// The paragraph style @p base_name without the left and the first-line
  /// indent an automatic one states, as @p left and @p first_line ask;
  /// @p base_name where it states none.
  std::string create_unindented_style(pugi::xml_node automatic_styles,
                                      const std::string &base_name, bool left,
                                      bool first_line);

  /// The text style of the paragraph style @p name without what it states
  /// itself where it is automatic.
  [[nodiscard]] TextStyle shared_text_style(const std::string &name) const;
  /// The text formatting the automatic style @p name states itself, by
  /// attribute.
  [[nodiscard]] std::vector<std::pair<const char *, std::string>>
  own_text_formatting(const std::string &name) const;
  /// The automatic paragraph style @p base_name without its text formatting.
  std::string create_textless_style(pugi::xml_node automatic_styles,
                                    const std::string &base_name);

  /// A graphic style under @p automatic_styles for a text box: no stroke, no
  /// fill, growing with its text. Made once per @p automatic_styles.
  std::string create_text_box_style(pugi::xml_node automatic_styles);
  /// A graphic style under @p automatic_styles for a pen stroke: @p width wide
  /// in @p color with round ends, no fill, and in a text over it, placed from
  /// the text area of its paragraph. Made once per @p automatic_styles.
  std::string create_stroke_style(pugi::xml_node automatic_styles,
                                  const Color &color, const Measure &width,
                                  bool in_text = false);
  /// A style of @p family under @p automatic_styles named `<stem><n>`, whose
  /// @p properties element carries @p attributes. Made once per
  /// @p automatic_styles, family and attributes.
  std::string create_fixed_style(
      pugi::xml_node automatic_styles, const char *stem, const char *family,
      const char *properties,
      std::span<const std::pair<const char *, std::string>> attributes);
  /// A new list style under @p automatic_styles of @p type: bullets `•`,
  /// `◦`, `▪` or numbers `1.`, `a.`, `i.` by level. One per list, so that a
  /// change to one list's labels leaves the others. Its levels are moved in by
  /// @p indent.
  std::string default_list_style(pugi::xml_node automatic_styles, ListType type,
                                 const std::optional<Measure> &indent);
  /// What `default_list_style` moved the levels of @p name in by; none for any
  /// other list style.
  [[nodiscard]] std::optional<Measure>
  list_indent(const std::string &name) const;

private:
  /// by automatic styles and a key of family and attributes
  std::map<std::pair<pugi::xml_node, std::string>, std::string> m_fixed_styles;
  /// Where the search for a free `T<n>` name starts.
  std::uint32_t m_next_text_style{1};
  std::uint32_t m_next_cell_style{1};
  std::uint32_t m_next_paragraph_style{1};
  std::unordered_map<std::string, std::string> m_created_cell_styles;
  std::unordered_map<std::string, std::string> m_created_paragraph_styles;

  std::unordered_map<std::string, pugi::xml_node> m_index_font_face;
  std::unordered_map<std::string, pugi::xml_node> m_index_default_style;
  std::unordered_map<std::string, pugi::xml_node> m_index_style;
  std::unordered_map<std::string, pugi::xml_node> m_index_data_style;
  std::unordered_map<std::string, pugi::xml_node> m_index_list_style;
  std::unordered_map<std::string, pugi::xml_node> m_index_outline_style;
  std::unordered_map<std::string, pugi::xml_node> m_index_page_layout;
  /// Ordered, as its order numbers the elements, which two platforms that edit
  /// one document have to agree on.
  std::map<std::string, pugi::xml_node> m_index_master_page;
  std::unordered_map<std::string, pugi::xml_node> m_index_gradient;
  std::unordered_map<std::string, pugi::xml_node> m_index_hatch;
  std::unordered_map<std::string, pugi::xml_node> m_index_fill_image;
  bool m_gradient_angles_in_tenths{false};
  std::optional<std::string> m_first_master_page;

  std::unordered_map<std::string, std::unique_ptr<Style>> m_default_styles;
  std::unordered_map<std::string, std::unique_ptr<Style>> m_styles;

  std::unordered_map<std::string, ElementIdentifier> m_master_page_elements;
  ElementIdentifier m_first_master_page_element{};

  void generate_indices_(pugi::xml_node content_root,
                         pugi::xml_node styles_root);
  void generate_indices_(pugi::xml_node node);

  void generate_styles_();
  Style *generate_default_style_(const std::string &name, pugi::xml_node node);
  Style *generate_style_(const std::string &name, pugi::xml_node node);

  void generate_master_pages_(Document &);

  /// A fresh `<prefix><n>` style: a copy of the automatic style @p base_name,
  /// or a child of the named one.
  pugi::xml_node create_style_(pugi::xml_node automatic_styles,
                               const std::string &base_name, const char *family,
                               const char *prefix, std::uint32_t &next);
};

/// The `office:automatic-styles` of the file @p node sits in, made where there
/// is none.
pugi::xml_node automatic_styles_of(pugi::xml_node node);

} // namespace odr::internal::odf
