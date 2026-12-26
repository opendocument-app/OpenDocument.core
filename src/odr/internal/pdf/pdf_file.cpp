#include <odr/internal/pdf/pdf_file.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/pdf/pdf_annotation.hpp>
#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_encryption.hpp>
#include <odr/internal/pdf/pdf_object.hpp>
#include <odr/internal/pdf/pdf_pages.hpp>
#include <odr/internal/pdf/pdf_parsed_file.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr::internal::pdf {

namespace {

/// One `/Info` string entry, resolved and decoded to UTF-8 (`nullopt` when
/// absent, not a string, or empty).
std::optional<std::string> info_string(DocumentParser &parser,
                                       const Dictionary &info,
                                       const std::string &key) {
  if (!info.has_value(key)) {
    return std::nullopt;
  }
  const Object value = parser.resolve_object_copy(info.get(key));
  if (!value.is_string()) {
    return std::nullopt;
  }
  std::string decoded = decode_text_string(value.as_string());
  if (decoded.empty()) {
    return std::nullopt;
  }
  return decoded;
}

/// Document metadata from the trailer: the page count (the root `/Pages
/// /Count`, a single lookup — no tree walk) and the `/Info` document
/// information dictionary (ISO 32000-1 14.3.3). Reads may throw on a malformed
/// file; the caller treats that as "no metadata".
void parse_document_meta(DocumentParser &parser, FileMeta &meta) {
  meta.document_type = DocumentType::text;

  const Dictionary &trailer = parser.trailer();

  if (trailer.has_value("Root")) {
    const Object root = parser.resolve_object_copy(trailer.get("Root"));
    if (root.is_dictionary() && root.as_dictionary().has_value("Pages")) {
      const Object pages =
          parser.resolve_object_copy(root.as_dictionary().get("Pages"));
      if (pages.is_dictionary() && pages.as_dictionary().has_value("Count")) {
        const Object count =
            parser.resolve_object_copy(pages.as_dictionary().get("Count"));
        if (count.is_integer() && count.as_integer() >= 0) {
          meta.entry_count = static_cast<std::uint32_t>(count.as_integer());
        }
      }
    }
  }

  if (trailer.has_value("Info")) {
    const Object info = parser.resolve_object_copy(trailer.get("Info"));
    if (info.is_dictionary()) {
      const Dictionary &d = info.as_dictionary();
      meta.title = info_string(parser, d, "Title");
      meta.author = info_string(parser, d, "Author");
      meta.subject = info_string(parser, d, "Subject");
      meta.keywords = info_string(parser, d, "Keywords");
      meta.creator = info_string(parser, d, "Creator");
      meta.producer = info_string(parser, d, "Producer");
      meta.creation_date = info_string(parser, d, "CreationDate");
      meta.modification_date = info_string(parser, d, "ModDate");
    }
  }
}

/// Fill the document fields of `meta` best-effort (page count + `/Info`) from a
/// readable parser. Never fatal, and all-or-nothing: a malformed structure
/// leaves every document field unset rather than half-filled.
void populate_document_meta(DocumentParser &parser, FileMeta &meta) {
  try {
    FileMeta parsed = meta;
    parse_document_meta(parser, parsed);
    meta = std::move(parsed);
  } catch (...) { // NOLINT(bugprone-empty-catch): metadata is best-effort, a
                  // malformed file simply carries no document metadata.
  }
}

} // namespace

PdfFile::PdfFile(std::shared_ptr<abstract::File> file)
    : m_file{std::move(file)} {
  if (m_file == nullptr) {
    throw std::invalid_argument("pdf: file is null");
  }

  DocumentParser parser(m_file->stream());

  m_file_meta.type = FileType::portable_document_format;
  // Both conditions `IncrementalWriter` refuses on. An `/Encrypt` counts even
  // where the empty password opens it, since the new objects would still have
  // to be encrypted with a key the parser does not keep.
  m_annotatable = !parser.is_encrypted() && !parser.is_recovered();

  m_authenticator = parser.authenticator();
  if (parser.is_encrypted()) {
    // Try the empty user password before metadata parsing; retain its
    // decryptor. Unsupported handlers leave the file encrypted and undecodable.
    const bool unlocked =
        m_authenticator.has_value() && parser.authenticate("");
    if (unlocked) {
      m_decryptor = parser.decryptor();
    }
    m_file_meta.password_encrypted = !unlocked;
    m_encryption_state =
        unlocked ? EncryptionState::not_encrypted : EncryptionState::encrypted;
  }

  // Best-effort document metadata (page count + `/Info`), only when the file is
  // readable.
  if (m_encryption_state != EncryptionState::encrypted) {
    populate_document_meta(parser, m_file_meta);
  }
}

std::shared_ptr<abstract::File> PdfFile::file() const noexcept {
  return m_file;
}

FileMeta PdfFile::file_meta() const { return m_file_meta; }

bool PdfFile::annotatable() const noexcept { return m_annotatable; }

std::optional<PdfPermissions> PdfFile::permissions() const noexcept {
  if (!m_authenticator.has_value()) {
    return std::nullopt;
  }
  // `/P` is a signed 32-bit integer; bit n of the table is `1 << (n - 1)`
  const auto p = static_cast<std::uint32_t>(m_authenticator->permissions());
  const auto bit = [p](const int n) { return (p & (1u << (n - 1))) != 0; };
  // revision 2 defines only bits 3 to 6, which then stand for the rest
  const bool r2 = m_authenticator->revision() == 2;
  return PdfPermissions{.print = bit(3),
                        .modify_contents = bit(4),
                        .copy = bit(5),
                        .modify_annotations = bit(6),
                        .fill_forms = r2 ? bit(6) : bit(9),
                        .copy_for_accessibility = r2 ? bit(5) : bit(10),
                        .assemble = r2 ? bit(4) : bit(11),
                        .print_high_quality = r2 ? bit(3) : bit(12)};
}

bool PdfFile::password_encrypted() const noexcept {
  return m_encryption_state == EncryptionState::encrypted;
}

EncryptionState PdfFile::encryption_state() const noexcept {
  return m_encryption_state;
}

std::shared_ptr<abstract::DecodedFile>
PdfFile::decrypt(const std::string &password) const {
  if (m_encryption_state != EncryptionState::encrypted) {
    throw NotEncryptedError();
  }
  if (!m_authenticator.has_value()) {
    throw std::logic_error("pdf: no authenticator for encrypted file");
  }
  std::optional<Decryptor> decryptor = m_authenticator->authenticate(password);
  if (!decryptor.has_value()) {
    throw WrongPasswordError();
  }

  auto decrypted = std::make_shared<PdfFile>(*this);
  decrypted->m_decryptor = std::move(decryptor);
  decrypted->m_encryption_state = EncryptionState::decrypted;
  decrypted->m_file_meta.password_encrypted = false;

  // The file is readable now, so fill in the best-effort document metadata that
  // construction had to skip while it was locked.
  DocumentParser parser(m_file->stream(), decrypted->m_decryptor);
  populate_document_meta(parser, decrypted->m_file_meta);

  return decrypted;
}

bool PdfFile::is_decodable() const noexcept {
  return m_encryption_state != EncryptionState::encrypted;
}

DocumentParser PdfFile::create_parser(const Logger &logger) const {
  return DocumentParser(m_file->stream(), m_decryptor, logger);
}

std::shared_ptr<ParsedFile> PdfFile::parse(const Logger &logger) const {
  if (!is_decodable()) {
    throw FileEncryptedError();
  }
  auto result = std::make_shared<ParsedFile>();
  result->logger = logger;
  result->parser = std::make_unique<DocumentParser>(create_parser(logger));
  result->document = result->parser->parse_document();
  result->pages = result->document->collect_pages();
  return result;
}

namespace {

/// A required member of `value`, refused rather than defaulted.
const nlohmann::json &at(const nlohmann::json &value, const char *key) {
  const auto it = value.find(key);
  if (it == value.end()) {
    throw std::invalid_argument(std::string("annotation is missing /") + key);
  }
  return *it;
}

std::array<double, 3> read_color(const nlohmann::json &value) {
  if (!value.is_array() || value.size() != 3) {
    throw std::invalid_argument("color is not three components");
  }
  return {value[0].get<double>(), value[1].get<double>(),
          value[2].get<double>()};
}

AnnotationCommon read_common(const nlohmann::json &value) {
  AnnotationCommon result;
  result.color = read_color(at(value, "color"));
  result.opacity = value.value("opacity", 1.0);
  result.author = value.value("author", std::string());
  result.contents = value.value("contents", std::string());
  return result;
}

TextMarkupKind read_markup_kind(const std::string &type) {
  if (type == "highlight") {
    return TextMarkupKind::highlight;
  }
  if (type == "underline") {
    return TextMarkupKind::underline;
  }
  if (type == "strikeOut") {
    return TextMarkupKind::strike_out;
  }
  if (type == "squiggly") {
    return TextMarkupKind::squiggly;
  }
  throw std::invalid_argument("unknown annotation type " + type);
}

TextMarkup read_text_markup(const nlohmann::json &value,
                            const std::string &type) {
  TextMarkup result;
  result.kind = read_markup_kind(type);
  const auto &quads = at(value, "quads");
  if (!quads.is_array()) {
    throw std::invalid_argument("quads must be an array");
  }
  for (const nlohmann::json &quad : quads) {
    if (!quad.is_array() || quad.size() != 8) {
      throw std::invalid_argument("quad is not eight coordinates");
    }
    Quad &out = result.quads.emplace_back();
    for (std::size_t i = 0; i < out.size(); ++i) {
      out[i] = quad[i].get<double>();
    }
  }
  result.common = read_common(value);
  return result;
}

Ink read_ink(const nlohmann::json &value) {
  Ink result;
  const auto &strokes = at(value, "strokes");
  if (!strokes.is_array()) {
    throw std::invalid_argument("strokes must be an array");
  }
  for (const nlohmann::json &stroke : strokes) {
    if (!stroke.is_array() || stroke.empty() || stroke.size() % 2 != 0) {
      throw std::invalid_argument("stroke is not a sequence of x y pairs");
    }
    result.strokes.push_back(stroke.get<std::vector<double>>());
  }
  result.width = value.value("width", 1.0);
  result.stamp = value.value("stamp", false);
  result.common = read_common(value);
  return result;
}

/// The other files a payload takes pages from, each parsed once it is named.
class OpenSources {
public:
  OpenSources(const abstract::PdfSources &files, const Logger &logger)
      : m_files{&files}, m_logger{&logger} {}

  /// The index in `sources` of the file called @p name.
  /// @throws std::invalid_argument for a name that no file has.
  /// @throws FileEncryptedError for a file before its decrypt.
  std::size_t index_of(const std::string &name) {
    if (const auto it = m_indices.find(name); it != m_indices.end()) {
      return it->second;
    }
    const auto file = m_files->find(name);
    if (file == m_files->end()) {
      throw std::invalid_argument("no source is called " + name);
    }
    const ParsedFile &parsed =
        *m_parsed.emplace_back(file->second->parse(*m_logger));
    const std::unique_ptr<ObjectUpdate> &update =
        m_updates.emplace_back(std::make_unique<ObjectUpdate>(*parsed.parser));
    m_sources.push_back(PageSource{update.get(), parsed.document.get()});
    m_indices.emplace(name, m_sources.size() - 1);
    return m_sources.size() - 1;
  }

  [[nodiscard]] std::span<const PageSource> sources() const {
    return m_sources;
  }

private:
  const abstract::PdfSources *m_files{nullptr};
  const Logger *m_logger{nullptr};
  std::map<std::string, std::size_t> m_indices;
  std::vector<std::shared_ptr<ParsedFile>> m_parsed;
  std::vector<std::unique_ptr<ObjectUpdate>> m_updates;
  std::vector<PageSource> m_sources;
};

/// Those of `pages` in @p json, whose files @p sources opens.
std::vector<PageSlot> read_page_slots(const nlohmann::json &json,
                                      OpenSources &sources) {
  const nlohmann::json &value = json.at("pages");
  if (!value.is_array()) {
    throw std::invalid_argument("pages must be an array");
  }
  std::vector<PageSlot> result;
  for (const nlohmann::json &slot : value) {
    PageSlot page_slot;
    if (!slot.value("blank", false)) {
      const auto &page = at(slot, "page");
      if (!page.is_number_integer() || page < 0) {
        throw std::invalid_argument("arranged page is not a valid index");
      }
      page_slot.page = page.get<std::size_t>();
      if (slot.contains("source")) {
        const nlohmann::json &source = slot.at("source");
        if (!source.is_string()) {
          throw std::invalid_argument("arranged source is not a name");
        }
        if (json.at("version") < 3) {
          throw std::invalid_argument(
              "pages of other files are arranged from version 3");
        }
        page_slot.source = sources.index_of(source.get<std::string>());
      }
    }
    const nlohmann::json rotate = slot.value("rotate", nlohmann::json(0));
    if (!rotate.is_number_integer()) {
      throw std::invalid_argument("a page turns by whole degrees");
    }
    page_slot.rotate = rotate.get<Integer>();
    result.push_back(page_slot);
  }
  return result;
}

/// The saved mark of `page` that `value` erases.
ObjectReference read_erased(const nlohmann::json &value, const Page &page) {
  const auto &reference = at(value, "reference");
  if (!reference.is_array() || reference.size() != 2) {
    throw std::invalid_argument("reference is not a number and generation");
  }
  const ObjectReference result{reference[0].get<std::uint32_t>(),
                               reference[1].get<std::uint16_t>()};
  if (std::ranges::none_of(page.annotations, [&](const Annotation *a) {
        return a->object_reference == result && a->mark.has_value();
      })) {
    throw std::invalid_argument("page has no mark " + result.to_string());
  }
  return result;
}

/// @throws std::invalid_argument for a payload this build does not read.
void check_version(const nlohmann::json &json) {
  // the guard against a payload from a frontend this build does not know;
  // version 2 arranges the pages, version 3 those of other files too
  const auto &version = at(json, "version");
  if (!version.is_number_integer() || (version < 1 || version > 3)) {
    throw std::invalid_argument("unsupported annotation format version");
  }
  if (version == 1 && json.contains("pages")) {
    throw std::invalid_argument("pages are arranged from version 2");
  }
}

void write_annotations(ObjectUpdate &update, const nlohmann::json &json,
                       const std::vector<Page *> &pages) {
  const nlohmann::json annotations =
      json.value("annotations", nlohmann::json::array());
  if (!annotations.is_array()) {
    throw std::invalid_argument("annotations must be an array");
  }
  // one page rewrite per page, however many annotations land on it
  struct PageUpdate {
    std::vector<ObjectReference> added;
    std::vector<ObjectReference> erased;
  };
  std::map<std::size_t, PageUpdate> by_page;

  for (const nlohmann::json &value : annotations) {
    const auto &page = at(value, "page");
    if (!page.is_number_integer() || page < 0 || page >= pages.size()) {
      throw std::invalid_argument("annotation page is not a valid index");
    }
    const auto index = page.get<std::size_t>();
    const auto type = at(value, "type").get<std::string>();

    if (type == "erase") {
      by_page[index].erased.push_back(read_erased(value, *pages[index]));
      continue;
    }
    by_page[index].added.push_back(
        type == "ink"
            ? write_ink(update, read_ink(value))
            : write_text_markup(update, read_text_markup(value, type)));
  }

  for (const auto &[index, page_update] : by_page) {
    update_page_annotations(update, *pages[index], page_update.added,
                            page_update.erased);
  }
}

/// Has @p write take the payload apart.
/// @throws std::invalid_argument for one that is malformed.
template <typename Write>
void with_payload(const std::string_view annotations, const Write &write) {
  try {
    const nlohmann::json json = nlohmann::json::parse(annotations);
    check_version(json);
    write(json);
  } catch (const nlohmann::json::exception &e) {
    // nlohmann reports a member of the wrong type in a hierarchy of its own,
    // and that is a malformed payload like any other
    throw std::invalid_argument(std::string("annotations are malformed: ") +
                                e.what());
  }
}

} // namespace

void PdfFile::annotate(const std::string_view annotations,
                       const abstract::PdfSources &sources, std::ostream &out,
                       const Logger &logger) const {
  with_payload(annotations, [&](const nlohmann::json &json) {
    DocumentParser parser = create_parser(logger);
    const std::unique_ptr<Document> document = parser.parse_document();
    IncrementalWriter writer(parser);
    // first, so that a copy of a page has its marks too
    write_annotations(writer, json, document->collect_pages());
    if (json.contains("pages")) {
      OpenSources opened(sources, logger);
      const std::vector<PageSlot> slots = read_page_slots(json, opened);
      arrange_pages(writer, *document, opened.sources(), slots);
    }
    writer.write(out);
  });
}

void PdfFile::export_pages(const std::string_view edits,
                           const abstract::PdfSources &sources,
                           std::ostream &out, const Logger &logger) const {
  if (!is_decodable()) {
    throw FileEncryptedError();
  }
  with_payload(edits, [&](const nlohmann::json &json) {
    DocumentParser parser = create_parser(logger);
    const std::unique_ptr<Document> document = parser.parse_document();
    const std::vector<Page *> pages = document->collect_pages();
    OpenSources opened(sources, logger);
    std::vector<PageSlot> slots;
    if (json.contains("pages")) {
      slots = read_page_slots(json, opened);
    } else {
      for (std::size_t i = 0; i < pages.size(); ++i) {
        slots.push_back(PageSlot{.page = i});
      }
    }
    ObjectUpdate update(parser);
    write_annotations(update, json, pages);
    pdf::export_pages(PageSource{&update, document.get()}, opened.sources(),
                      slots, out);
  });
}

} // namespace odr::internal::pdf
