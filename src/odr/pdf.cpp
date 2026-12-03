#include <odr/pdf.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_graphics_state.hpp>
#include <odr/internal/pdf/pdf_object.hpp>
#include <odr/internal/pdf/pdf_parsed_file.hpp>
#include <odr/internal/util/hash_util.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace odr {

namespace {

namespace pdf = internal::pdf;

using ParsedFilePtr = std::shared_ptr<pdf::ParsedFile>;

/// An object the parse owns, shared with it.
PdfObject owned_object(const ParsedFilePtr &file, const pdf::Object &object) {
  return {file, std::shared_ptr<const pdf::Object>(file, &object), &object};
}

/// A copy of @p object, kept for as long as a handle holds it.
PdfObject copied_object(const ParsedFilePtr &file, pdf::Object object) {
  auto root = std::make_shared<const pdf::Object>(std::move(object));
  const pdf::Object *pointer = root.get();
  return {file, std::move(root), pointer};
}

pdf::Object resolved(pdf::ParsedFile &file, const pdf::Object &object) {
  return file.parser->resolve_object_copy(object);
}

/// An entry of @p element's dictionary, resolved; null where there is none.
pdf::Object entry(pdf::ParsedFile &file, const pdf::Element &element,
                  const std::string &key) {
  const pdf::Dictionary *dictionary = element.object.as_dictionary_ptr();
  if (dictionary == nullptr) {
    return {};
  }
  return resolved(file, dictionary->get(key));
}

} // namespace

std::string PdfObjectReference::to_string() const {
  return fmt::format("{} {} R", id, generation);
}

std::size_t PdfObjectReference::hash() const noexcept {
  std::size_t result = 0;
  internal::util::hash::hash_combine(result, generation, id);
  return result;
}

PdfObject::PdfObject(std::shared_ptr<internal::pdf::ParsedFile> file,
                     std::shared_ptr<const internal::pdf::Object> root,
                     const internal::pdf::Object *object)
    : m_file{std::move(file)}, m_root{std::move(root)}, m_object{object} {}

PdfObjectType PdfObject::type() const noexcept {
  const pdf::Object &object = *m_object;
  if (object.is_bool()) {
    return PdfObjectType::boolean;
  }
  if (object.is_integer()) {
    return PdfObjectType::integer;
  }
  if (object.is<pdf::Real>()) {
    return PdfObjectType::real;
  }
  if (object.is_standard_string() || object.is_hex_string()) {
    return PdfObjectType::string;
  }
  if (object.is_name()) {
    return PdfObjectType::name;
  }
  if (object.is_array()) {
    return PdfObjectType::array;
  }
  if (object.is_dictionary()) {
    return PdfObjectType::dictionary;
  }
  if (object.is_reference()) {
    return PdfObjectType::reference;
  }
  return PdfObjectType::null;
}

bool PdfObject::is_null() const noexcept { return m_object->is_null(); }

bool PdfObject::as_boolean() const {
  if (!m_object->is_bool()) {
    throw ValueNotStated();
  }
  return m_object->as_bool();
}

std::int64_t PdfObject::as_integer() const {
  if (!m_object->is_integer()) {
    throw ValueNotStated();
  }
  return m_object->as_integer();
}

double PdfObject::as_real() const {
  if (!m_object->is_real()) {
    throw ValueNotStated();
  }
  return m_object->as_real();
}

std::string PdfObject::as_string() const {
  if (m_object->is_standard_string()) {
    return m_object->as_standard_string();
  }
  if (m_object->is_hex_string()) {
    return m_object->as_hex_string();
  }
  throw ValueNotStated();
}

std::string PdfObject::as_name() const {
  if (!m_object->is_name()) {
    throw ValueNotStated();
  }
  return m_object->as_name();
}

PdfObjectReference PdfObject::as_reference() const {
  if (!m_object->is_reference()) {
    throw ValueNotStated();
  }
  return m_object->as_reference();
}

std::size_t PdfObject::size() const {
  if (const pdf::Array *array = m_object->as_array_ptr()) {
    return array->size();
  }
  if (const pdf::Dictionary *dictionary = m_object->as_dictionary_ptr()) {
    return dictionary->size();
  }
  throw ValueNotStated();
}

PdfObject PdfObject::at(const std::size_t index) const {
  const pdf::Array *array = m_object->as_array_ptr();
  if (array == nullptr) {
    throw ValueNotStated();
  }
  if (index >= array->size()) {
    throw std::out_of_range("pdf array index out of range");
  }
  return {m_file, m_root, &(*array)[index]};
}

std::vector<std::string> PdfObject::keys() const {
  const pdf::Dictionary *dictionary = m_object->as_dictionary_ptr();
  if (dictionary == nullptr) {
    throw ValueNotStated();
  }
  std::vector<std::string> result;
  result.reserve(dictionary->size());
  for (const auto &[key, value] : *dictionary) {
    result.push_back(key);
  }
  return result;
}

bool PdfObject::has_key(const std::string_view key) const {
  const pdf::Dictionary *dictionary = m_object->as_dictionary_ptr();
  if (dictionary == nullptr) {
    throw ValueNotStated();
  }
  return dictionary->has_key(std::string(key));
}

PdfObject PdfObject::get(const std::string_view key) const {
  const pdf::Dictionary *dictionary = m_object->as_dictionary_ptr();
  if (dictionary == nullptr) {
    throw ValueNotStated();
  }
  return {m_file, m_root, &dictionary->get(std::string(key))};
}

PdfObject PdfObject::resolve() const {
  if (!m_object->is_reference()) {
    return *this;
  }
  return copied_object(m_file, resolved(*m_file, *m_object));
}

PdfFont::PdfFont(std::shared_ptr<internal::pdf::ParsedFile> file,
                 const internal::pdf::Font *font)
    : m_file{std::move(file)}, m_font{font} {}

bool PdfFont::operator==(const PdfFont &rhs) const noexcept {
  return m_file == rhs.m_file && m_font == rhs.m_font;
}

bool PdfFont::has_reference() const noexcept {
  return m_font->object_reference.id != 0;
}

PdfObjectReference PdfFont::reference() const {
  if (!has_reference()) {
    throw ValueNotStated();
  }
  return m_font->object_reference;
}

std::string PdfFont::subtype() const {
  const pdf::Object subtype = entry(*m_file, *m_font, "Subtype");
  return subtype.is_name() ? subtype.as_name() : std::string();
}

bool PdfFont::has_name() const {
  return entry(*m_file, *m_font, "BaseFont").is_name();
}

std::string PdfFont::name() const {
  const pdf::Object name = entry(*m_file, *m_font, "BaseFont");
  if (!name.is_name()) {
    throw ValueNotStated();
  }
  return name.as_name();
}

bool PdfFont::is_embedded() const noexcept {
  return m_font->embedded_font != nullptr || m_font->type3.has_value();
}

PdfObject PdfFont::object() const {
  return owned_object(m_file, m_font->object);
}

PdfImage::PdfImage(std::shared_ptr<internal::pdf::ParsedFile> file,
                   const internal::pdf::XObject *image)
    : m_file{std::move(file)}, m_image{image} {}

bool PdfImage::operator==(const PdfImage &rhs) const noexcept {
  return m_file == rhs.m_file && m_image == rhs.m_image;
}

PdfObjectReference PdfImage::reference() const noexcept {
  return m_image->object_reference;
}

std::int64_t PdfImage::width() const {
  return entry(*m_file, *m_image, "Width").as_integer_opt().value_or(0);
}

std::int64_t PdfImage::height() const {
  return entry(*m_file, *m_image, "Height").as_integer_opt().value_or(0);
}

const std::string &PdfImage::data() const noexcept {
  return m_image->image_data;
}

const std::string &PdfImage::mime_type() const noexcept {
  return m_image->image_mime;
}

PdfObject PdfImage::object() const {
  return owned_object(m_file, m_image->object);
}

PdfAnnotation::PdfAnnotation(std::shared_ptr<internal::pdf::ParsedFile> file,
                             const internal::pdf::Annotation *annotation)
    : m_file{std::move(file)}, m_annotation{annotation} {}

bool PdfAnnotation::operator==(const PdfAnnotation &rhs) const noexcept {
  return m_file == rhs.m_file && m_annotation == rhs.m_annotation;
}

bool PdfAnnotation::has_reference() const noexcept {
  return m_annotation->object_reference.id != 0;
}

PdfObjectReference PdfAnnotation::reference() const {
  if (!has_reference()) {
    throw ValueNotStated();
  }
  return m_annotation->object_reference;
}

std::string PdfAnnotation::subtype() const {
  const pdf::Object subtype = entry(*m_file, *m_annotation, "Subtype");
  return subtype.is_name() ? subtype.as_name() : std::string();
}

bool PdfAnnotation::has_rect() const {
  return pdf::read_rect(*m_file->parser, entry(*m_file, *m_annotation, "Rect"))
      .has_value();
}

PdfRect PdfAnnotation::rect() const {
  const std::optional<PdfRect> rect =
      pdf::read_rect(*m_file->parser, entry(*m_file, *m_annotation, "Rect"));
  if (!rect.has_value()) {
    throw ValueNotStated();
  }
  return *rect;
}

bool PdfAnnotation::has_contents() const {
  const pdf::Object contents = entry(*m_file, *m_annotation, "Contents");
  return contents.is_standard_string() || contents.is_hex_string();
}

std::string PdfAnnotation::contents() const {
  const pdf::Object contents = entry(*m_file, *m_annotation, "Contents");
  if (!contents.is_standard_string() && !contents.is_hex_string()) {
    throw ValueNotStated();
  }
  return pdf::decode_text_string(contents.as_string());
}

namespace {

/// `/C` (ISO 32000-1 Table 164): 0 components transparent, 1 grey, 3 RGB,
/// 4 CMYK.
std::optional<Color> annotation_color(pdf::ParsedFile &file,
                                      const pdf::Annotation &annotation) {
  const pdf::Object color = entry(file, annotation, "C");
  if (!color.is_array()) {
    return std::nullopt;
  }
  std::vector<double> components;
  for (const pdf::Object &component : color.as_array()) {
    const std::optional<double> value = resolved(file, component).as_real_opt();
    if (!value.has_value()) {
      return std::nullopt;
    }
    components.push_back(*value);
  }
  pdf::GraphicsState::Color result;
  switch (components.size()) {
  case 1:
    result.space = pdf::ColorSpace::device_grey;
    result.grey = components[0];
    break;
  case 3:
    result.space = pdf::ColorSpace::device_rgb;
    std::ranges::copy(components, result.rgb.begin());
    break;
  case 4:
    result.space = pdf::ColorSpace::device_cmyk;
    std::ranges::copy(components, result.cmyk.begin());
    break;
  default:
    return std::nullopt;
  }
  return pdf::to_color(result);
}

} // namespace

bool PdfAnnotation::has_color() const {
  return annotation_color(*m_file, *m_annotation).has_value();
}

Color PdfAnnotation::color() const {
  const std::optional<Color> color = annotation_color(*m_file, *m_annotation);
  if (!color.has_value()) {
    throw ValueNotStated();
  }
  return *color;
}

PdfObject PdfAnnotation::object() const {
  return owned_object(m_file, m_annotation->object);
}

PdfPage::PdfPage(std::shared_ptr<internal::pdf::ParsedFile> file,
                 const std::size_t index)
    : m_file{std::move(file)}, m_index{index} {}

bool PdfPage::operator==(const PdfPage &rhs) const noexcept {
  return m_file == rhs.m_file && m_index == rhs.m_index;
}

std::size_t PdfPage::index() const noexcept { return m_index; }

PdfObjectReference PdfPage::reference() const noexcept {
  return m_file->pages[m_index]->object_reference;
}

PdfRect PdfPage::media_box() const noexcept {
  return m_file->pages[m_index]->media_box;
}

PdfRect PdfPage::crop_box() const noexcept {
  return m_file->pages[m_index]->crop_box;
}

std::int32_t PdfPage::rotation() const noexcept {
  return static_cast<std::int32_t>(m_file->pages[m_index]->rotate);
}

std::vector<PdfAnnotation> PdfPage::annotations() const {
  std::vector<PdfAnnotation> result;
  for (const pdf::Annotation *annotation :
       m_file->pages[m_index]->annotations) {
    result.emplace_back(m_file, annotation);
  }
  return result;
}

namespace {

/// The entries of @p table, by name.
template <typename T>
std::vector<std::pair<std::string, T *>>
by_name(const std::unordered_map<std::string, T *> &table) {
  std::vector<std::pair<std::string, T *>> result(table.begin(), table.end());
  std::ranges::sort(result, {}, &std::pair<std::string, T *>::first);
  return result;
}

} // namespace

std::vector<PdfFont> PdfPage::fonts() const {
  const pdf::Resources *resources = m_file->pages[m_index]->resources;
  std::vector<PdfFont> result;
  if (resources == nullptr) {
    return result;
  }
  for (const auto &[name, font] : by_name(resources->font)) {
    if (font == nullptr) {
      continue;
    }
    PdfFont handle(m_file, font);
    if (std::ranges::find(result, handle) == result.end()) {
      result.push_back(std::move(handle));
    }
  }
  return result;
}

std::vector<PdfImage> PdfPage::images() const {
  const pdf::Resources *resources = m_file->pages[m_index]->resources;
  std::vector<PdfImage> result;
  if (resources == nullptr) {
    return result;
  }
  for (const auto &[name, x_object] : by_name(resources->x_object)) {
    if (x_object == nullptr ||
        x_object->subtype != pdf::XObject::Subtype::image) {
      continue;
    }
    PdfImage handle(m_file, x_object);
    if (std::ranges::find(result, handle) == result.end()) {
      result.push_back(std::move(handle));
    }
  }
  return result;
}

PdfObject PdfPage::object() const {
  return owned_object(m_file, m_file->pages[m_index]->object);
}

PdfDocument::PdfDocument(std::shared_ptr<internal::pdf::ParsedFile> file)
    : m_file{std::move(file)} {}

std::size_t PdfDocument::page_count() const noexcept {
  return m_file->pages.size();
}

PdfPage PdfDocument::page(const std::size_t index) const {
  if (index >= m_file->pages.size()) {
    throw std::out_of_range("pdf page index out of range");
  }
  return {m_file, index};
}

std::vector<PdfPage> PdfDocument::pages() const {
  std::vector<PdfPage> result;
  result.reserve(m_file->pages.size());
  for (std::size_t i = 0; i < m_file->pages.size(); ++i) {
    result.emplace_back(m_file, i);
  }
  return result;
}

PdfObject PdfDocument::trailer() const {
  return copied_object(m_file, pdf::Object(m_file->parser->trailer()));
}

PdfObject PdfDocument::catalog() const {
  return owned_object(m_file, m_file->document->catalog->object);
}

PdfObject PdfDocument::object(const PdfObjectReference reference) const {
  return copied_object(m_file, resolved(*m_file, pdf::Object(reference)));
}

} // namespace odr

std::size_t std::hash<odr::PdfObjectReference>::operator()(
    const odr::PdfObjectReference &k) const noexcept {
  return k.hash();
}
