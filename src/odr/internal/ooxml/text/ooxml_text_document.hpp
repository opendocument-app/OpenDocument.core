#pragma once

#include <odr/style.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/common/document.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/text/ooxml_text_element_registry.hpp>
#include <odr/internal/ooxml/text/ooxml_text_list.hpp>
#include <odr/internal/ooxml/text/ooxml_text_style.hpp>

#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::ooxml::text {

class Document final : public internal::Document {
public:
  /// The one master page of the document and what it shows; all null where
  /// the document has no header and no footer.
  struct MasterPage final {
    ElementIdentifier id{null_element_id};
    ElementIdentifier header{null_element_id};
    ElementIdentifier footer{null_element_id};
    ElementIdentifier first_header{null_element_id};
    ElementIdentifier first_footer{null_element_id};
  };

  Document(std::shared_ptr<abstract::ReadableFilesystem> files,
           EncryptionState encryption_state,
           std::shared_ptr<zip::util::Archive> archive = nullptr);

  ElementRegistry &element_registry();
  StyleRegistry &style_registry();

  [[nodiscard]] const ElementRegistry &element_registry() const;
  [[nodiscard]] const StyleRegistry &style_registry() const;
  /// The path of the part that holds @p node.
  [[nodiscard]] const AbsPath &part_path(pugi::xml_node node) const;
  /// The relationships of the part that holds @p node.
  [[nodiscard]] const Relations &part_relations(pugi::xml_node node) const;
  /// Whether @p node is of a header or footer, which `save` does not write.
  [[nodiscard]] bool is_marginal(pugi::xml_node node) const;
  [[nodiscard]] const PageLayout &page_layout() const;
  [[nodiscard]] const MasterPage &master_page() const;
  [[nodiscard]] const NumberingRegistry &numbering_registry() const;
  /// The `w:numId` of a new numbering of @p type: bullets `•`, `◦`, `▪` or
  /// numbers `1.`, `a.`, `i.` by level, with the numbering part where there is
  /// none. One per list, so that a change to one list's labels leaves the
  /// others. Its levels are moved in by @p indent.
  std::string default_numbering(ListType type,
                                const std::optional<Measure> &indent);
  /// What `default_numbering` moved the levels of @p num_id in by; none for
  /// any other numbering.
  [[nodiscard]] std::optional<Measure>
  list_indent(const std::string &num_id) const;
  /// A new `w:numId`, numbered as @p num_id but with its first level starting
  /// at @p start.
  std::string restart_numbering(const std::string &num_id, std::uint32_t start);
  /// Marks @p level of the abstract numbering of @p num_id with @p label, in
  /// every `w:numId` of it.
  void set_numbering_label(const std::string &num_id, std::uint32_t level,
                           const ListLabel &label);
  /// The relationship id of a new media part holding @p image.
  std::string add_media(const abstract::NewImage &image);
  /// The `w:id` of a new `w:comment` holding @p annotation, with the comments
  /// part where there is none.
  std::string add_comment(const abstract::NewAnnotation &annotation);

  [[nodiscard]] bool is_editable() const noexcept override;
  [[nodiscard]] bool is_savable(bool encrypted) const noexcept override;
  /// The `w:embedRegular` and its kin of each font of `word/fontTable.xml`.
  [[nodiscard]] std::vector<abstract::EmbeddedFont>
  embedded_fonts() const override;

  void save(std::ostream &out) const override;
  void save(std::ostream &out, const char *password) const override;

private:
  /// A header or footer part.
  struct MarginalPart final {
    AbsPath path;
    pugi::xml_document xml;
    Relations relations;
  };

  /// Reads the headers and footers @p section refers to.
  void load_master_page_(pugi::xml_node section);
  /// Null where @p reference leads to no part that reads.
  ElementIdentifier load_marginal_(pugi::xml_node reference);
  [[nodiscard]] const MarginalPart *marginal_part_(pugi::xml_node node) const;

  void write_package_(std::ostream &out) const;

  pugi::xml_document m_document_xml;
  pugi::xml_document m_styles_xml;
  pugi::xml_document m_numbering_xml;
  pugi::xml_document m_comments_xml;
  AbsPath m_comments_path{"/word/comments.xml"};

  Relations m_document_relations;

  std::deque<MarginalPart> m_marginal_parts;

  PageLayout m_page_layout;
  MasterPage m_master_page;

  ElementRegistry m_element_registry;
  StyleRegistry m_style_registry;
  NumberingRegistry m_numbering_registry;
  bool m_numbering_changed{false};

  struct Relationship final {
    std::string id;
    std::string type;
    std::string target;
  };
  /// what `save` adds to the relationships of `document.xml`
  std::vector<Relationship> m_new_relationships;
  /// by extension, what `save` adds to the content types as `Default`
  std::map<std::string, std::string> m_new_defaults;
};

} // namespace odr::internal::ooxml::text
