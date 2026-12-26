#include <odr/pdf.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_graphics_state.hpp>
#include <odr/internal/pdf/pdf_object.hpp>
#include <odr/internal/pdf/pdf_page_element.hpp>
#include <odr/internal/pdf/pdf_page_extractor.hpp>
#include <odr/internal/pdf/pdf_pages.hpp>
#include <odr/internal/pdf/pdf_parsed_file.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>
#include <odr/internal/util/hash_util.hpp>
#include <odr/internal/util/math_util.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <ostream>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace odr {

namespace {

namespace pdf = internal::pdf;

using ParsedFilePtr = std::shared_ptr<pdf::ParsedFile>;

PdfMatrix to_matrix(const internal::util::math::Transform2D &transform) {
  return {transform.a, transform.b, transform.c,
          transform.d, transform.e, transform.f};
}

PdfPoint to_point(const std::array<double, 2> &point) {
  return {point[0], point[1]};
}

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

std::vector<PdfContent> to_content(const ParsedFilePtr &file,
                                   std::vector<pdf::PageElement> page);

PdfContent to_content(const ParsedFilePtr &file, pdf::PageElement &&element) {
  return std::visit(
      [&]<typename Item>(Item &&item) -> PdfContent {
        using T = std::decay_t<Item>;
        if constexpr (std::is_same_v<T, pdf::TextElement>) {
          return PdfText(file, std::forward<Item>(item));
        } else if constexpr (std::is_same_v<T, pdf::PathElement>) {
          return PdfPath(item);
        } else if constexpr (std::is_same_v<T, pdf::ImageElement>) {
          return PdfImageDraw(file, std::forward<Item>(item));
        } else if constexpr (std::is_same_v<T, pdf::ShadingElement>) {
          return PdfShadingFill(item);
        } else {
          return PdfGroup(file, item);
        }
      },
      std::move(element));
}

std::vector<PdfContent> to_content(const ParsedFilePtr &file,
                                   std::vector<pdf::PageElement> page) {
  std::vector<PdfContent> result;
  result.reserve(page.size());
  for (pdf::PageElement &element : page) {
    result.push_back(to_content(file, std::move(element)));
  }
  return result;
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

PdfText::PdfText(const std::shared_ptr<internal::pdf::ParsedFile> &file,
                 internal::pdf::TextElement &&text)
    : m_transform{to_matrix(text.transform)}, m_file{file}, m_font{text.font},
      m_size{text.size}, m_text{std::move(text.text)}, m_width{text.width},
      m_rendering_mode{text.rendering_mode},
      m_fill_color{pdf::to_color(text.fill_color)},
      m_stroke_color{pdf::to_color(text.stroke_color)},
      m_fill_alpha{text.fill_alpha}, m_stroke_alpha{text.stroke_alpha} {}

const PdfMatrix &PdfText::transform() const noexcept { return m_transform; }

bool PdfText::has_font() const noexcept { return m_font != nullptr; }

PdfFont PdfText::font() const {
  if (m_font == nullptr) {
    throw ValueNotStated();
  }
  return {m_file, m_font};
}

double PdfText::size() const noexcept { return m_size; }

const std::string &PdfText::text() const noexcept { return m_text; }

double PdfText::width() const noexcept { return m_width; }

PdfTextRenderingMode PdfText::rendering_mode() const noexcept {
  return m_rendering_mode;
}

Color PdfText::fill_color() const noexcept { return m_fill_color; }

Color PdfText::stroke_color() const noexcept { return m_stroke_color; }

double PdfText::fill_alpha() const noexcept { return m_fill_alpha; }

double PdfText::stroke_alpha() const noexcept { return m_stroke_alpha; }

PdfPath::PdfPath(const internal::pdf::PathElement &path)
    : m_fill{path.fill}, m_stroke{path.stroke}, m_even_odd{path.even_odd},
      m_fill_pattern{path.fill_shading != nullptr ||
                     path.fill_pattern != nullptr},
      m_fill_color{pdf::to_color(path.fill_color)},
      m_stroke_color{pdf::to_color(path.stroke_color)},
      m_fill_alpha{path.fill_alpha}, m_stroke_alpha{path.stroke_alpha},
      m_line_width{path.line_width}, m_miter_limit{path.miter_limit},
      m_dash_array{path.dash_array}, m_dash_phase{path.dash_phase} {
  m_subpaths.reserve(path.subpaths.size());
  for (const pdf::Subpath &subpath : path.subpaths) {
    PdfSubpath &result = m_subpaths.emplace_back();
    result.start = to_point(subpath.start);
    result.closed = subpath.closed;
    result.segments.reserve(subpath.segments.size());
    for (const pdf::PathSegment &segment : subpath.segments) {
      result.segments.push_back(
          {.type = segment.kind == pdf::PathSegment::Kind::cubic
                       ? PdfPathSegmentType::cubic
                       : PdfPathSegmentType::line,
           .control1 = to_point(segment.c1),
           .control2 = to_point(segment.c2),
           .end = to_point(segment.end)});
    }
  }
  if (path.line_cap >= 0 && path.line_cap <= 2) {
    m_line_cap = static_cast<PdfLineCap>(path.line_cap);
  }
  if (path.line_join >= 0 && path.line_join <= 2) {
    m_line_join = static_cast<PdfLineJoin>(path.line_join);
  }
}

const std::vector<PdfSubpath> &PdfPath::subpaths() const noexcept {
  return m_subpaths;
}

bool PdfPath::fill() const noexcept { return m_fill; }

bool PdfPath::stroke() const noexcept { return m_stroke; }

bool PdfPath::even_odd() const noexcept { return m_even_odd; }

bool PdfPath::has_fill_pattern() const noexcept { return m_fill_pattern; }

Color PdfPath::fill_color() const noexcept { return m_fill_color; }

Color PdfPath::stroke_color() const noexcept { return m_stroke_color; }

double PdfPath::fill_alpha() const noexcept { return m_fill_alpha; }

double PdfPath::stroke_alpha() const noexcept { return m_stroke_alpha; }

double PdfPath::line_width() const noexcept { return m_line_width; }

PdfLineCap PdfPath::line_cap() const noexcept { return m_line_cap; }

PdfLineJoin PdfPath::line_join() const noexcept { return m_line_join; }

double PdfPath::miter_limit() const noexcept { return m_miter_limit; }

const std::vector<double> &PdfPath::dash_array() const noexcept {
  return m_dash_array;
}

double PdfPath::dash_phase() const noexcept { return m_dash_phase; }

PdfImageDraw::PdfImageDraw(
    const std::shared_ptr<internal::pdf::ParsedFile> &file,
    internal::pdf::ImageElement &&image)
    : m_transform{to_matrix(image.transform)}, m_alpha{image.alpha},
      m_data{std::move(image.data)}, m_mime_type{std::move(image.mime)},
      m_file{file}, m_image{image.source} {}

const PdfMatrix &PdfImageDraw::transform() const noexcept {
  return m_transform;
}

double PdfImageDraw::alpha() const noexcept { return m_alpha; }

const std::string &PdfImageDraw::data() const noexcept { return m_data; }

const std::string &PdfImageDraw::mime_type() const noexcept {
  return m_mime_type;
}

bool PdfImageDraw::has_image() const noexcept { return m_image != nullptr; }

PdfImage PdfImageDraw::image() const {
  if (m_image == nullptr) {
    throw ValueNotStated();
  }
  return {m_file, m_image};
}

PdfShadingFill::PdfShadingFill(const internal::pdf::ShadingElement &shading)
    : m_transform{to_matrix(shading.transform)}, m_alpha{shading.alpha} {}

const PdfMatrix &PdfShadingFill::transform() const noexcept {
  return m_transform;
}

double PdfShadingFill::alpha() const noexcept { return m_alpha; }

PdfGroup::PdfGroup(const std::shared_ptr<internal::pdf::ParsedFile> &file,
                   const internal::pdf::GroupElement &group)
    : m_content{std::make_shared<const std::vector<PdfContent>>(
          group.children == nullptr
              ? std::vector<PdfContent>()
              : to_content(file, group.children->elements))},
      m_alpha{group.alpha} {}

const std::vector<PdfContent> &PdfGroup::content() const noexcept {
  return *m_content;
}

double PdfGroup::alpha() const noexcept { return m_alpha; }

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

std::vector<PdfContent> PdfAnnotation::content() const {
  return to_content(m_file,
                    pdf::extract_annotation(*m_annotation, m_file->logger));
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
    if (!std::ranges::contains(result, handle)) {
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
    if (!std::ranges::contains(result, handle)) {
      result.push_back(std::move(handle));
    }
  }
  return result;
}

std::vector<PdfContent> PdfPage::content() const {
  const pdf::Page &page = *m_file->pages[m_index];
  const std::string content = pdf::read_page_content(*m_file->parser, page);
  if (page.resources == nullptr) {
    return to_content(
        m_file, pdf::extract_page(content, pdf::Resources(), m_file->logger));
  }
  return to_content(
      m_file, pdf::extract_page(content, *page.resources, m_file->logger));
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

PdfPageEdit PdfPageEdit::of(PdfPage page) {
  PdfPageEdit result;
  result.m_page = std::move(page);
  return result;
}

PdfPageEdit PdfPageEdit::blank() { return {}; }

PdfPageEdit PdfPageEdit::rotated(const std::int32_t degrees) const {
  PdfPageEdit result = *this;
  result.m_rotation = (m_rotation + degrees % 360) % 360;
  return result;
}

bool PdfPageEdit::is_blank() const noexcept { return !m_page.has_value(); }

const PdfPage &PdfPageEdit::page() const {
  if (!m_page.has_value()) {
    throw ValueNotStated();
  }
  return *m_page;
}

std::int32_t PdfPageEdit::rotation() const noexcept { return m_rotation; }

} // namespace odr

void odr::write_pdf(const std::span<const PdfPageEdit> pages,
                    std::ostream &out) {
  std::vector<const pdf::ParsedFile *> files;
  std::vector<pdf::PageSlot> slots;
  for (const PdfPageEdit &edit : pages) {
    pdf::PageSlot &slot = slots.emplace_back();
    slot.rotate = edit.rotation();
    if (edit.is_blank()) {
      continue;
    }
    const PdfPage &page = edit.page();
    const auto file = std::ranges::find(files, page.m_file.get());
    const auto index = static_cast<std::size_t>(file - files.begin());
    if (file == files.end()) {
      files.push_back(page.m_file.get());
    }
    slot.page = page.index();
    if (index > 0) {
      slot.source = index - 1;
    }
  }
  if (files.empty()) {
    throw std::invalid_argument("a pdf needs a page that is not blank");
  }

  std::vector<std::unique_ptr<pdf::ObjectUpdate>> updates;
  std::vector<pdf::PageSource> sources;
  for (const pdf::ParsedFile *file : files) {
    const std::unique_ptr<pdf::ObjectUpdate> &update = updates.emplace_back(
        std::make_unique<pdf::ObjectUpdate>(*file->parser));
    sources.push_back(pdf::PageSource{update.get(), file->document.get()});
  }
  pdf::export_pages(sources.front(), std::span(sources).subspan(1), slots, out);
}

std::size_t std::hash<odr::PdfObjectReference>::operator()(
    const odr::PdfObjectReference &k) const noexcept {
  return k.hash();
}
