#include <odr/internal/pdf/pdf_pages.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_page_copier.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <stdexcept>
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

/// The shape a blank page ahead of every other takes.
/// @throws std::invalid_argument for slots no file can have.
Shape check_slots(const std::span<const PageSlot> slots,
                  const std::vector<Page *> &pages) {
  std::optional<Shape> result;
  for (const PageSlot &slot : slots) {
    if (slot.rotate % 90 != 0) {
      throw std::invalid_argument("a page turns by a multiple of 90 degrees");
    }
    if (!slot.source) {
      continue;
    }
    if (*slot.source >= pages.size()) {
      throw std::invalid_argument("arranged page is not a valid index");
    }
    if (!result) {
      result = shape_of(*pages[*slot.source], slot);
    }
  }
  if (!result) {
    throw std::invalid_argument("an arrangement keeps a page of the source");
  }
  return *result;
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
                        const std::span<const PageSlot> slots) {
  const std::vector<Page *> pages = document.collect_pages();
  const Pages &root = *document.catalog->pages;
  if (root.object_reference.id == 0) {
    throw std::invalid_argument("PDF page tree has no object of its own");
  }

  std::vector<bool> taken(pages.size());
  Shape shape = check_slots(slots, pages);
  for (const PageSlot &slot : slots) {
    if (!slot.source) {
      continue;
    }
    if (taken[*slot.source]) {
      throw std::invalid_argument("a page is arranged twice");
    }
    const Page &page = *pages[*slot.source];
    if (page.object_reference.id == 0 ||
        page.object_reference.id == root.object_reference.id) {
      throw std::invalid_argument("PDF page has no separate object of its own");
    }
    taken[*slot.source] = true;
  }

  Array kids;
  for (const PageSlot &slot : slots) {
    if (!slot.source) {
      const ObjectReference reference = writer.mint_object();
      writer.set_object(reference,
                        blank_page(shape, slot, root.object_reference));
      kids.holder().emplace_back(reference);
      continue;
    }

    const Page &page = *pages[*slot.source];
    const Integer rotate = turned(page.rotate, slot.rotate);
    shape = shape_of(page, slot);
    kids.holder().emplace_back(page.object_reference);
    const bool nested = page.parent != &root;
    if (!nested && rotate == page.rotate) {
      continue;
    }
    Dictionary dictionary = page.object.as_dictionary();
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
    dictionary["Rotate"] = Object(Integer{rotate});
    writer.set_object(page.object_reference, Object(std::move(dictionary)));
  }

  Dictionary dictionary = root.object.as_dictionary();
  dictionary["Kids"] = Object(std::move(kids));
  dictionary["Count"] = Object(static_cast<Integer>(slots.size()));
  writer.set_object(root.object_reference, Object(std::move(dictionary)));
}

void pdf::export_pages(ObjectUpdate &update, const Document &document,
                       const std::span<const PageSlot> slots,
                       std::ostream &out) {
  const std::vector<Page *> pages = document.collect_pages();
  Shape shape = check_slots(slots, pages);

  FileWriter writer(out);
  const ObjectReference root = writer.mint_object();
  const ObjectReference tree = writer.mint_object();
  PageCopier copier(update, document, writer);

  std::vector<ObjectReference> references;
  Array kids;
  for (const PageSlot &slot : slots) {
    references.push_back(slot.source ? copier.add_page(*pages[*slot.source])
                                     : writer.mint_object());
    kids.holder().emplace_back(references.back());
  }
  for (std::size_t i = 0; i < slots.size(); ++i) {
    const PageSlot &slot = slots[i];
    if (!slot.source) {
      writer.set_object(references[i], blank_page(shape, slot, tree));
      continue;
    }
    const Page &page = *pages[*slot.source];
    shape = shape_of(page, slot);
    copier.copy_page(page, references[i], tree, shape.rotate);
  }

  Dictionary node;
  node["Type"] = Object(Name{"Pages"});
  node["Kids"] = Object(std::move(kids));
  node["Count"] = Object(static_cast<Integer>(slots.size()));
  writer.set_object(tree, Object(std::move(node)));

  Dictionary catalog;
  catalog["Type"] = Object(Name{"Catalog"});
  catalog["Pages"] = Object(tree);
  if (document.catalog->object.is_dictionary()) {
    const Dictionary &source = document.catalog->object.as_dictionary();
    for (const std::string key : {"Lang", "OutputIntents"}) {
      if (Object value = copier.copy(source.get(key)); !value.is_null()) {
        catalog[key] = std::move(value);
      }
    }
  }
  if (std::optional<Dictionary> layers = copier.layers(); layers.has_value()) {
    catalog["OCProperties"] = Object(*std::move(layers));
  }
  writer.set_object(root, Object(std::move(catalog)));

  std::optional<ObjectReference> info;
  if (const Object source = update.parser().resolve_object_copy(
          update.parser().trailer().get("Info"));
      source.is_dictionary()) {
    Object copied = copier.copy(source);
    info = writer.mint_object();
    writer.set_object(*info, std::move(copied));
  }
  writer.finish(root, info);
}

} // namespace odr::internal
