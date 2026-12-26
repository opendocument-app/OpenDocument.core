#include <odr/internal/pdf/pdf_pages.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_page_copier.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace odr::internal::pdf {

namespace {

Integer turned(const Integer rotate, const Integer by) {
  return ((rotate % 360 + by % 360) % 360 + 360) % 360;
}

/// The size and rotation a blank page copies.
struct Shape {
  PdfRect box;
  Integer rotate{0};
};

Shape shape_of(const Page &page, const PageSlot &slot) {
  return {page.crop_box, turned(page.rotate, slot.rotate)};
}

/// The pages that slots name, and what copies them into one file.
class SlotPages {
public:
  SlotPages(const PageSource &own, const std::span<const PageSource> sources) {
    m_files.reserve(sources.size() + 1);
    m_files.emplace_back(own);
    for (const PageSource &source : sources) {
      m_files.emplace_back(source);
    }
  }

  /// The page of a slot that is not blank.
  /// @throws std::invalid_argument for no such page.
  [[nodiscard]] const Page &page(const PageSlot &slot) const {
    const std::size_t index = index_of(slot);
    if (!slot.page.has_value() || index >= m_files.size() ||
        *slot.page >= m_files[index].pages.size()) {
      throw std::invalid_argument("arranged page is not a valid index");
    }
    return *m_files[index].pages[*slot.page];
  }

  /// The one from the slot's file to @p target, which is always the same.
  [[nodiscard]] PageCopier &copier(const PageSlot &slot, ObjectSink &target) {
    File &file = m_files[index_of(slot)];
    if (!file.copier.has_value()) {
      file.copier.emplace(*file.source.update, *file.source.document, target);
    }
    return *file.copier;
  }

  /// The shape a blank page ahead of every other takes.
  /// @throws std::invalid_argument for slots no file can have.
  [[nodiscard]] Shape check(const std::span<const PageSlot> slots) const {
    std::optional<Shape> result;
    for (const PageSlot &slot : slots) {
      if (slot.rotate % 90 != 0) {
        throw std::invalid_argument("a page turns by a multiple of 90 degrees");
      }
      if (!slot.page.has_value()) {
        continue;
      }
      const Page &named = page(slot);
      if (!result) {
        result = shape_of(named, slot);
      }
    }
    if (!result) {
      throw std::invalid_argument("an arrangement keeps a page");
    }
    return *result;
  }

  /// The `/OCProperties` of what was copied from other files, one each.
  [[nodiscard]] std::vector<Dictionary> layers() {
    std::vector<Dictionary> result;
    for (File &file : m_files) {
      if (!file.copier.has_value()) {
        continue;
      }
      if (std::optional<Dictionary> layers = file.copier->layers();
          layers.has_value()) {
        result.push_back(*std::move(layers));
      }
    }
    return result;
  }

private:
  struct File {
    explicit File(const PageSource &source)
        : source{source}, pages{source.document->collect_pages()} {}

    PageSource source;
    std::vector<Page *> pages;
    std::optional<PageCopier> copier;
  };

  static std::size_t index_of(const PageSlot &slot) {
    return slot.source.has_value() ? *slot.source + 1 : 0;
  }

  std::vector<File> m_files;
};

void append(Dictionary &dictionary, const std::string &key,
            const Array &entries) {
  if (entries.empty()) {
    return;
  }
  Array all =
      dictionary.get(key).is_array() ? dictionary.get(key).as_array() : Array{};
  for (const Object &entry : entries) {
    all.holder().push_back(entry);
  }
  dictionary[key] = Object(std::move(all));
}

Array array_of(const Dictionary &dictionary, const std::string &key) {
  const Object &value = dictionary.get(key);
  return value.is_array() ? value.as_array() : Array{};
}

/// Adds the layers of another file to `/OCProperties` (8.11.4), both without
/// references to their arrays. `properties` keeps its `/BaseState`, so each
/// added layer states whether it shows.
void add_layers(Dictionary &properties, const Dictionary &added) {
  const Dictionary from = added.get("D").as_dictionary();
  Dictionary config = properties.get("D").is_dictionary()
                          ? properties.get("D").as_dictionary()
                          : Dictionary{};

  const Array on = array_of(from, "ON");
  const Array off = array_of(from, "OFF");
  const auto contains = [](const Array &groups, const Object &group) {
    return std::ranges::any_of(groups, [&group](const Object &entry) {
      return entry.is_reference() &&
             entry.as_reference() == group.as_reference();
    });
  };
  const bool hidden = from.get("BaseState").is_name() &&
                      from.get("BaseState").as_name() == "OFF";
  const Array groups = array_of(added, "OCGs");
  Array shown_groups;
  Array hidden_groups;
  for (const Object &group : groups) {
    const bool hides = contains(off, group) || (hidden && !contains(on, group));
    (hides ? hidden_groups : shown_groups).holder().push_back(group);
  }

  append(properties, "OCGs", groups);
  append(config, "ON", shown_groups);
  append(config, "OFF", hidden_groups);
  for (const std::string key : {"Order", "RBGroups", "Locked", "AS"}) {
    append(config, key, array_of(from, key));
  }
  properties["D"] = Object(std::move(config));
}

Object blank_page(const Shape &shape, const PageSlot &slot,
                  const ObjectReference &parent) {
  Dictionary dictionary;
  dictionary["Type"] = Object(Name{"Page"});
  dictionary["Parent"] = Object(parent);
  dictionary["MediaBox"] =
      rectangle(PdfRect{0, 0, shape.box.width(), shape.box.height()});
  // else it inherits the root's
  dictionary["CropBox"] = dictionary["MediaBox"];
  dictionary["Resources"] = Object(Dictionary{});
  dictionary["Rotate"] = Object(Integer{turned(shape.rotate, slot.rotate)});
  return Object(std::move(dictionary));
}

} // namespace

} // namespace odr::internal::pdf

namespace odr::internal {

pdf::Object pdf::rectangle(const PdfRect &rect) {
  Array result;
  for (const double v : {rect.x1, rect.y1, rect.x2, rect.y2}) {
    result.holder().emplace_back(Real{v});
  }
  return Object(std::move(result));
}

void pdf::arrange_pages(IncrementalWriter &writer, const Document &document,
                        const std::span<const PageSource> sources,
                        const std::span<const PageSlot> slots) {
  const Pages &root = *document.catalog->pages;
  if (root.object_reference.id == 0) {
    throw std::invalid_argument("PDF page tree has no object of its own");
  }
  SlotPages pages(PageSource{&writer, &document}, sources);
  Shape shape = pages.check(slots);
  if (std::ranges::none_of(slots, [](const PageSlot &slot) {
        return slot.page.has_value() && !slot.source.has_value();
      })) {
    throw std::invalid_argument("an arrangement keeps a page of the file");
  }

  std::vector<ObjectReference> references;
  // the slots that hold a page of the file itself rather than a copy
  std::vector<bool> own(slots.size());
  std::set<std::size_t> taken;
  Array kids;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    const PageSlot &slot = slots[i];
    if (!slot.page.has_value()) {
      references.push_back(writer.mint_object());
    } else if (const Page &page = pages.page(slot);
               !slot.source.has_value() && taken.insert(*slot.page).second) {
      if (page.object_reference.id == 0 ||
          page.object_reference.id == root.object_reference.id) {
        throw std::invalid_argument(
            "PDF page has no separate object of its own");
      }
      own[i] = true;
      references.push_back(page.object_reference);
    } else {
      references.push_back(pages.copier(slot, writer).add_page(page));
    }
    kids.holder().emplace_back(references.back());
  }

  for (std::size_t i = 0; i < slots.size(); ++i) {
    const PageSlot &slot = slots[i];
    if (!slot.page.has_value()) {
      writer.set_object(references[i],
                        blank_page(shape, slot, root.object_reference));
      continue;
    }
    const Page &page = pages.page(slot);
    shape = shape_of(page, slot);
    if (!own[i]) {
      pages.copier(slot, writer)
          .copy_page(page, references[i], root.object_reference, shape.rotate);
      continue;
    }
    const bool nested = page.parent != &root;
    if (!nested && shape.rotate == page.rotate) {
      continue;
    }
    // a mark may have been added to it, or taken off
    const Object *written = writer.written(page.object_reference);
    Dictionary dictionary =
        (written != nullptr ? *written : page.object).as_dictionary();
    if (nested) {
      dictionary["Parent"] = Object(root.object_reference);
      dictionary["MediaBox"] = rectangle(page.media_box);
      dictionary["CropBox"] = rectangle(page.crop_box);
      if (!dictionary.has_value("Resources")) {
        dictionary["Resources"] = page.resources == nullptr
                                      ? Object(Dictionary{})
                                      : page.resources->object;
      }
    }
    dictionary["Rotate"] = Object(shape.rotate);
    writer.set_object(page.object_reference, Object(std::move(dictionary)));
  }

  Dictionary dictionary = root.object.as_dictionary();
  dictionary["Kids"] = Object(std::move(kids));
  dictionary["Count"] = Object(static_cast<Integer>(slots.size()));
  writer.set_object(root.object_reference, Object(std::move(dictionary)));

  const std::vector<Dictionary> layers = pages.layers();
  if (layers.empty()) {
    return;
  }
  DocumentParser &parser = writer.parser();
  Dictionary catalog = document.catalog->object.as_dictionary();
  Object properties = parser.resolve_object_copy(catalog.get("OCProperties"));
  if (!properties.is_dictionary()) {
    properties = Object(Dictionary{});
  }
  Dictionary merged = properties.as_dictionary();
  merged["OCGs"] = parser.resolve_object_copy(merged.get("OCGs"));
  if (Object config = parser.resolve_object_copy(merged.get("D"));
      config.is_dictionary()) {
    for (const std::string key :
         {"ON", "OFF", "Order", "RBGroups", "Locked", "AS"}) {
      if (config.as_dictionary().has_value(key)) {
        config.as_dictionary()[key] =
            parser.resolve_object_copy(config.as_dictionary().get(key));
      }
    }
    merged["D"] = std::move(config);
  }
  for (const Dictionary &added : layers) {
    add_layers(merged, added);
  }
  catalog["OCProperties"] = Object(std::move(merged));
  writer.set_object(document.catalog->object_reference,
                    Object(std::move(catalog)));
}

void pdf::export_pages(const PageSource &own,
                       const std::span<const PageSource> sources,
                       const std::span<const PageSlot> slots,
                       std::ostream &out) {
  SlotPages pages(own, sources);
  Shape shape = pages.check(slots);

  FileWriter writer(out);
  const ObjectReference root = writer.mint_object();
  const ObjectReference tree = writer.mint_object();

  std::vector<ObjectReference> references;
  Array kids;
  for (const PageSlot &slot : slots) {
    references.push_back(
        slot.page.has_value()
            ? pages.copier(slot, writer).add_page(pages.page(slot))
            : writer.mint_object());
    kids.holder().emplace_back(references.back());
  }
  for (std::size_t i = 0; i < slots.size(); ++i) {
    const PageSlot &slot = slots[i];
    if (!slot.page.has_value()) {
      writer.set_object(references[i], blank_page(shape, slot, tree));
      continue;
    }
    const Page &page = pages.page(slot);
    shape = shape_of(page, slot);
    pages.copier(slot, writer)
        .copy_page(page, references[i], tree, shape.rotate);
  }

  Dictionary node;
  node["Type"] = Object(Name{"Pages"});
  node["Kids"] = Object(std::move(kids));
  node["Count"] = Object(static_cast<Integer>(slots.size()));
  writer.set_object(tree, Object(std::move(node)));

  PageCopier &copier = pages.copier(PageSlot{}, writer);
  Dictionary catalog;
  catalog["Type"] = Object(Name{"Catalog"});
  catalog["Pages"] = Object(tree);
  if (own.document->catalog->object.is_dictionary()) {
    const Dictionary &source = own.document->catalog->object.as_dictionary();
    for (const std::string key : {"Lang", "OutputIntents"}) {
      if (Object value = copier.copy(source.get(key)); !value.is_null()) {
        catalog[key] = std::move(value);
      }
    }
  }
  const std::vector<Dictionary> layers = pages.layers();
  if (!layers.empty()) {
    Dictionary merged = layers.front();
    for (const Dictionary &added : std::span(layers).subspan(1)) {
      add_layers(merged, added);
    }
    catalog["OCProperties"] = Object(std::move(merged));
  }
  writer.set_object(root, Object(std::move(catalog)));

  Object info = copier.copy(own.update->parser().trailer().get("Info"));
  if (info.is_dictionary()) {
    const ObjectReference reference = writer.mint_object();
    writer.set_object(reference, std::move(info));
    info = Object(reference);
  }
  writer.finish(root, info.as_reference_opt());
}

} // namespace odr::internal
