#include <odr/internal/pdf/pdf_pages.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <stdexcept>
#include <vector>

namespace odr::internal::pdf {

namespace {

Object rectangle(const PdfRect &rect) {
  Array result;
  for (const double v : {rect.x1, rect.y1, rect.x2, rect.y2}) {
    result.holder().emplace_back(Real{v});
  }
  return Object(std::move(result));
}

Integer turned(const Integer rotate, const Integer by) {
  return ((rotate % 360 + by % 360) % 360 + 360) % 360;
}

/// The size and rotation a blank page copies.
struct Shape {
  PdfRect box;
  Integer rotate{0};
};

} // namespace

} // namespace odr::internal::pdf

namespace odr::internal {

void pdf::arrange_pages(IncrementalWriter &writer, const Document &document,
                        const std::span<const PageSlot> slots) {
  const std::vector<Page *> pages = document.collect_pages();
  const Pages &root = *document.catalog->pages;
  if (root.object_reference.id == 0) {
    throw std::invalid_argument("PDF page tree has no object of its own");
  }

  std::vector<bool> taken(pages.size());
  std::optional<Shape> shape;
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
    if (taken[*slot.source]) {
      throw std::invalid_argument("a page is arranged twice");
    }
    const Page &page = *pages[*slot.source];
    if (page.object_reference.id == 0 ||
        page.object_reference.id == root.object_reference.id) {
      throw std::invalid_argument("PDF page has no separate object of its own");
    }
    taken[*slot.source] = true;
    if (!shape) {
      shape = Shape{page.crop_box, turned(page.rotate, slot.rotate)};
    }
  }
  if (!shape) {
    throw std::invalid_argument("an arrangement keeps a page of the source");
  }

  Array kids;
  for (const PageSlot &slot : slots) {
    if (!slot.source) {
      const ObjectReference reference = writer.mint_object();
      Dictionary dictionary;
      dictionary["Type"] = Object(Name{"Page"});
      dictionary["Parent"] = Object(root.object_reference);
      dictionary["MediaBox"] =
          rectangle(PdfRect{0, 0, shape->box.width(), shape->box.height()});
      dictionary["Resources"] = Object(Dictionary{});
      dictionary["Rotate"] =
          Object(Integer{turned(shape->rotate, slot.rotate)});
      writer.set_object(reference, Object(std::move(dictionary)));
      kids.holder().emplace_back(reference);
      continue;
    }

    const Page &page = *pages[*slot.source];
    const Integer rotate = turned(page.rotate, slot.rotate);
    shape = Shape{page.crop_box, rotate};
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
                                  : page.resources->object_reference.id != 0
                                      ? Object(page.resources->object_reference)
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

} // namespace odr::internal
