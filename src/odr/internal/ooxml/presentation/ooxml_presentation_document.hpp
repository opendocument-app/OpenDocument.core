#pragma once

#include <odr/style.hpp>

#include <odr/internal/common/document.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/presentation/ooxml_presentation_element_registry.hpp>
#include <odr/internal/ooxml/presentation/ooxml_presentation_style.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::ooxml::presentation {

class Document final : public internal::Document {
public:
  Document(std::shared_ptr<abstract::ReadableFilesystem> files,
           EncryptionState encryption_state,
           std::shared_ptr<zip::util::Archive> archive = nullptr);

  [[nodiscard]] bool is_editable() const noexcept override;
  [[nodiscard]] bool is_savable(bool encrypted) const noexcept override;
  /// The faces of each `p:embeddedFont` of the presentation.
  [[nodiscard]] std::vector<abstract::EmbeddedFont>
  embedded_fonts() const override;

  void save(std::ostream &out) const override;
  void save(std::ostream &out, const char *password) const override;

  [[nodiscard]] const ElementRegistry &element_registry() const;

  /// A slide outside the root per layout of every master, in
  /// `p:sldLayoutIdLst` order, as @ref insert_slide makes it.
  [[nodiscard]] std::vector<ElementIdentifier> slide_layouts() const;
  /// The index in @ref slide_layouts of a title over a content.
  [[nodiscard]] std::optional<std::uint32_t> usual_slide_layout() const;
  /// A text box outside the root as @ref insert_text_box makes it.
  [[nodiscard]] ElementIdentifier text_box_layout() const;
  /// A copy of the @p layout -th of @ref slide_layouts at @p index: a new part
  /// with its relationships and content type, and an entry in `p:sldIdLst`.
  ElementIdentifier insert_slide(std::uint32_t index, std::uint32_t layout);
  /// Takes the slide @p slide_id out of `p:sldIdLst` and the registry, for
  /// @ref restore_slide. Everything else that names it stays as written;
  /// `save` leaves out its custom-show and section entries, incoming links
  /// and outline entries, relationship, content type, part and notes slide
  /// while it is gone.
  void remove_slide(ElementIdentifier slide_id);
  /// Puts back the slide @ref remove_slide took, where the registry relinks
  /// it; false for an element it did not take.
  bool restore_slide(ElementIdentifier slide_id);
  /// Puts the slide @p slide_id at @p index among the slides, counted after
  /// the move, into the section of the slide it then follows.
  void move_slide(ElementIdentifier slide_id, std::uint32_t index);
  /// A `p:sp` text box with one empty paragraph, last on the slide
  /// @p slide_id.
  ElementIdentifier insert_text_box(ElementIdentifier slide_id,
                                    const Measure &x, const Measure &y,
                                    const Measure &width,
                                    const Measure &height);
  /// A `p:pic` of @p image at @p x and @p y, last on the slide @p slide_id,
  /// with a media part, its relationship and its content type.
  ElementIdentifier insert_image(ElementIdentifier slide_id, const Measure &x,
                                 const Measure &y,
                                 const abstract::NewImage &image);
  /// A `p:sp` drawing @p stroke, last on the slide @p slide_id.
  ElementIdentifier insert_stroke(ElementIdentifier slide_id,
                                  const abstract::NewStroke &stroke);
  /// The layout, master and theme of the slide @p element_id, or null where
  /// it relates no layout.
  [[nodiscard]] const LayoutStyle *
  slide_style(ElementIdentifier element_id) const;
  /// The part the relationship @p id of the slide holding @p node leads to;
  /// none where @p node is on no slide or the slide has no such
  /// relationship.
  [[nodiscard]] std::optional<AbsPath>
  slide_related_part(pugi::xml_node node, const std::string &id) const;
  /// `p:defaultTextStyle`, the list style every shape starts from.
  [[nodiscard]] pugi::xml_node default_text_style() const;
  /// The shared slide layout, plus the ground this slide states or inherits.
  [[nodiscard]] PageLayout
  slide_page_layout(ElementIdentifier element_id) const;

private:
  void write_package_(std::ostream &out) const;

  pugi::xml_document m_document_xml;
  /// the relationships of `presentation.xml`
  Relations m_relations;
  /// `presentation.xml` changed, so `save` writes it from its dom
  bool m_presentation_changed{false};
  /// the other parts an edit changed or made, which `save` writes
  std::map<AbsPath, pugi::xml_document> m_written_parts;
  /// by the `r:id` the slide-id list names, which is how a slide is reached
  std::unordered_map<std::string, pugi::xml_document> m_slides_xml;
  /// the other way round, which is what `save` walks
  std::map<AbsPath, std::string> m_slide_ids_by_path;
  PageLayout m_slide_layout;
  /// declared before `m_slide_styles`, which points into it
  LayoutStyles m_layout_styles;
  /// what `slide_layouts` and `text_box_layout` hold, outside the package
  std::vector<std::unique_ptr<pugi::xml_document>> m_layouts_xml;
  std::vector<std::pair<ElementIdentifier, AbsPath>> m_slide_layouts;
  std::optional<std::uint32_t> m_usual_slide_layout;
  ElementIdentifier m_text_box_layout{null_element_id};
  std::unordered_map<ElementIdentifier, const LayoutStyle *> m_slide_styles;
  std::unordered_map<ElementIdentifier, Color> m_slide_backgrounds;

  ElementRegistry m_element_registry;

  void load_slide_styles_(const std::vector<AbsPath> &slides);
  void load_slide_layouts_();
  /// The part at @p path from the package, parsed once and written by `save`;
  /// null where the package has none.
  pugi::xml_node written_part_(const AbsPath &path);
  /// The part of the slide holding @p node; none for a node on no slide.
  [[nodiscard]] std::optional<AbsPath> slide_path_(pugi::xml_node node) const;
  /// The `p:spTree` of the slide @p slide_id, and the next free shape id on
  /// it ([ECMA-376] 19.3.1.12).
  [[nodiscard]] std::pair<pugi::xml_node, std::uint32_t>
  shape_tree_(ElementIdentifier slide_id) const;
  /// The `r:id` the slide-id list names the slide @p slide_id by.
  [[nodiscard]] std::string
  slide_relationship_id_(ElementIdentifier slide_id) const;
  /// What @ref remove_slide took out of `p:sldIdLst`, in the order it did.
  struct RemovedSlide final {
    ElementIdentifier slide{null_element_id};
    std::string relationship_id;
    /// The `id` the sections name it by.
    std::string number;
    AbsPath path;
    std::optional<AbsPath> notes;
    pugi::xml_node entry;
  };
  std::vector<RemovedSlide> m_removed_slides;

  /// The parts a save writes otherwise while slides are removed: copies,
  /// by path, of those it changed, and the parts it leaves out.
  struct WithoutRemoved final {
    std::map<AbsPath, pugi::xml_document> copies;
    std::vector<AbsPath> left_out;
  };
  [[nodiscard]] WithoutRemoved without_removed_slides_() const;
  /// A copy in @p parts of the part at @p path, from its dom where the
  /// document holds one, else from the package; null where there is none.
  pugi::xml_node copy_part_(const AbsPath &path, WithoutRemoved &parts) const;
  /// Cuts the links and outline entries that lead to @p slide or @p notes
  /// out of copies in @p parts.
  void cut_slide_references_(const AbsPath &slide,
                             const std::optional<AbsPath> &notes,
                             WithoutRemoved &parts) const;
};

} // namespace odr::internal::ooxml::presentation
