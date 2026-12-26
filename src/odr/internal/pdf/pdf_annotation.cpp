#include <odr/internal/pdf/pdf_annotation.hpp>

#include <odr/logger.hpp>

#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>
#include <odr/internal/util/number_util.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <istream>
#include <map>
#include <new>
#include <set>
#include <sstream>
#include <stdexcept>

#include <fmt/format.h>

namespace odr::internal::pdf {

namespace {

/// A rectangle in user space, as `/Rect` and `/BBox` state it.
struct Box {
  double x0{0};
  double y0{0};
  double x1{0};
  double y1{0};

  void include(const double x, const double y) {
    x0 = std::min(x0, x);
    y0 = std::min(y0, y);
    x1 = std::max(x1, x);
    y1 = std::max(y1, y);
  }
  [[nodiscard]] Box grown(const double margin) const {
    return {x0 - margin, y0 - margin, x1 + margin, y1 + margin};
  }
};

/// The bounding box of a non-empty range of `x y` pair sequences.
template <typename Points> Box box_of(const std::vector<Points> &groups) {
  Box result{groups.front()[0], groups.front()[1], groups.front()[0],
             groups.front()[1]};
  for (const Points &points : groups) {
    for (std::size_t i = 0; i < points.size(); i += 2) {
      if (!std::isfinite(points[i]) || !std::isfinite(points[i + 1])) {
        throw std::invalid_argument("annotation coordinates must be finite");
      }
      result.include(points[i], points[i + 1]);
    }
  }
  return result;
}

Object rectangle(const Box &box) {
  Array result;
  for (const double v : {box.x0, box.y0, box.x1, box.y1}) {
    if (!std::isfinite(v)) {
      throw std::invalid_argument("annotation bounds must be finite");
    }
    result.holder().emplace_back(Real{v});
  }
  return Object(std::move(result));
}

std::string number(const double value) {
  if (!std::isfinite(value)) {
    throw std::invalid_argument("annotation coordinates must be finite");
  }
  return util::number::to_string_significant(value, 6);
}

/// `/Subj` (12.5.6.2) of ink that was placed as a stamp.
constexpr std::string_view stamp_subject = "Stamp";

/// The `/ExtGState` a multiplied appearance invokes as `/G0 gs`. Opacity is not
/// in it: `/CA` already applies to the appearance as a whole (12.5.2), so
/// repeating it here would square it.
Dictionary multiply_resources() {
  Dictionary state;
  state["BM"] = Object(Name{"Multiply"});
  Dictionary states;
  states["G0"] = Object(std::move(state));
  Dictionary result;
  result["ExtGState"] = Object(std::move(states));
  return result;
}

/// The form XObject an annotation's `/AP /N` points at. A transparency group is
/// what lets `/BM /Multiply` composite against the page rather than against the
/// form's own backdrop.
Dictionary appearance_dictionary(const Box &box, Dictionary resources,
                                 const bool transparency_group) {
  Dictionary result;
  result["Type"] = Object(Name{"XObject"});
  result["Subtype"] = Object(Name{"Form"});
  result["BBox"] = rectangle(box);
  result["Resources"] = Object(std::move(resources));
  if (transparency_group) {
    Dictionary group;
    group["Type"] = Object(Name{"Group"});
    group["S"] = Object(Name{"Transparency"});
    group["CS"] = Object(Name{"DeviceRGB"});
    result["Group"] = Object(std::move(group));
  }
  return result;
}

void write_common(Dictionary &dictionary, const AnnotationCommon &common,
                  const ObjectReference &self) {
  Array color;
  for (const double c : common.color) {
    if (!(c >= 0 && c <= 1)) {
      throw std::invalid_argument("annotation color must be in [0, 1]");
    }
    color.holder().emplace_back(Real{c});
  }
  dictionary["C"] = Object(std::move(color));
  if (!(common.opacity >= 0 && common.opacity <= 1)) {
    throw std::invalid_argument("annotation opacity must be in [0, 1]");
  }
  dictionary["CA"] = Object(Real{common.opacity});
  // 12.5.3: bit 3, Print. Without it a viewer may show but never print it.
  dictionary["F"] = Object(Integer{4});
  dictionary["NM"] = Object(StandardString{fmt::format("odr-{}", self.id)});
  if (!common.author.empty()) {
    dictionary["T"] = Object(StandardString{encode_text_string(common.author)});
  }
  if (!common.contents.empty()) {
    dictionary["Contents"] =
        Object(StandardString{encode_text_string(common.contents)});
  }
}

std::string_view subtype_of(const TextMarkupKind kind) {
  switch (kind) {
  case TextMarkupKind::highlight:
    return "Highlight";
  case TextMarkupKind::underline:
    return "Underline";
  case TextMarkupKind::strike_out:
    return "StrikeOut";
  case TextMarkupKind::squiggly:
    return "Squiggly";
  }
  throw std::invalid_argument("unknown text markup kind");
}

/// A quad's extent, whichever corners it states.
struct QuadCorners {
  double left{0};
  double right{0};
  double top{0};
  double bottom{0};
};

QuadCorners corners_of(const Quad &quad) {
  return {std::min({quad[0], quad[2], quad[4], quad[6]}),
          std::max({quad[0], quad[2], quad[4], quad[6]}),
          std::max({quad[1], quad[3], quad[5], quad[7]}),
          std::min({quad[1], quad[3], quad[5], quad[7]})};
}

void bar(std::ostringstream &out, const QuadCorners &quad, const double bottom,
         const double height) {
  out << number(quad.left) << ' ' << number(bottom) << ' '
      << number(quad.right - quad.left) << ' ' << number(height) << " re\n";
}

/// A wave under `quad`, as a stroked zigzag of `amplitude` hanging off its
/// bottom edge: `quad.bottom` is where the glyphs end, so the wave belongs
/// below it rather than through the descenders.
void wave(std::ostringstream &out, const QuadCorners &quad,
          const double amplitude) {
  const double base = quad.bottom - amplitude;
  out << number(quad.left) << ' ' << number(quad.bottom) << " m\n";
  const double count =
      std::max(1.0, std::floor((quad.right - quad.left) / amplitude));
  if (!std::isfinite(count) || count > 1'000'000) {
    throw std::invalid_argument("annotation squiggle is too large");
  }
  const auto steps = static_cast<std::size_t>(count);
  for (std::size_t i = 1; i <= steps; ++i) {
    out << number(quad.left + static_cast<double>(i) * amplitude) << ' '
        << number(i % 2 == 1 ? base : quad.bottom) << " l\n";
  }
  out << "S\n";
}

std::string text_markup_appearance(const TextMarkup &markup) {
  std::ostringstream out;
  if (markup.kind == TextMarkupKind::highlight) {
    out << "/G0 gs\n";
  }
  const auto &[r, g, b] = markup.common.color;
  out << number(r) << ' ' << number(g) << ' ' << number(b);
  out << (markup.kind == TextMarkupKind::squiggly ? " RG\n" : " rg\n");

  for (const Quad &quad : markup.quads) {
    const QuadCorners c = corners_of(quad);
    const double height = c.top - c.bottom;
    switch (markup.kind) {
    case TextMarkupKind::highlight:
      bar(out, c, c.bottom, height);
      break;
    case TextMarkupKind::underline:
      // Under the glyphs, not through them: `c.bottom` is where they end.
      bar(out, c, c.bottom - std::max(height / 16, 0.5),
          std::max(height / 16, 0.5));
      break;
    case TextMarkupKind::strike_out:
      bar(out, c, c.bottom + height / 2, std::max(height / 16, 0.5));
      break;
    case TextMarkupKind::squiggly:
      out << number(std::max(height / 16, 0.5)) << " w\n";
      wave(out, c, std::max(height / 8, 1.0));
      break;
    }
  }

  if (markup.kind != TextMarkupKind::squiggly) {
    out << "f\n";
  }
  return std::move(out).str();
}

/// Catmull-Rom through `stroke`, emitted as the cubic beziers PDF has: the
/// tangent at a point is half the vector between its neighbours, and a control
/// point sits a third of that away.
void smooth_path(std::ostringstream &out, const InkStroke &stroke) {
  const std::size_t count = stroke.size() / 2;
  const auto x = [&](const std::size_t i) {
    return stroke[2 * std::clamp<std::size_t>(i, 0, count - 1)];
  };
  const auto y = [&](const std::size_t i) {
    return stroke[2 * std::clamp<std::size_t>(i, 0, count - 1) + 1];
  };

  out << number(x(0)) << ' ' << number(y(0)) << " m\n";
  if (count == 1) {
    // a dot: a zero-length segment, which round caps render as a disc
    out << number(x(0)) << ' ' << number(y(0)) << " l\n";
    return;
  }
  for (std::size_t i = 0; i + 1 < count; ++i) {
    const double c1x = x(i) + (x(i + 1) - x(i == 0 ? 0 : i - 1)) / 6;
    const double c1y = y(i) + (y(i + 1) - y(i == 0 ? 0 : i - 1)) / 6;
    const double c2x = x(i + 1) - (x(i + 2) - x(i)) / 6;
    const double c2y = y(i + 1) - (y(i + 2) - y(i)) / 6;
    out << number(c1x) << ' ' << number(c1y) << ' ' << number(c2x) << ' '
        << number(c2y) << ' ' << number(x(i + 1)) << ' ' << number(y(i + 1))
        << " c\n";
  }
}

std::string ink_appearance(const Ink &ink) {
  std::ostringstream out;
  const auto &[r, g, b] = ink.common.color;
  out << number(r) << ' ' << number(g) << ' ' << number(b) << " RG\n";
  out << number(ink.width) << " w 1 J 1 j\n";
  for (const InkStroke &stroke : ink.strokes) {
    smooth_path(out, stroke);
    out << "S\n";
  }
  return std::move(out).str();
}

std::optional<TextMarkupKind> markup_kind_of(const std::string_view subtype) {
  for (const TextMarkupKind kind :
       {TextMarkupKind::highlight, TextMarkupKind::underline,
        TextMarkupKind::strike_out, TextMarkupKind::squiggly}) {
    if (subtype == subtype_of(kind)) {
      return kind;
    }
  }
  return std::nullopt;
}

Object annotation_appearance(const ObjectReference &appearance) {
  Dictionary result;
  result["N"] = Object(appearance);
  return Object(std::move(result));
}

/// `erased` with the popups (`/Popup`, or `/Parent` from their side, 12.5.6.14)
/// and replies (`/IRT`, 12.5.6.2) that mean nothing without them.
std::set<ObjectReference>
with_dependents(const Page &page,
                const std::span<const ObjectReference> erased) {
  std::multimap<ObjectReference, ObjectReference> dependents;
  for (const Annotation *annotation : page.annotations) {
    const ObjectReference &self = annotation->object_reference;
    if (self.id == 0) {
      continue;
    }
    const Dictionary &dictionary = annotation->object.as_dictionary();
    if (const Object &popup = dictionary.get("Popup"); popup.is_reference()) {
      dependents.emplace(self, popup.as_reference());
    }
    for (const char *key : {"Parent", "IRT"}) {
      if (const Object &target = dictionary.get(key); target.is_reference()) {
        dependents.emplace(target.as_reference(), self);
      }
    }
  }

  std::set<ObjectReference> result(erased.begin(), erased.end());
  std::vector<ObjectReference> pending(result.begin(), result.end());
  while (!pending.empty()) {
    const ObjectReference next = pending.back();
    pending.pop_back();
    const auto [begin, end] = dependents.equal_range(next);
    for (auto it = begin; it != end; ++it) {
      if (result.insert(it->second).second) {
        pending.push_back(it->second);
      }
    }
  }
  return result;
}

} // namespace

} // namespace odr::internal::pdf

namespace odr::internal {

pdf::MarkReader::MarkReader(DocumentParser &parser) : m_parser{&parser} {
  // more than the numbers a file spells out, unless it compresses very well
  constexpr std::size_t minimum = 1'000'000;
  std::istream &in = parser.in();
  in.clear();
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  m_numbers_left =
      minimum + static_cast<std::size_t>(std::max<std::streamoff>(size, 0));
}

const pdf::Object &pdf::MarkReader::resolve(const Object &object) const {
  return object.is_reference()
             ? m_parser->read_object(object.as_reference()).object
             : object;
}

std::optional<std::vector<double>>
pdf::MarkReader::read_numbers(const Object &object) {
  const Object &array = resolve(object);
  if (!array.is_array() || array.as_array().size() > m_numbers_left) {
    return std::nullopt;
  }
  m_numbers_left -= array.as_array().size();
  std::vector<double> result;
  result.reserve(array.as_array().size());
  for (const Object &entry : array.as_array()) {
    const std::optional<Real> value = resolve(entry).as_real_opt();
    if (!value.has_value() || !std::isfinite(*value)) {
      return std::nullopt;
    }
    result.push_back(*value);
  }
  return result;
}

std::optional<pdf::TextMarkup>
pdf::MarkReader::read_text_markup(const Dictionary &dictionary,
                                  const TextMarkupKind kind) {
  const std::optional<std::vector<double>> points =
      read_numbers(dictionary.get("QuadPoints"));
  if (!points.has_value() || points->empty() || points->size() % 8 != 0) {
    return std::nullopt;
  }
  TextMarkup result;
  result.kind = kind;
  result.quads.resize(points->size() / 8);
  for (std::size_t i = 0; i < points->size(); ++i) {
    result.quads[i / 8][i % 8] = (*points)[i];
  }
  return result;
}

std::optional<pdf::Ink>
pdf::MarkReader::read_ink(const Dictionary &dictionary) {
  const Object &strokes = resolve(dictionary.get("InkList"));
  if (!strokes.is_array() || strokes.as_array().empty()) {
    return std::nullopt;
  }
  Ink result;
  for (const Object &entry : strokes.as_array()) {
    std::optional<std::vector<double>> stroke = read_numbers(entry);
    if (!stroke.has_value() || stroke->empty() || stroke->size() % 2 != 0) {
      return std::nullopt;
    }
    result.strokes.push_back(std::move(*stroke));
  }
  if (const Object &border = resolve(dictionary.get("BS"));
      border.is_dictionary()) {
    result.width =
        resolve(border.as_dictionary().get("W")).as_real_opt().value_or(1);
  }
  const Object &subject = resolve(dictionary.get("Subj"));
  result.stamp = subject.is_string() && subject.as_string() == stamp_subject;
  return result;
}

std::optional<pdf::AnnotationMark>
pdf::MarkReader::read(const Dictionary &dictionary) {
  // ReadOnly (bit 7) and Locked (bit 8)
  if (const std::optional<Integer> flags =
          resolve(dictionary.get("F")).as_integer_opt();
      flags.has_value() && (*flags & 0xC0) != 0) {
    return std::nullopt;
  }
  const Object &subtype = resolve(dictionary.get("Subtype"));
  if (!subtype.is_name()) {
    return std::nullopt;
  }

  std::optional<AnnotationMark> result;
  if (subtype.as_name() == "Ink") {
    result = read_ink(dictionary);
  } else if (const std::optional<TextMarkupKind> kind =
                 markup_kind_of(subtype.as_name());
             kind.has_value()) {
    result = read_text_markup(dictionary, *kind);
  }
  if (!result.has_value()) {
    return std::nullopt;
  }
  if (const std::optional<std::vector<double>> color =
          read_numbers(dictionary.get("C"));
      color.has_value() && color->size() == 3) {
    std::visit(
        [&color](auto &mark) {
          std::ranges::copy(*color, mark.common.color.begin());
        },
        *result);
  }
  return result;
}

pdf::ObjectReference pdf::write_text_markup(ObjectUpdate &writer,
                                            const TextMarkup &markup) {
  if (markup.quads.empty()) {
    throw std::invalid_argument("text markup has no quads");
  }

  const Box box = box_of(markup.quads);
  const ObjectReference appearance = writer.mint_object();
  const ObjectReference annotation = writer.mint_object();

  // 11.6.4.1: only a highlight is a wash over the text; the others are marks
  // drawn on top and blend normally.
  const bool multiply = markup.kind == TextMarkupKind::highlight;
  writer.set_stream_object(
      appearance,
      appearance_dictionary(box, multiply ? multiply_resources() : Dictionary{},
                            multiply),
      text_markup_appearance(markup));

  Dictionary dictionary;
  dictionary["Type"] = Object(Name{"Annot"});
  dictionary["Subtype"] = Object(Name{std::string(subtype_of(markup.kind))});
  dictionary["Rect"] = rectangle(box);
  Array quad_points;
  for (const Quad &quad : markup.quads) {
    for (const double v : quad) {
      quad_points.holder().emplace_back(Real{v});
    }
  }
  dictionary["QuadPoints"] = Object(std::move(quad_points));
  write_common(dictionary, markup.common, annotation);
  dictionary["AP"] = annotation_appearance(appearance);

  writer.set_object(annotation, Object(std::move(dictionary)));
  return annotation;
}

pdf::ObjectReference pdf::write_ink(ObjectUpdate &writer, const Ink &ink) {
  if (!std::isfinite(ink.width) || ink.width < 0) {
    throw std::invalid_argument("ink width must be finite and nonnegative");
  }
  if (ink.strokes.empty()) {
    throw std::invalid_argument("ink has no strokes");
  }
  for (const InkStroke &stroke : ink.strokes) {
    if (stroke.empty() || stroke.size() % 2 != 0) {
      throw std::invalid_argument("ink stroke is not a sequence of x y pairs");
    }
  }

  // the stroke straddles the path, and a round join can reach half a width out
  const Box box = box_of(ink.strokes).grown(ink.width);
  const ObjectReference appearance = writer.mint_object();
  const ObjectReference annotation = writer.mint_object();

  writer.set_stream_object(appearance,
                           appearance_dictionary(box, Dictionary{}, false),
                           ink_appearance(ink));

  Dictionary dictionary;
  dictionary["Type"] = Object(Name{"Annot"});
  dictionary["Subtype"] = Object(Name{"Ink"});
  dictionary["Rect"] = rectangle(box);
  Array ink_list;
  for (const InkStroke &stroke : ink.strokes) {
    Array points;
    for (const double v : stroke) {
      points.holder().emplace_back(Real{v});
    }
    ink_list.holder().emplace_back(std::move(points));
  }
  dictionary["InkList"] = Object(std::move(ink_list));
  Dictionary border;
  border["W"] = Object(Real{ink.width});
  dictionary["BS"] = Object(std::move(border));
  if (ink.stamp) {
    dictionary["Subj"] = Object(StandardString{std::string(stamp_subject)});
  }
  write_common(dictionary, ink.common, annotation);
  dictionary["AP"] = annotation_appearance(appearance);

  writer.set_object(annotation, Object(std::move(dictionary)));
  return annotation;
}

void pdf::update_page_annotations(
    ObjectUpdate &writer, const Page &page,
    const std::span<const ObjectReference> added,
    const std::span<const ObjectReference> erased) {
  if (added.empty() && erased.empty()) {
    return;
  }
  if (page.object_reference.id == 0) {
    throw std::invalid_argument("PDF page has no object of its own");
  }

  // an arrangement of the pages may have rewritten it already
  const Object *written = writer.written(page.object_reference);
  Dictionary dictionary =
      (written != nullptr ? *written : page.object).as_dictionary();
  const Object &existing = dictionary.get("Annots");

  const std::set<ObjectReference> gone = with_dependents(page, erased);
  const auto update = [&](Array array) {
    std::erase_if(array.holder(), [&gone](const Object &entry) {
      return entry.is_reference() && gone.contains(entry.as_reference());
    });
    for (const ObjectReference &annotation : added) {
      array.holder().emplace_back(annotation);
    }
    return array;
  };

  // where `/Annots` is indirect, rewriting the array leaves the page dictionary
  // untouched
  if (existing.is_reference()) {
    const ObjectReference reference = existing.as_reference();
    // another page that shares it may have extended it already
    const Object *extended = writer.written(reference);
    Object array;
    if (extended != nullptr) {
      array = *extended;
    } else {
      // the parser shows a page whose list does not read as one without
      try {
        array = writer.parser().read_object(reference).object;
      } catch (const std::bad_alloc &) {
        throw;
      } catch (const std::exception &e) {
        ODR_WARNING(writer.parser().logger(),
                    "pdf: /Annots " << reference
                                    << " is replaced: " << e.what());
      }
    }
    writer.set_object(
        reference,
        Object(update(array.is_array() ? array.as_array() : Array{})));
    return;
  }

  dictionary["Annots"] =
      Object(update(existing.is_array() ? existing.as_array() : Array{}));
  writer.set_object(page.object_reference, Object(std::move(dictionary)));
}

} // namespace odr::internal
