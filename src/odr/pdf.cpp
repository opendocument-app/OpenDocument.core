#include <odr/pdf.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_graphics_state.hpp>
#include <odr/internal/pdf/pdf_object.hpp>
#include <odr/internal/pdf/pdf_page_element.hpp>
#include <odr/internal/pdf/pdf_page_extractor.hpp>
#include <odr/internal/pdf/pdf_parsed_file.hpp>
#include <odr/internal/util/color_util.hpp>
#include <odr/internal/util/hash_util.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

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

PdfDocument::PdfDocument(std::shared_ptr<internal::pdf::ParsedFile> file)
    : m_file{std::move(file)} {}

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
