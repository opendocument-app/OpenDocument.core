#include <odr/internal/pdf/pdf_page_copier.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_pages.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <odr/logger.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <new>
#include <string>
#include <string_view>

namespace odr::internal::pdf {

namespace {

/// Table 30, without what names other parts of the document. Boxes, resources
/// and rotation come from the page, which may inherit them, and the contents
/// too, without the parts that do not read.
constexpr std::array<std::string_view, 10> page_keys = {
    "ArtBox", "BleedBox", "BoxColorInfo", "Dur",      "Group",
    "Tabs",   "Trans",    "TrimBox",      "UserUnit", "VP"};

/// What an annotation holds of the document, or gets anew.
constexpr std::array<std::string_view, 9> annotation_keys_left_out = {
    "A", "AA", "Dest", "IRT", "P", "PA", "Parent", "Popup", "RT"};

/// 12.5.3
constexpr Integer annotation_read_only = 1 << 6;
constexpr Integer annotation_locked = 1 << 7;
constexpr Integer annotation_locked_contents = 1 << 9;

constexpr int max_nesting = 32;

std::string name_of(const Object &object) {
  return object.is_name() ? object.as_name() : std::string();
}

/// Whether @p object is part of the document rather than of a page.
bool belongs_to_document(const Object &object) {
  if (!object.is_dictionary()) {
    return false;
  }
  const std::string type = name_of(object.as_dictionary().get("Type"));
  return type == "Catalog" || type == "Pages" || type == "Page" ||
         type == "StructTreeRoot" || type == "StructElem";
}

} // namespace

PageCopier::PageCopier(ObjectUpdate &source, const Document &document,
                       ObjectSink &target)
    : m_source{&source}, m_document{&document}, m_target{&target},
      m_destinations{source.parser(), document},
      m_shares{static_cast<ObjectSink *>(&source) == &target} {
  for (const Page *page : document.collect_pages()) {
    m_pages.emplace(page->object_reference,
                    m_shares ? std::optional(page->object_reference)
                             : std::nullopt);
  }
}

ObjectReference PageCopier::add_page(const Page &page) {
  const ObjectReference reference = m_target->mint_object();
  std::optional<ObjectReference> &copied = m_pages[page.object_reference];
  if (!copied.has_value()) {
    copied = reference;
  }
  return reference;
}

void PageCopier::copy_page(const Page &page, const ObjectReference &reference,
                           const ObjectReference &parent,
                           const Integer rotate) {
  // a mark may have been added to it, or taken off
  const Object *written = page.object_reference.id != 0
                              ? m_source->written(page.object_reference)
                              : nullptr;
  const Dictionary &source =
      (written != nullptr ? *written : page.object).as_dictionary();

  Dictionary result;
  for (const auto &[key, value] : source) {
    if (std::ranges::find(page_keys, key) != page_keys.end()) {
      result[key] = convert(value);
    }
  }
  Array contents;
  for (const ObjectReference &part : page.contents_reference) {
    if (Object copied = convert(Object(part)); !copied.is_null()) {
      contents.holder().push_back(std::move(copied));
    }
  }
  if (contents.size() == 1) {
    result["Contents"] = contents[0];
  } else if (!contents.empty()) {
    result["Contents"] = Object(std::move(contents));
  }
  result["Type"] = Object(Name{"Page"});
  result["Parent"] = Object(parent);
  result["MediaBox"] = rectangle(page.media_box);
  result["CropBox"] = rectangle(page.crop_box);
  result["Rotate"] = Object(rotate);
  if (source.has_value("Resources")) {
    result["Resources"] = convert(source.get("Resources"));
  } else {
    result["Resources"] = page.resources != nullptr
                              ? convert(page.resources->object)
                              : Object(Dictionary{});
  }
  if (Array annotations = copy_annotations(source.get("Annots"), reference);
      !annotations.empty()) {
    result["Annots"] = Object(std::move(annotations));
  }
  m_target->set_object(reference, Object(std::move(result)));
  write_queued();
}

Object PageCopier::copy(const Object &object) {
  Object result = convert(object);
  write_queued();
  return result;
}

Object PageCopier::convert(const Object &object) {
  if (object.is_reference()) {
    return convert_reference(object.as_reference());
  }
  if (object.is_array()) {
    Array result;
    for (const Object &entry : object.as_array()) {
      result.holder().push_back(convert(entry));
    }
    return Object(std::move(result));
  }
  if (object.is_dictionary()) {
    return Object(convert(object.as_dictionary()));
  }
  return object;
}

Dictionary PageCopier::convert(const Dictionary &dictionary) {
  Dictionary result;
  for (const auto &[key, value] : dictionary) {
    // an index into the structure tree, which stays behind
    if ((key == "StructParent" || key == "StructParents") &&
        value.is_integer()) {
      continue;
    }
    if (Object converted = convert(value); !converted.is_null()) {
      result[key] = std::move(converted);
    }
  }
  return result;
}

Object PageCopier::convert_reference(const ObjectReference &reference,
                                     const int depth) {
  const auto known = [](const std::optional<ObjectReference> &copied) {
    return copied.has_value() ? Object(*copied) : Object();
  };
  if (const auto it = m_pages.find(reference); it != m_pages.end()) {
    return known(it->second);
  }
  if (const auto it = m_objects.find(reference); it != m_objects.end()) {
    return known(it->second);
  }
  if (m_shares) {
    return Object(reference);
  }
  // left out until it reads, which also ends a chain that leads back here
  m_objects.emplace(reference, std::nullopt);
  try {
    const Object &object = m_source->read(reference);
    if (object.is_reference()) {
      if (depth > max_nesting) {
        return Object();
      }
      const Object target = convert_reference(object.as_reference(), depth + 1);
      m_objects[reference] = target.as_reference_opt();
      return target;
    }
    if (object.is_null() || belongs_to_document(object)) {
      return Object();
    }
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(m_source->parser().logger(),
                "pdf: object " << reference << " is not copied: " << e.what());
    return Object();
  }
  const ObjectReference copied = m_target->mint_object();
  m_objects[reference] = copied;
  m_queue.emplace_back(reference, copied);
  return Object(copied);
}

void PageCopier::write_queued() {
  while (!m_queue.empty()) {
    const auto [reference, copied] = m_queue.back();
    m_queue.pop_back();
    const Object &object = m_source->read(reference);
    std::optional<std::string> stream;
    try {
      stream = m_source->read_stream(reference);
    } catch (const std::bad_alloc &) {
      throw;
    } catch (const std::exception &e) {
      ODR_WARNING(m_source->parser().logger(),
                  "pdf: the stream of object "
                      << reference << " is not copied: " << e.what());
      m_target->set_object(copied, Object());
      continue;
    }
    if (!stream.has_value()) {
      m_target->set_object(copied, convert(object));
      continue;
    }
    Dictionary dictionary = object.as_dictionary();
    dictionary.holder().erase("Length");
    m_target->set_stream_object(copied, convert(dictionary),
                                *std::move(stream));
  }
}

Object PageCopier::resolve(Object object) const {
  try {
    for (int i = 0; i < max_nesting && object.is_reference(); ++i) {
      object = m_source->read(object.as_reference());
    }
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(m_source->parser().logger(),
                "pdf: object " << object.as_reference()
                               << " is left out: " << e.what());
    return Object();
  }
  return object;
}

Array PageCopier::copy_annotations(const Object &annotations,
                                   const ObjectReference &page) {
  const Object entries = resolve(annotations);
  if (!entries.is_array()) {
    return {};
  }

  References copies;
  std::vector<PendingAnnotation> pending;
  std::vector<PendingAnnotation> popups;
  for (const Object &entry : entries.as_array()) {
    try {
      const Object annotation = resolve(entry);
      if (!annotation.is_dictionary()) {
        continue;
      }
      const Dictionary &source = annotation.as_dictionary();
      std::optional<Dictionary> copied = convert_annotation(source);
      if (!copied.has_value()) {
        continue;
      }
      const bool popup = name_of(resolve(source.get("Subtype"))) == "Popup";
      const PendingAnnotation &added =
          (popup ? popups : pending)
              .emplace_back(m_target->mint_object(), source,
                            *std::move(copied));
      if (entry.is_reference()) {
        copies.emplace(entry.as_reference(), added.reference);
      }
    } catch (const std::bad_alloc &) {
      throw;
    } catch (const std::exception &e) {
      ODR_WARNING(m_source->parser().logger(),
                  "pdf: an annotation is not copied: " << e.what());
    }
  }

  const auto relink = [&](PendingAnnotation &annotation,
                          const std::string &key) {
    const Object &target = annotation.source.get(key);
    const auto it = target.is_reference() ? copies.find(target.as_reference())
                                          : copies.end();
    if (it == copies.end()) {
      return false;
    }
    annotation.copied[key] = Object(it->second);
    return true;
  };

  Array result;
  const auto write = [&](PendingAnnotation &annotation) {
    annotation.copied["P"] = Object(page);
    m_target->set_object(annotation.reference,
                         Object(std::move(annotation.copied)));
    result.holder().emplace_back(annotation.reference);
  };
  for (PendingAnnotation &annotation : pending) {
    relink(annotation, "Popup");
    if (relink(annotation, "IRT") && annotation.source.has_value("RT")) {
      annotation.copied["RT"] = convert(annotation.source.get("RT"));
    }
    write(annotation);
  }
  for (PendingAnnotation &popup : popups) {
    if (relink(popup, "Parent")) {
      write(popup);
    }
  }
  return result;
}

std::optional<Dictionary>
PageCopier::convert_annotation(const Dictionary &annotation) {
  const std::string subtype = name_of(resolve(annotation.get("Subtype")));
  if (subtype == "Widget") {
    return convert_field(annotation);
  }
  const Dictionary target = convert_target(annotation);
  if (subtype == "Link" && target.size() == 0) {
    return std::nullopt;
  }
  Dictionary own = annotation;
  for (const std::string_view key : annotation_keys_left_out) {
    own.holder().erase(std::string(key));
  }
  Dictionary result = convert(own);
  for (const auto &[key, value] : target) {
    result[key] = value;
  }
  return result;
}

std::optional<Dictionary>
PageCopier::convert_field(const Dictionary &annotation) {
  const Object appearances = resolve(annotation.get("AP"));
  if (!appearances.is_dictionary() ||
      !appearances.as_dictionary().has_value("N")) {
    return std::nullopt;
  }
  Dictionary normal;
  normal["N"] = convert(appearances.as_dictionary().get("N"));

  Dictionary result;
  result["Type"] = Object(Name{"Annot"});
  result["Subtype"] = Object(Name{"Stamp"});
  result["AP"] = Object(std::move(normal));
  for (const std::string key : {"Rect", "AS", "OC"}) {
    if (annotation.has_value(key)) {
      result[key] = convert(annotation.get(key));
    }
  }
  const Object flags = resolve(annotation.get("F"));
  result["F"] = Object((flags.is_integer() ? flags.as_integer() : Integer{0}) |
                       annotation_read_only | annotation_locked |
                       annotation_locked_contents);
  return result;
}

Dictionary PageCopier::convert_target(const Dictionary &annotation) {
  const auto to_page = [this](const Object &destination) {
    Dictionary result;
    const std::optional<Array> resolved = m_destinations.resolve(destination);
    if (!resolved.has_value()) {
      return result;
    }
    Array copied = convert(Object(*resolved)).as_array();
    if (!copied[0].is_null()) {
      result["Dest"] = Object(std::move(copied));
    }
    return result;
  };

  const Object action = resolve(annotation.get("A"));
  if (!action.is_dictionary()) {
    return annotation.has_value("Dest") ? to_page(annotation.get("Dest"))
                                        : Dictionary{};
  }
  const std::string kind = name_of(resolve(action.as_dictionary().get("S")));
  if (kind == "GoTo") {
    return to_page(action.as_dictionary().get("D"));
  }
  Dictionary result;
  if (kind == "URI" || kind == "GoToR" || kind == "Launch" || kind == "Named") {
    Dictionary own = action.as_dictionary();
    own.holder().erase("Next");
    result["A"] = Object(convert(own));
  }
  return result;
}

Array PageCopier::copied_layers(const Object &object) const {
  std::set<ObjectReference> lists;
  return copied_layers(object, 0, lists);
}

Array PageCopier::copied_layers(const Object &object, const int depth,
                                std::set<ObjectReference> &lists) const {
  Array result;
  if (object.is_reference() && !lists.insert(object.as_reference()).second) {
    return result;
  }
  const Object entries = resolve(object);
  if (!entries.is_array() || depth > max_nesting) {
    return result;
  }
  for (const Object &entry : entries.as_array()) {
    if (entry.is_reference()) {
      const auto it = m_objects.find(entry.as_reference());
      if (const std::optional<ObjectReference> copied =
              it != m_objects.end() ? it->second : std::nullopt;
          copied.has_value()) {
        result.holder().emplace_back(*copied);
        continue;
      }
    }
    const Object value = resolve(entry);
    if (value.is_string()) {
      result.holder().push_back(value); // the label of a list
    } else if (value.is_array()) {
      Array nested = copied_layers(entry, depth + 1, lists);
      if (!nested.empty()) {
        result.holder().emplace_back(std::move(nested));
      }
    }
  }
  if (std::ranges::all_of(result, &Object::is_string)) {
    return {};
  }
  return result;
}

std::optional<Dictionary> PageCopier::layers() {
  const Object &catalog = m_document->catalog->object;
  const Object properties = resolve(
      catalog.is_dictionary() ? catalog.as_dictionary().get("OCProperties")
                              : Object::null());
  if (!properties.is_dictionary()) {
    return std::nullopt;
  }
  Array groups = copied_layers(properties.as_dictionary().get("OCGs"));
  if (groups.empty()) {
    return std::nullopt;
  }

  const Object source = resolve(properties.as_dictionary().get("D"));
  Dictionary config;
  if (source.is_dictionary()) {
    const Dictionary &from = source.as_dictionary();
    for (const std::string key : {"Order", "ON", "OFF", "RBGroups", "Locked"}) {
      if (Array kept = copied_layers(from.get(key)); !kept.empty()) {
        config[key] = Object(std::move(kept));
      }
    }
    for (const std::string key : {"BaseState", "Intent", "ListMode", "Name"}) {
      if (from.has_value(key)) {
        config[key] = copy(from.get(key));
      }
    }
    // 8.11.4.4: which layers follow the zoom, or show on screen or paper only
    Array usages;
    if (const Object applications = resolve(from.get("AS"));
        applications.is_array()) {
      for (const Object &entry : applications.as_array()) {
        const Object application = resolve(entry);
        if (!application.is_dictionary()) {
          continue;
        }
        Dictionary usage = application.as_dictionary();
        Array kept = copied_layers(usage.get("OCGs"));
        if (kept.empty()) {
          continue;
        }
        usage.holder().erase("OCGs");
        usage = copy(Object(std::move(usage))).as_dictionary();
        usage["OCGs"] = Object(std::move(kept));
        usages.holder().emplace_back(std::move(usage));
      }
    }
    if (!usages.empty()) {
      config["AS"] = Object(std::move(usages));
    }
  }

  Dictionary result;
  result["OCGs"] = Object(std::move(groups));
  result["D"] = Object(std::move(config));
  return result;
}

} // namespace odr::internal::pdf
