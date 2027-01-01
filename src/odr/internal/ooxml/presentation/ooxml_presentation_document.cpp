#include <odr/internal/ooxml/presentation/ooxml_presentation_document.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/element_adapter.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/list_numbering.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/common/pen_stroke.hpp>
#include <odr/internal/common/style.hpp>
#include <odr/internal/ooxml/ooxml_crypto.hpp>
#include <odr/internal/ooxml/ooxml_geometry.hpp>
#include <odr/internal/ooxml/ooxml_namespace.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/presentation/ooxml_presentation_parser.hpp>
#include <odr/internal/ooxml/presentation/ooxml_presentation_style.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/xml/xml_tree_edit.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace odr::internal::ooxml::presentation {

namespace {
EngineAdapters create_adapters(Document &document, ElementRegistry &registry);
/// Wraps the bulleted paragraphs of every text body under @p root_id in lists.
void link_lists(Document &document, ElementRegistry &registry,
                ElementIdentifier root_id);

/// [ECMA-376] 21.1.2.2.7: `lvl` 0 to 8 picks `a:lvl1pPr` to `a:lvl9pPr`.
std::uint32_t paragraph_level(const pugi::xml_node paragraph) {
  return static_cast<std::uint32_t>(
      std::clamp(paragraph.child("a:pPr").attribute("lvl").as_int(0), 0, 8));
}

/// [ECMA-376] 21.1.2.2.7 `CT_TextParagraphProperties`: a sequence.
constexpr std::array<std::string_view, 17> paragraph_property_order{
    "a:lnSpc",  "a:spcBef",    "a:spcAft",  "a:buClrTx",  "a:buClr",
    "a:buSzTx", "a:buSzPct",   "a:buSzPts", "a:buFontTx", "a:buFont",
    "a:buNone", "a:buAutoNum", "a:buChar",  "a:buBlip",   "a:tabLst",
    "a:defRPr", "a:extLst"};

/// The hang PowerPoint gives a bulleted paragraph of a text box, in EMUs.
constexpr std::int64_t editor_indent = -342900;
constexpr std::int64_t editor_margin(const std::uint32_t level) {
  return 342900 + std::int64_t{457200} * level;
}

bool is_numbered(const Bullet &bullet) {
  return bullet.format != ListNumberFormat::none &&
         bullet.format != ListNumberFormat::bullet;
}

/// Takes the paragraph's own bullet and bullet font away.
void clear_bullet(pugi::xml_node properties) {
  for (const char *name : {"a:buNone", "a:buAutoNum", "a:buChar", "a:buBlip",
                           "a:buFont", "a:buFontTx"}) {
    properties.remove_child(name);
  }
}

/// How @p bullet marks the items at @p level, as the page counts them.
ListLevel list_level_of(const Bullet &bullet, const std::uint32_t level) {
  if (bullet.format == ListNumberFormat::bullet) {
    return {bullet.format, resolve_bullet(bullet.glyph, level, bullet.font), 1};
  }
  return {bullet.format,
          bullet.prefix +
              std::string{ListLevel::level_placeholder,
                          static_cast<char>(level + 1)} +
              bullet.suffix,
          bullet.start};
}

/// The bullet the editor writes for a list of @p type.
Bullet default_bullet(const ListType type) {
  Bullet result;
  if (type == ListType::ordered) {
    result.format = ListNumberFormat::decimal;
    result.suffix = ".";
  } else {
    result.format = ListNumberFormat::bullet;
    result.glyph = "•";
  }
  return result;
}

/// PowerPoint marks no paragraph that holds no text.
bool holds_text(const pugi::xml_node paragraph) {
  for (const pugi::xml_node child : paragraph.children()) {
    const std::string_view name = child.name();
    if ((name == "a:r" || name == "a:fld") &&
        *child.child("a:t").text().get() != '\0') {
      return true;
    }
  }
  return false;
}

/// [ECMA-376] 19.7.10: the placeholders a slide types into; a graphic one
/// (`pic`, `chart`, `tbl`, ...) and the date, footer and number are none.
bool takes_text(const pugi::xml_node placeholder) {
  const std::string_view type = placeholder.attribute("type").value();
  return type.empty() || type == "body" || type == "obj" || type == "title" ||
         type == "ctrTitle" || type == "subTitle";
}

/// The text placeholders of @p layout that it or @p master positions.
std::vector<pugi::xml_node> text_placeholders(const pugi::xml_node layout,
                                              const pugi::xml_node master) {
  std::vector<pugi::xml_node> result;
  for (const pugi::xml_node shape :
       layout.child("p:cSld").child("p:spTree").children("p:sp")) {
    const pugi::xml_node ph =
        shape.child("p:nvSpPr").child("p:nvPr").child("p:ph");
    if (!ph || !takes_text(ph)) {
      continue;
    }
    pugi::xml_node xfrm = shape.child("p:spPr").child("a:xfrm");
    if (!xfrm) {
      xfrm = find_placeholder_sources(shape, layout, master)
                 .master_shape.child("p:spPr")
                 .child("a:xfrm");
    }
    if (xfrm.child("a:off") && xfrm.child("a:ext")) {
      result.push_back(shape);
    }
  }
  return result;
}

/// Begins @p slide as a `p:sld` with an empty shape tree, in the namespaces
/// of @p part; returns the tree.
pugi::xml_node begin_slide(pugi::xml_document &slide,
                           const pugi::xml_node part) {
  pugi::xml_node root = slide.append_child("p:sld");
  for (const pugi::xml_attribute attribute : part.attributes()) {
    if (std::string_view(attribute.name()).starts_with("xmlns")) {
      root.append_attribute(attribute.name()).set_value(attribute.value());
    }
  }
  pugi::xml_node tree = root.append_child("p:cSld").append_child("p:spTree");
  pugi::xml_node group = tree.append_child("p:nvGrpSpPr");
  pugi::xml_node group_properties = group.append_child("p:cNvPr");
  group_properties.append_attribute("id").set_value(1);
  group_properties.append_attribute("name").set_value("");
  group.append_child("p:cNvGrpSpPr");
  group.append_child("p:nvPr");
  tree.append_child("p:grpSpPr");
  root.append_child("p:clrMapOvr").append_child("a:masterClrMapping");
  return tree;
}

/// Appends to @p shape a rectangular `p:spPr` at @p x and @p y and @p width
/// by @p height EMUs.
pugi::xml_node write_shape_properties(pugi::xml_node shape,
                                      const std::int64_t x,
                                      const std::int64_t y,
                                      const std::int64_t width,
                                      const std::int64_t height) {
  pugi::xml_node shape_properties = shape.append_child("p:spPr");
  write_transform(shape_properties, x, y, width, height);
  pugi::xml_node geometry = shape_properties.append_child("a:prstGeom");
  geometry.append_attribute("prst").set_value("rect");
  geometry.append_child("a:avLst");
  return shape_properties;
}

/// Reads into @p result how the outline of @p shape is drawn: its `a:ln`, else
/// what its `p:style` names of the theme, whose widths are not modelled.
/// Without a colour neither line nor fill is drawn.
void read_outline_style(const pugi::xml_node shape,
                        const ColorScheme *color_scheme, GraphicStyle &result) {
  const Color none(0, 0, 0, 0);
  const pugi::xml_node style = shape.child("p:style");
  const auto themed = [&](const char *name) {
    const pugi::xml_node reference = style.child(name);
    return reference.attribute("idx").as_uint(0) == 0
               ? none
               : read_drawing_color(reference, color_scheme).value_or(none);
  };
  const pugi::xml_node line = shape.child("p:spPr").child("a:ln");
  result.stroke_color =
      line.child("a:noFill")
          ? none
          : read_drawing_color(line.child("a:solidFill"), color_scheme)
                .value_or(themed("a:lnRef"));
  result.stroke_width = read_emus_attribute(line.attribute("w"));
  result.stroke_cap = read_line_cap_attribute(line.attribute("cap"));
  if (!result.fill_color.has_value()) {
    result.fill_color = themed("a:fillRef");
  }
}

/// Appends to @p non_visual the `p:cNvPr` of shape @p id named @p name.
void write_shape_name(pugi::xml_node non_visual, const std::uint32_t id,
                      const char *name) {
  pugi::xml_node properties = non_visual.append_child("p:cNvPr");
  properties.append_attribute("id").set_value(id);
  properties.append_attribute("name").set_value(
      (name + std::string(" ") + std::to_string(id - 1)).c_str());
}

/// Fills @p shape as a text box with one empty paragraph and no fill, @p id
/// on its slide, at @p x and @p y and @p width by @p height EMUs.
void write_text_box(pugi::xml_node shape, const std::uint32_t id,
                    const std::int64_t x, const std::int64_t y,
                    const std::int64_t width, const std::int64_t height) {
  pugi::xml_node non_visual = shape.append_child("p:nvSpPr");
  write_shape_name(non_visual, id, "TextBox");
  non_visual.append_child("p:cNvSpPr").append_attribute("txBox").set_value("1");
  non_visual.append_child("p:nvPr");

  write_shape_properties(shape, x, y, width, height).append_child("a:noFill");

  pugi::xml_node body = shape.append_child("p:txBody");
  pugi::xml_node body_properties = body.append_child("a:bodyPr");
  body_properties.append_attribute("wrap").set_value("square");
  body_properties.append_child("a:spAutoFit");
  body.append_child("a:lstStyle");
  body.append_child("a:p");
}

/// Fills @p picture as the picture @p id on its slide showing the part of
/// relationship @p embed, at @p x and @p y and @p width by @p height EMUs.
void write_picture(pugi::xml_node picture, const std::uint32_t id,
                   const std::string &embed, const std::int64_t x,
                   const std::int64_t y, const std::int64_t width,
                   const std::int64_t height) {
  pugi::xml_node non_visual = picture.append_child("p:nvPicPr");
  write_shape_name(non_visual, id, "Picture");
  non_visual.append_child("p:cNvPicPr")
      .append_child("a:picLocks")
      .append_attribute("noChangeAspect")
      .set_value("1");
  non_visual.append_child("p:nvPr");

  pugi::xml_node fill = picture.append_child("p:blipFill");
  pugi::xml_node blip = fill.append_child("a:blip");
  blip.append_attribute("xmlns:r").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
  blip.append_attribute("r:embed").set_value(embed.c_str());
  fill.append_child("a:stretch").append_child("a:fillRect");

  write_shape_properties(picture, x, y, width, height);
}

/// @p slide as a new slide of @p layout: a copy of each of @p placeholders,
/// holding one empty paragraph and inheriting position and text style.
void write_placeholder_slide(
    pugi::xml_document &slide, const pugi::xml_node layout,
    const std::span<const pugi::xml_node> placeholders) {
  pugi::xml_node tree = begin_slide(slide, layout);
  std::uint32_t shape_id = 2;
  for (const pugi::xml_node shape : placeholders) {
    const pugi::xml_node placeholder =
        shape.child("p:nvSpPr").child("p:nvPr").child("p:ph");
    pugi::xml_node copy = tree.append_child("p:sp");
    pugi::xml_node non_visual = copy.append_child("p:nvSpPr");
    pugi::xml_node properties = non_visual.append_child("p:cNvPr");
    properties.append_attribute("id").set_value(shape_id++);
    properties.append_attribute("name").set_value(
        shape.child("p:nvSpPr").child("p:cNvPr").attribute("name").value());
    non_visual.append_child("p:cNvSpPr")
        .append_child("a:spLocks")
        .append_attribute("noGrp")
        .set_value("1");
    pugi::xml_node ph = non_visual.append_child("p:nvPr").append_child("p:ph");
    for (const char *name : {"type", "orient", "sz", "idx"}) {
      if (const pugi::xml_attribute attribute = placeholder.attribute(name)) {
        ph.append_attribute(name).set_value(attribute.value());
      }
    }
    copy.append_child("p:spPr");
    pugi::xml_node body = copy.append_child("p:txBody");
    body.append_child("a:bodyPr");
    body.append_child("a:lstStyle");
    body.append_child("a:p");
  }
}

} // namespace

Document::Document(std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : internal::Document(FileType::office_open_xml_presentation,
                         DocumentType::presentation, std::move(files),
                         encryption_state, std::move(archive)) {
  m_document_xml = parse_part(*m_files, AbsPath("/ppt/presentation.xml"));

  // Only the parts the slide-id list names: a package may relate anything at
  // all to the presentation, and a Google Slides export relates a protobuf.
  m_relations = parse_relationships(*m_files, AbsPath("/ppt/presentation.xml"));
  const Relations &relations = m_relations;
  std::vector<AbsPath> slides;
  for (const pugi::xml_node slide_id : m_document_xml.document_element()
                                           .child("p:sldIdLst")
                                           .children("p:sldId")) {
    const std::string id = slide_id.attribute("r:id").value();
    AbsPath slide_path =
        resolve_part_path(AbsPath("/ppt/presentation.xml"), relations.at(id));
    m_slides_xml[id] = parse_part(*m_files, slide_path);
    m_slide_ids_by_path[slide_path] = id;
    slides.push_back(std::move(slide_path));
  }

  // ECMA-376 default slide size when p:sldSz is absent.
  m_slide_layout.width = Measure("10 in");
  m_slide_layout.height = Measure("7.5 in");
  if (const pugi::xml_node slide_size =
          m_document_xml.document_element().child("p:sldSz")) {
    if (const std::optional<Measure> width =
            read_emus_attribute(slide_size.attribute("cx"));
        width.has_value()) {
      m_slide_layout.width = width;
    }
    if (const std::optional<Measure> height =
            read_emus_attribute(slide_size.attribute("cy"));
        height.has_value()) {
      m_slide_layout.height = height;
    }
  }

  const ParseContext parse_context(m_slides_xml);
  m_root_element = parse_tree(m_element_registry, parse_context,
                              m_document_xml.document_element());

  load_slide_styles_(slides);
  load_slide_layouts_();

  set_adapters_(create_adapters(*this, m_element_registry));
  link_lists(*this, m_element_registry, m_root_element);
}

bool Document::is_editable() const noexcept { return true; }

namespace {

/// `p:transition`, also where PowerPoint 2010 wraps it in
/// `mc:AlternateContent` for its own `p14:dur`.
std::optional<SlideTransition> read_transition(const pugi::xml_node slide) {
  const pugi::xml_node alternate = slide.child("mc:AlternateContent");
  pugi::xml_node transition = slide.child("p:transition");
  if (!transition) {
    transition = alternate.child("mc:Choice").child("p:transition");
  }
  if (!transition) {
    transition = alternate.child("mc:Fallback").child("p:transition");
  }
  if (!transition) {
    return std::nullopt;
  }

  const std::string_view speed = transition.attribute("spd").value();
  double duration = speed == "slow" ? 1 : speed == "med" ? 0.75 : 0.5;
  if (const pugi::xml_attribute exact = transition.attribute("p14:dur")) {
    duration = exact.as_double() / 1000;
  }

  // the first element child names the effect; a transition without one is a
  // cut that may still go on by itself
  pugi::xml_node effect = transition.first_child();
  while (effect && (effect.type() != pugi::node_element ||
                    std::string_view(effect.name()) == "p:sndAc" ||
                    std::string_view(effect.name()) == "p:extLst")) {
    effect = effect.next_sibling();
  }
  const std::string_view name = effect ? effect.name() : "";
  SlideTransitionEffect kind = SlideTransitionEffect::cut;
  if (effect) {
    if (name == "p:push") {
      kind = SlideTransitionEffect::push;
    } else if (name == "p:wipe") {
      kind = SlideTransitionEffect::wipe;
    } else if (name == "p:cover") {
      kind = SlideTransitionEffect::cover;
    } else if (name == "p:pull") {
      kind = SlideTransitionEffect::uncover;
    } else if (name == "p:split") {
      kind = SlideTransitionEffect::split;
    } else if (name == "p:zoom") {
      kind = SlideTransitionEffect::zoom;
    } else if (name == "p:circle") {
      kind = SlideTransitionEffect::circle;
    } else if (name == "p:diamond") {
      kind = SlideTransitionEffect::diamond;
    } else if (name == "p:wheel") {
      kind = SlideTransitionEffect::wheel;
    } else if (name == "p:wedge") {
      kind = SlideTransitionEffect::wedge;
    } else {
      // a fade, and every effect a browser is not asked to draw
      kind = SlideTransitionEffect::fade;
    }
  }

  SlideTransition result(kind, duration);
  if (kind == SlideTransitionEffect::wheel) {
    // four where it states none; PowerPoint offers up to eight
    result = result.with_blades(
        std::clamp(effect.attribute("spokes").as_uint(4), 1U, 8U));
  }
  if (const pugi::xml_attribute after = transition.attribute("advTm")) {
    result = result.with_advance_after(after.as_double() / 1000);
  }
  if (kind == SlideTransitionEffect::push ||
      kind == SlideTransitionEffect::wipe ||
      kind == SlideTransitionEffect::cover ||
      kind == SlideTransitionEffect::uncover) {
    const std::string_view direction = effect.attribute("dir").value();
    result = result.with_direction(direction == "r"   ? MotionDirection::right
                                   : direction == "u" ? MotionDirection::up
                                   : direction == "d" ? MotionDirection::down
                                                      : MotionDirection::left);
  }
  return result;
}

} // namespace

namespace {

/// A build as `p:timing` states it, its target still a node: a shape, or an
/// `a:p` of one where @p paragraph.
struct ReadAnimation {
  std::uint32_t step{0};
  AnimationKind kind{AnimationKind::entrance};
  AnimationEffect effect{AnimationEffect::appear};
  std::optional<MotionDirection> direction;
  double delay{0};
  double duration{0};
  pugi::xml_node target;
  bool paragraph{false};
};

/// The milliseconds of the first `p:cond` of @p time_node that states a
/// number, 0 where none does.
double condition_delay(const pugi::xml_node time_node) {
  for (const pugi::xml_node condition :
       time_node.child("p:stCondLst").children("p:cond")) {
    if (const std::string_view delay = condition.attribute("delay").value();
        !delay.empty() && delay != "indefinite") {
      return condition.attribute("delay").as_double();
    }
  }
  return 0;
}

/// The direction of a fly or wipe that comes in from, or goes out to, the
/// sides `presetSubtype` names: 1 top, 2 right, 4 bottom, 8 left.
std::optional<MotionDirection> preset_direction(const std::uint32_t subtype,
                                                const bool entrance) {
  if ((subtype & 1U) != 0) {
    return entrance ? MotionDirection::down : MotionDirection::up;
  }
  if ((subtype & 2U) != 0) {
    return entrance ? MotionDirection::left : MotionDirection::right;
  }
  if ((subtype & 4U) != 0) {
    return entrance ? MotionDirection::up : MotionDirection::down;
  }
  if ((subtype & 8U) != 0) {
    return entrance ? MotionDirection::right : MotionDirection::left;
  }
  return std::nullopt;
}

/// The shape of @p slide that @p target, a `p:spTgt`, names, or the
/// paragraph of it its `p:pRg` names.
pugi::xml_node animation_target(const pugi::xml_node slide,
                                const pugi::xml_node target) {
  const std::string_view id = target.attribute("spid").value();
  const pugi::xml_node properties =
      slide.child("p:cSld")
          .child("p:spTree")
          .find_node([id](const pugi::xml_node node) {
            return std::string_view(node.name()) == "p:cNvPr" &&
                   std::string_view(node.attribute("id").value()) == id;
          });
  // `p:sp/p:nvSpPr/p:cNvPr`, likewise for pictures and graphic frames
  const pugi::xml_node shape = properties.parent().parent();
  const pugi::xml_node range = target.child("p:txEl").child("p:pRg");
  if (!shape || !range) {
    return shape;
  }
  std::uint32_t index = range.attribute("st").as_uint();
  for (const pugi::xml_node paragraph :
       shape.child("p:txBody").children("a:p")) {
    if (index-- == 0) {
      return paragraph;
    }
  }
  return {};
}

/// The build @p effect of @p slide, a `p:cTn` with a `presetClass`, which
/// starts @p delay seconds into step @p step.
std::optional<ReadAnimation> read_animation(const pugi::xml_node slide,
                                            const pugi::xml_node effect,
                                            const std::uint32_t step,
                                            const double delay) {
  const pugi::xml_node target_node =
      effect.find_node([](const pugi::xml_node node) {
        return std::string_view(node.name()) == "p:spTgt";
      });
  ReadAnimation result;
  result.target = animation_target(slide, target_node);
  if (!result.target) {
    return std::nullopt;
  }
  result.paragraph = std::string_view(result.target.name()) == "a:p";
  result.step = step;
  result.delay = delay + condition_delay(effect) / 1000;

  const std::string_view preset_class = effect.attribute("presetClass").value();
  result.kind = preset_class == "entr"   ? AnimationKind::entrance
                : preset_class == "exit" ? AnimationKind::exit
                                         : AnimationKind::emphasis;
  if (result.kind != AnimationKind::emphasis) {
    switch (effect.attribute("presetID").as_uint()) {
    case 2:
      result.effect = AnimationEffect::fly;
      break;
    case 10:
      result.effect = AnimationEffect::fade;
      break;
    case 16:
      result.effect = AnimationEffect::split;
      break;
    case 22:
      result.effect = AnimationEffect::wipe;
      break;
    case 23:
    case 53:
      result.effect = AnimationEffect::zoom;
      break;
    default:
      break;
    }
  }
  if (result.effect == AnimationEffect::fly ||
      result.effect == AnimationEffect::wipe) {
    result.direction =
        preset_direction(effect.attribute("presetSubtype").as_uint(),
                         result.kind == AnimationKind::entrance);
  }
  // the effect lasts until its last behaviour ends
  for (const pugi::xpath_node behaviour : effect.select_nodes(".//p:cTn")) {
    const pugi::xml_node node = behaviour.node();
    if (const pugi::xml_attribute duration = node.attribute("dur");
        duration && std::string_view(duration.value()) != "indefinite") {
      result.duration =
          std::max(result.duration,
                   (condition_delay(node) + duration.as_double()) / 1000);
    }
  }
  return result;
}

/// The builds of @p slide's main sequence in the order they play. A click
/// group is a step; a group that starts with the slide or the one before
/// plays in the step it follows. PowerPoint writes each sub-group's delay
/// with the durations before it already added.
std::vector<ReadAnimation> read_animations(const pugi::xml_node slide) {
  std::vector<ReadAnimation> result;
  pugi::xml_node main;
  for (const pugi::xpath_node node :
       slide.select_nodes("p:timing/p:tnLst/p:par/p:cTn/p:childTnLst/p:seq/"
                          "p:cTn[@nodeType='mainSeq']")) {
    main = node.node();
  }
  std::uint32_t step = 0;
  for (const pugi::xml_node group :
       main.child("p:childTnLst").children("p:par")) {
    const pugi::xml_node group_time = group.child("p:cTn");
    const bool automatic =
        group_time.child("p:stCondLst")
            .find_child_by_attribute("p:cond", "evt", "onBegin");
    if (!automatic) {
      ++step;
    }
    for (const pugi::xml_node sub_group :
         group_time.child("p:childTnLst").children("p:par")) {
      const pugi::xml_node sub_time = sub_group.child("p:cTn");
      const double delay = condition_delay(sub_time) / 1000;
      for (const pugi::xml_node effect :
           sub_time.child("p:childTnLst").children("p:par")) {
        if (std::optional<ReadAnimation> animation =
                read_animation(slide, effect.child("p:cTn"), step, delay);
            animation.has_value()) {
          result.push_back(*animation);
        }
      }
    }
  }
  return result;
}

} // namespace

std::vector<abstract::EmbeddedFont> Document::embedded_fonts() const {
  std::vector<abstract::EmbeddedFont> result;
  const AbsPath presentation("/ppt/presentation.xml");
  for (const pugi::xml_node font : m_document_xml.document_element()
                                       .child("p:embeddedFontLst")
                                       .children("p:embeddedFont")) {
    for (const auto &[name, weight, style] :
         {std::tuple{"p:regular", FontWeight::normal, FontStyle::normal},
          std::tuple{"p:bold", FontWeight::bold, FontStyle::normal},
          std::tuple{"p:italic", FontWeight::normal, FontStyle::italic},
          std::tuple{"p:boldItalic", FontWeight::bold, FontStyle::italic}}) {
      const auto target =
          m_relations.find(font.child(name).attribute("r:id").value());
      if (target == m_relations.end()) {
        continue;
      }
      const AbsPath path = resolve_part_path(presentation, target->second);
      if (!m_files->is_file(path)) {
        continue;
      }
      std::optional<std::string> data = embedded_open_type_font(
          util::stream::read(*m_files->open(path)->stream()));
      if (!data.has_value()) {
        continue;
      }
      result.push_back(
          {.family = font.child("p:font").attribute("typeface").value(),
           .weight = weight,
           .style = style,
           .name = path.string(),
           .file = std::make_shared<MemoryFile>(std::move(*data))});
    }
  }
  return result;
}

bool Document::is_savable(const bool encrypted) const noexcept {
  return encrypted || !is_decrypted();
}

void Document::save(std::ostream &out) const {
  if (!is_savable(false)) {
    throw UnsupportedOperation();
  }
  write_package_(out);
}

void Document::save(std::ostream &out, const char *password) const {
  crypto::save_encrypted(out, password, [this](std::ostream &package) {
    write_package_(package);
  });
}

/// Only the slides are re-serialised; everything else is copied through as
/// bytes, so a part we never parsed survives untouched.
void Document::write_package_(std::ostream &out) const {
  // TODO this would decrypt/inflate and encrypt/deflate again
  zip::ZipArchive archive;

  const auto write = [&](const AbsPath &path, const pugi::xml_document &xml,
                         const bool declaration) {
    std::stringstream content;
    if (declaration) {
      // pugixml is never asked to parse the declaration, so it writes none
      content << R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>)";
    }
    xml::print_document(xml, content);
    archive.insert_file(std::end(archive), path.rebase(AbsPath("/")),
                        std::make_shared<MemoryFile>(content.str()));
  };

  const WithoutRemoved without = without_removed_slides_();
  const auto left_out = [&](const AbsPath &path) {
    return std::ranges::contains(without.left_out, path);
  };
  // a part a removed slide changed is written from its copy
  const auto written = [&](const AbsPath &path,
                           const pugi::xml_document &xml) -> auto & {
    const auto copied = without.copies.find(path);
    return copied != without.copies.end() ? copied->second : xml;
  };

  for (const auto &[path, id] : m_slide_ids_by_path) {
    if (!left_out(path)) {
      write(path, written(path, m_slides_xml.at(id)), false);
    }
  }
  for (const auto &[path, xml] : m_written_parts) {
    if (!left_out(path)) {
      write(path, written(path, xml), true);
    }
  }
  for (const auto &[path, data] : added_files_()) {
    archive.insert_file(std::end(archive), path.rebase(AbsPath("/")),
                        std::make_shared<MemoryFile>(data));
  }
  if (m_presentation_changed) {
    write(AbsPath("/ppt/presentation.xml"),
          written(AbsPath("/ppt/presentation.xml"), m_document_xml), true);
  }
  for (const auto &[path, xml] : without.copies) {
    if (!m_slide_ids_by_path.contains(path) &&
        !m_written_parts.contains(path) &&
        path != AbsPath("/ppt/presentation.xml")) {
      write(path, xml, true);
    }
  }

  for (auto walker = m_files->file_walker(AbsPath("/")); !walker->end();
       walker->next()) {
    const AbsPath &abs_path = walker->path();
    if (m_slide_ids_by_path.contains(abs_path) ||
        m_written_parts.contains(abs_path) ||
        (m_presentation_changed &&
         abs_path == AbsPath("/ppt/presentation.xml")) ||
        without.copies.contains(abs_path) || left_out(abs_path)) {
      continue;
    }
    const RelPath rel_path = abs_path.rebase(AbsPath("/"));
    if (walker->is_directory()) {
      archive.insert_directory(std::end(archive), rel_path);
      continue;
    }
    archive.insert_file(std::end(archive), rel_path, m_files->open(abs_path));
  }

  archive.save(out);
}

/// slide → layout → master → theme; the master's `p:clrMap` says which slot
/// each name stands for.
void Document::load_slide_styles_(const std::vector<AbsPath> &slides) {
  if (m_root_element == null_element_id) {
    return;
  }

  // `parse_presentation_children` appends one slide per `p:sldId`, so the
  // root's children carry the same order `slides` was built in.
  ElementIdentifier slide_id =
      m_element_registry.element_at(m_root_element).first_child_id;
  for (const AbsPath &slide_path : slides) {
    if (slide_id == null_element_id) {
      break;
    }
    const ElementIdentifier current_id = slide_id;
    const pugi::xml_node slide_node =
        m_element_registry.element_at(current_id).node;
    slide_id = m_element_registry.element_at(current_id).next_sibling_id;

    const std::optional<AbsPath> layout_path =
        parse_relationship_target(*m_files, slide_path, "slideLayout");
    const LayoutStyle no_layout;
    const LayoutStyle &layout_style =
        layout_path.has_value() ? m_layout_styles.get(*m_files, *layout_path)
                                : no_layout;
    if (layout_style.layout) {
      m_slide_styles[current_id] = &layout_style;
    }

    const ColorScheme *color_scheme = layout_style.theme == nullptr
                                          ? nullptr
                                          : &layout_style.theme->color_scheme;
    std::optional<Color> background = layout_style.background;
    if (const std::optional<std::optional<Color>> stated =
            read_background_color(slide_node, color_scheme);
        stated.has_value()) {
      background = *stated;
    }
    if (background.has_value()) {
      m_slide_backgrounds[current_id] = *background;
    }
  }
}

std::optional<AbsPath> Document::slide_path_(const pugi::xml_node node) const {
  for (const auto &[slide_id, xml] : m_slides_xml) {
    if (xml == node.root()) {
      return resolve_part_path(AbsPath("/ppt/presentation.xml"),
                               m_relations.at(slide_id));
    }
  }
  return std::nullopt;
}

std::optional<AbsPath>
Document::slide_related_part(const pugi::xml_node node,
                             const std::string &id) const {
  const std::optional<AbsPath> slide = slide_path_(node);
  if (!slide.has_value()) {
    return std::nullopt;
  }
  // relationships the editor wrote are kept in memory
  const auto written = m_written_parts.find(relationships_path(*slide));
  const Relations relations = written != m_written_parts.end()
                                  ? parse_relationships(written->second)
                                  : parse_relationships(*m_files, *slide);
  if (const auto target = relations.find(id); target != relations.end()) {
    return resolve_part_path(*slide, target->second);
  }
  return std::nullopt;
}

pugi::xml_node Document::written_part_(const AbsPath &path) {
  if (const auto it = m_written_parts.find(path); it != m_written_parts.end()) {
    return it->second.document_element();
  }
  if (!m_files->is_file(path)) {
    return {};
  }
  pugi::xml_document &xml = m_written_parts[path];
  xml = parse_part(*m_files, path);
  return xml.document_element();
}

void Document::load_slide_layouts_() {
  const AbsPath presentation_path("/ppt/presentation.xml");
  const auto new_xml = [&]() -> pugi::xml_document & {
    return *m_layouts_xml.emplace_back(std::make_unique<pugi::xml_document>());
  };
  const auto register_slide = [&](const pugi::xml_document &xml,
                                  const LayoutStyle &style) {
    const ElementIdentifier id = parse_tree(
        m_element_registry, ParseContext(m_slides_xml), xml.document_element());
    m_slide_styles[id] = &style;
    if (style.background.has_value()) {
      m_slide_backgrounds[id] = *style.background;
    }
    link_lists(*this, m_element_registry, id);
    return id;
  };

  std::vector<std::string> names;
  for (const pugi::xml_node master_id : m_document_xml.document_element()
                                            .child("p:sldMasterIdLst")
                                            .children("p:sldMasterId")) {
    const auto master_target =
        m_relations.find(master_id.attribute("r:id").value());
    if (master_target == m_relations.end()) {
      continue;
    }
    const AbsPath master_path =
        resolve_part_path(presentation_path, master_target->second);
    const pugi::xml_node master = m_layout_styles.part(*m_files, master_path);
    if (!master) {
      continue;
    }
    const Relations master_relations =
        parse_relationships(*m_files, master_path);
    for (const pugi::xml_node layout_id :
         master.child("p:sldLayoutIdLst").children("p:sldLayoutId")) {
      const auto layout_target =
          master_relations.find(layout_id.attribute("r:id").value());
      if (layout_target == master_relations.end()) {
        continue;
      }
      AbsPath layout_path =
          resolve_part_path(master_path, layout_target->second);
      const LayoutStyle &style = m_layout_styles.get(*m_files, layout_path);
      if (!style.layout) {
        continue;
      }
      std::string name = style.layout.child("p:cSld").attribute("name").value();
      if (name.empty()) {
        name = "Layout " + std::to_string(names.size() + 1);
      }
      // a second master often repeats the first one's names
      const auto count = std::ranges::count_if(names, [&](const auto &taken) {
        return taken == name || taken.starts_with(name + " (");
      });
      if (count > 0) {
        name += " (" + std::to_string(count + 1) + ")";
      }

      // [ECMA-376] 19.7.15 `ST_SlideLayoutType`: a title and an object
      if (!m_usual_slide_layout.has_value() &&
          std::string_view(style.layout.attribute("type").value()) == "obj") {
        m_usual_slide_layout =
            static_cast<std::uint32_t>(m_slide_layouts.size());
      }

      pugi::xml_document &xml = new_xml();
      write_placeholder_slide(xml, style.layout,
                              text_placeholders(style.layout, style.master));
      xml.document_element().child("p:cSld").append_attribute("name").set_value(
          name.c_str());
      m_slide_layouts.emplace_back(register_slide(xml, style),
                                   std::move(layout_path));
      names.push_back(std::move(name));
    }
  }

  if (m_slide_layouts.empty()) {
    return;
  }
  const LayoutStyle &style = *m_slide_styles.at(m_slide_layouts.front().first);
  pugi::xml_document &xml = new_xml();
  write_text_box(begin_slide(xml, style.layout).append_child("p:sp"), 2, 0, 0,
                 0, 0);
  m_text_box_layout =
      m_element_registry.element_at(register_slide(xml, style)).first_child_id;
}

std::vector<ElementIdentifier> Document::slide_layouts() const {
  return std::ranges::to<std::vector<ElementIdentifier>>(
      std::views::keys(m_slide_layouts));
}

std::optional<std::uint32_t> Document::usual_slide_layout() const {
  return m_usual_slide_layout;
}

ElementIdentifier Document::text_box_layout() const {
  return m_text_box_layout;
}

ElementIdentifier Document::insert_slide(const std::uint32_t index,
                                         const std::uint32_t layout) {
  const AbsPath presentation_path("/ppt/presentation.xml");
  const auto &[layout_id, layout_path] = m_slide_layouts.at(layout);
  pugi::xml_node relationships =
      written_part_(AbsPath("/ppt/_rels/presentation.xml.rels"));
  pugi::xml_node types = written_part_(AbsPath("/[Content_Types].xml"));
  if (!relationships || !types) {
    throw UnsupportedOperation();
  }

  std::string file_name;
  std::string target;
  AbsPath slide_path("/");
  for (std::uint32_t number = 1;; ++number) {
    file_name = "slide" + std::to_string(number) + ".xml";
    target = "slides/" + file_name;
    slide_path = resolve_part_path(presentation_path, target);
    if (!m_files->is_file(slide_path) &&
        !m_slide_ids_by_path.contains(slide_path)) {
      break;
    }
  }

  std::string id;
  for (std::uint32_t number = 1;; ++number) {
    id = "rId" + std::to_string(number);
    if (!relationships.find_child_by_attribute("Relationship", "Id",
                                               id.c_str()) &&
        !m_slides_xml.contains(id)) {
      break;
    }
  }
  pugi::xml_node relationship = relationships.append_child("Relationship");
  relationship.append_attribute("Id").set_value(id.c_str());
  relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "slide");
  relationship.append_attribute("Target").set_value(target.c_str());
  m_relations[id] = target;

  pugi::xml_node type = types.append_child("Override");
  type.append_attribute("PartName").set_value(slide_path.string().c_str());
  type.append_attribute("ContentType")
      .set_value("application/vnd.openxmlformats-officedocument.presentationml."
                 "slide+xml");

  const RelPath layout_target = layout_path.rebase(slide_path.parent());
  pugi::xml_document &slide_relationships = m_written_parts[resolve_part_path(
      presentation_path, "slides/_rels/" + file_name + ".rels")];
  pugi::xml_node slide_relationships_root =
      slide_relationships.append_child("Relationships");
  slide_relationships_root.append_attribute("xmlns").set_value(
      "http://schemas.openxmlformats.org/package/2006/relationships");
  pugi::xml_node layout_relationship =
      slide_relationships_root.append_child("Relationship");
  layout_relationship.append_attribute("Id").set_value("rId1");
  layout_relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "slideLayout");
  layout_relationship.append_attribute("Target").set_value(
      layout_target.string().c_str());

  pugi::xml_document &slide = m_slides_xml[id];
  m_slide_ids_by_path[slide_path] = id;
  slide.append_copy(m_element_registry.element_at(layout_id).node)
      .child("p:cSld")
      .remove_attribute("name");

  // [ECMA-376] 19.2.1.33: a slide id is at least 256 and unique
  pugi::xml_node root = m_document_xml.document_element();
  pugi::xml_node list = root.child("p:sldIdLst");
  if (!list) {
    pugi::xml_node after = root.child("p:handoutMasterIdLst");
    if (!after) {
      after = root.child("p:notesMasterIdLst");
    }
    if (!after) {
      after = root.child("p:sldMasterIdLst");
    }
    list = root.insert_child_after("p:sldIdLst", after);
  }
  std::uint32_t slide_number = 255;
  std::vector<pugi::xml_node> entries;
  for (const pugi::xml_node entry : list.children("p:sldId")) {
    slide_number = std::max(slide_number, entry.attribute("id").as_uint());
    entries.push_back(entry);
  }
  pugi::xml_node entry =
      index < entries.size()
          ? list.insert_child_before("p:sldId", entries[index])
          : list.append_child("p:sldId");
  entry.append_attribute("id").set_value(slide_number + 1);
  entry.append_attribute("r:id").set_value(id.c_str());
  m_presentation_changed = true;

  const ElementIdentifier slide_id = parse_tree(
      m_element_registry, ParseContext(m_slides_xml), slide.document_element());
  ElementIdentifier before =
      m_element_registry.element_at(m_root_element).first_child_id;
  for (std::uint32_t i = 0; i < index && before != null_element_id; ++i) {
    before = m_element_registry.element_at(before).next_sibling_id;
  }
  if (before != null_element_id) {
    m_element_registry.insert_sibling_before(before, slide_id);
  } else {
    m_element_registry.append_child(m_root_element, slide_id);
  }

  m_slide_styles[slide_id] = m_slide_styles.at(layout_id);
  if (const auto background = m_slide_backgrounds.find(layout_id);
      background != m_slide_backgrounds.end()) {
    m_slide_backgrounds[slide_id] = background->second;
  }
  link_lists(*this, m_element_registry, slide_id);
  return slide_id;
}

std::string
Document::slide_relationship_id_(const ElementIdentifier slide_id) const {
  const pugi::xml_node node = m_element_registry.element_at(slide_id).node;
  for (const auto &[id, xml] : m_slides_xml) {
    if (xml.document_element() == node) {
      return id;
    }
  }
  throw UnsupportedOperation();
}

namespace {

/// [MS-PPTX] 2.3.17 `p14:sectionLst`, in the extension list of the
/// presentation; null where it states no sections.
pugi::xml_node section_list(const pugi::xml_node presentation) {
  for (const pugi::xml_node extension :
       presentation.child("p:extLst").children("p:ext")) {
    if (const pugi::xml_node list = extension.child("p14:sectionLst")) {
      return list;
    }
  }
  return {};
}

/// The `p14:sldId` of the slide numbered @p number in a section.
pugi::xml_node section_entry(const pugi::xml_node sections,
                             const std::string &number) {
  for (const pugi::xml_node section : sections.children("p14:section")) {
    if (const pugi::xml_node entry =
            section.child("p14:sldIdLst")
                .find_child_by_attribute("p14:sldId", "id", number.c_str())) {
      return entry;
    }
  }
  return {};
}

/// Removes recognised uses of a relationship; reports any use left behind.
bool remove_slide_reference(const pugi::xml_node node,
                            const std::string_view id, bool &used) {
  for (const pugi::xml_attribute attribute : node.attributes()) {
    const std::string_view name = attribute.name();
    const auto colon = name.find(':');
    if (attribute.value() != id || colon == std::string_view::npos) {
      continue;
    }
    const std::string declaration =
        "xmlns:" + std::string(name.substr(0, colon));
    pugi::xml_node scope = node;
    while (scope && !scope.attribute(declaration.c_str())) {
      scope = scope.parent();
    }
    if (std::string_view(scope.attribute(declaration.c_str()).value()) !=
        "http://schemas.openxmlformats.org/officeDocument/2006/relationships") {
      continue;
    }
    const std::string_view tag = node.name();
    const bool link = tag == "a:hlinkClick" || tag == "a:hlinkMouseOver";
    const bool outline =
        tag == "p:sld" &&
        std::string_view(node.parent().name()) == "p:sldLst" &&
        std::string_view(node.parent().parent().name()) == "p:outlineViewPr" &&
        std::string_view(node.parent().parent().parent().name()) == "p:viewPr";
    if (name.substr(colon + 1) == "id" && (link || outline)) {
      node.parent().remove_child(node);
      return true;
    }
    used = true;
    return false;
  }
  bool changed = false;
  for (pugi::xml_node child = node.first_child(); child;) {
    const pugi::xml_node next = child.next_sibling();
    changed = remove_slide_reference(child, id, used) || changed;
    child = next;
  }
  return changed;
}

} // namespace

pugi::xml_node Document::copy_part_(const AbsPath &path,
                                    WithoutRemoved &parts) const {
  if (const auto copied = parts.copies.find(path);
      copied != parts.copies.end()) {
    return copied->second.document_element();
  }
  pugi::xml_document copy;
  if (const auto slide = m_slide_ids_by_path.find(path);
      slide != m_slide_ids_by_path.end()) {
    copy.reset(m_slides_xml.at(slide->second));
  } else if (path == AbsPath("/ppt/presentation.xml")) {
    copy.reset(m_document_xml);
  } else if (const auto written = m_written_parts.find(path);
             written != m_written_parts.end()) {
    copy.reset(written->second);
  } else if (m_files->is_file(path)) {
    try {
      copy = parse_part(*m_files, path);
    } catch (const NoXmlFile &) {
      return {};
    }
  } else {
    return {};
  }
  return parts.copies.emplace(path, std::move(copy))
      .first->second.document_element();
}

void Document::cut_slide_references_(const AbsPath &slide,
                                     const std::optional<AbsPath> &notes,
                                     WithoutRemoved &parts) const {
  const auto read = [&](const AbsPath &path, pugi::xml_document &xml) {
    if (const auto it = m_written_parts.find(path);
        it != m_written_parts.end()) {
      return it->second.document_element();
    }
    if (const auto loaded = m_slide_ids_by_path.find(path);
        loaded != m_slide_ids_by_path.end()) {
      return m_slides_xml.at(loaded->second).document_element();
    }
    if (m_files->is_file(path)) {
      try {
        xml = parse_part(*m_files, path);
        return xml.document_element();
      } catch (const NoXmlFile &) {
        return pugi::xml_node();
      }
    }
    return pugi::xml_node();
  };
  const auto is_relationships = [](const AbsPath &path) {
    return path.basename().ends_with(".rels") &&
           path.parent().basename() == "_rels";
  };
  std::vector<AbsPath> paths;
  for (const auto &[path, xml] : m_written_parts) {
    if (is_relationships(path)) {
      paths.push_back(path);
    }
  }
  for (auto walker = m_files->file_walker(AbsPath("/")); !walker->end();
       walker->next()) {
    const AbsPath path = walker->path();
    if (walker->is_file() && is_relationships(path) &&
        !m_written_parts.contains(path)) {
      paths.push_back(path);
    }
  }
  for (const AbsPath &path : paths) {
    const std::string filename = path.basename();
    const AbsPath source = path.parent().parent().join(
        RelPath(filename.substr(0, filename.size() - 5)));
    if (source == slide || (notes.has_value() && source == *notes) ||
        source == AbsPath("/ppt/presentation.xml") ||
        !source.basename().ends_with(".xml") ||
        std::ranges::contains(parts.left_out, source)) {
      continue;
    }
    pugi::xml_document relations_xml;
    const pugi::xml_node relations = read(path, relations_xml);
    // the id of each relationship leading to the slide, and whether it is a
    // hyperlink
    std::vector<std::pair<std::string, bool>> incoming;
    for (const pugi::xml_node relation : relations.children("Relationship")) {
      const std::string_view type = relation.attribute("Type").value();
      const bool hyperlink =
          type == "http://schemas.openxmlformats.org/officeDocument/2006/"
                  "relationships/hyperlink";
      if (std::string_view(relation.attribute("TargetMode").value()) ==
              "External" ||
          (!hyperlink &&
           type != "http://schemas.openxmlformats.org/officeDocument/2006/"
                   "relationships/slide")) {
        continue;
      }
      const AbsPath target =
          resolve_part_path(source, relation.attribute("Target").value());
      if (target == slide || (notes.has_value() && target == *notes)) {
        incoming.emplace_back(relation.attribute("Id").value(), hyperlink);
      }
    }
    if (incoming.empty()) {
      continue;
    }
    pugi::xml_document part_xml;
    const std::string_view name = read(source, part_xml).name();
    if (name != "p:sld" && name != "p:sldLayout" && name != "p:sldMaster" &&
        name != "p:viewPr" && name != "p:notes") {
      continue;
    }
    for (const auto &[id, hyperlink] : incoming) {
      // A notes slide's back-reference is ownership, not a hyperlink.
      if (name == "p:notes" && !hyperlink) {
        continue;
      }
      bool used = false;
      std::ignore = remove_slide_reference(copy_part_(source, parts), id, used);
      if (!used) {
        pugi::xml_node copied = copy_part_(path, parts);
        copied.remove_child(
            copied.find_child_by_attribute("Relationship", "Id", id.c_str()));
      }
    }
  }
}

Document::WithoutRemoved Document::without_removed_slides_() const {
  WithoutRemoved parts;
  for (const RemovedSlide &removed : m_removed_slides) {
    for (const std::optional<AbsPath> &path :
         {std::optional(removed.path), removed.notes}) {
      if (path.has_value()) {
        parts.left_out.push_back(*path);
        parts.left_out.push_back(relationships_path(*path));
      }
    }
  }
  for (const RemovedSlide &removed : m_removed_slides) {
    const pugi::xml_node root =
        copy_part_(AbsPath("/ppt/presentation.xml"), parts);
    if (const pugi::xml_node sections = section_list(root)) {
      if (const pugi::xml_node listed =
              section_entry(sections, removed.number)) {
        listed.parent().remove_child(listed);
      }
    }
    for (const pugi::xml_node show :
         root.child("p:custShowLst").children("p:custShow")) {
      pugi::xml_node slides = show.child("p:sldLst");
      while (const pugi::xml_node shown = slides.find_child_by_attribute(
                 "p:sld", "r:id", removed.relationship_id.c_str())) {
        slides.remove_child(shown);
      }
    }
    pugi::xml_node relationships =
        copy_part_(AbsPath("/ppt/_rels/presentation.xml.rels"), parts);
    relationships.remove_child(relationships.find_child_by_attribute(
        "Relationship", "Id", removed.relationship_id.c_str()));
    pugi::xml_node types = copy_part_(AbsPath("/[Content_Types].xml"), parts);
    for (const std::optional<AbsPath> &path :
         {std::optional(removed.path), removed.notes}) {
      if (path.has_value()) {
        types.remove_child(types.find_child_by_attribute(
            "Override", "PartName", path->string().c_str()));
      }
    }
    cut_slide_references_(removed.path, removed.notes, parts);
  }
  return parts;
}

void Document::remove_slide(const ElementIdentifier slide_id) {
  const AbsPath presentation_path("/ppt/presentation.xml");
  const std::string id = slide_relationship_id_(slide_id);
  pugi::xml_node list = m_document_xml.document_element().child("p:sldIdLst");
  const pugi::xml_node entry =
      list.find_child_by_attribute("p:sldId", "r:id", id.c_str());
  if (!entry) {
    throw UnsupportedOperation();
  }
  const AbsPath slide_path =
      resolve_part_path(presentation_path, m_relations.at(id));
  RemovedSlide removed;
  removed.slide = slide_id;
  removed.relationship_id = id;
  removed.number = entry.attribute("id").value();
  removed.path = slide_path;
  // the notes slide is the slide's alone, and refers back to it
  removed.notes = parse_relationship_target(*m_files, slide_path, "notesSlide");
  removed.entry = xml::parking_of(entry).append_move(entry);
  m_presentation_changed = true;
  m_element_registry.park(slide_id);
  m_removed_slides.push_back(std::move(removed));
}

bool Document::restore_slide(const ElementIdentifier slide_id) {
  const auto found =
      std::ranges::find(m_removed_slides, slide_id, &RemovedSlide::slide);
  if (found == m_removed_slides.end()) {
    return false;
  }
  m_element_registry.unpark(slide_id);
  // where the registry put it back, which slides removed or moved since
  // decide
  std::uint32_t index = 0;
  for (ElementIdentifier id =
           m_element_registry.element_at(m_root_element).first_child_id;
       id != slide_id; id = m_element_registry.element_at(id).next_sibling_id) {
    ++index;
  }
  pugi::xml_node list = m_document_xml.document_element().child("p:sldIdLst");
  pugi::xml_node before = list.child("p:sldId");
  for (std::uint32_t i = 0; i < index && before; ++i) {
    before = before.next_sibling("p:sldId");
  }
  if (before) {
    list.insert_move_before(found->entry, before);
  } else {
    list.append_move(found->entry);
  }
  m_removed_slides.erase(found);
  m_presentation_changed = true;
  return true;
}

void Document::move_slide(const ElementIdentifier slide_id,
                          const std::uint32_t index) {
  pugi::xml_node root = m_document_xml.document_element();
  pugi::xml_node list = root.child("p:sldIdLst");
  std::vector<pugi::xml_node> entries;
  for (const pugi::xml_node entry : list.children("p:sldId")) {
    entries.push_back(entry);
  }
  const pugi::xml_node moved = list.find_child_by_attribute(
      "p:sldId", "r:id", slide_relationship_id_(slide_id).c_str());
  const auto found = std::ranges::find(entries, moved);
  if (!moved || index >= entries.size()) {
    throw UnsupportedOperation();
  }
  const auto from = static_cast<std::uint32_t>(found - entries.begin());
  if (from == index) {
    return;
  }

  std::vector<ElementIdentifier> order;
  for (ElementIdentifier id =
           m_element_registry.element_at(m_root_element).first_child_id;
       id != null_element_id;
       id = m_element_registry.element_at(id).next_sibling_id) {
    order.push_back(id);
  }
  if (order.size() != entries.size()) {
    throw UnsupportedOperation();
  }
  const ElementIdentifier anchor = order[index];
  m_element_registry.unlink_child(slide_id);
  if (index < from) {
    list.insert_move_before(moved, entries[index]);
    m_element_registry.insert_sibling_before(anchor, slide_id);
  } else {
    list.insert_move_after(moved, entries[index]);
    m_element_registry.insert_sibling_after(anchor, slide_id);
  }
  m_presentation_changed = true;

  // PowerPoint repairs sections that do not follow the slide order
  if (const pugi::xml_node sections = section_list(root)) {
    const pugi::xml_node own =
        section_entry(sections, moved.attribute("id").value());
    if (!own) {
      return;
    }
    const pugi::xml_node previous = moved.previous_sibling("p:sldId");
    pugi::xml_node target =
        previous ? section_entry(sections, previous.attribute("id").value())
                 : pugi::xml_node();
    if (target) {
      target.parent().insert_move_after(own, target);
    } else if (pugi::xml_node first =
                   sections.child("p14:section").child("p14:sldIdLst")) {
      first.prepend_move(own);
    }
  }
}

ElementIdentifier Document::insert_text_box(const ElementIdentifier slide_id,
                                            const Measure &x, const Measure &y,
                                            const Measure &width,
                                            const Measure &height) {
  auto [tree, shape_id] = shape_tree_(slide_id);
  // `CT_GroupShape` ends with `p:extLst`
  const pugi::xml_node extensions = tree.child("p:extLst");
  pugi::xml_node shape = extensions
                             ? tree.insert_child_before("p:sp", extensions)
                             : tree.append_child("p:sp");
  write_text_box(shape, shape_id, emus(x), emus(y), emus(width), emus(height));

  const ElementIdentifier frame_id =
      parse_tree(m_element_registry, ParseContext(m_slides_xml), shape);
  m_element_registry.append_child(slide_id, frame_id);
  link_lists(*this, m_element_registry, frame_id);
  return frame_id;
}

ElementIdentifier Document::insert_image(const ElementIdentifier slide_id,
                                         const Measure &x, const Measure &y,
                                         const abstract::NewImage &image) {
  auto [tree, shape_id] = shape_tree_(slide_id);
  const std::optional<AbsPath> slide = slide_path_(tree);
  if (!slide.has_value()) {
    throw UnsupportedOperation();
  }
  pugi::xml_node types = written_part_(AbsPath("/[Content_Types].xml"));
  if (!types) {
    throw UnsupportedOperation();
  }
  const AbsPath relationships_part = relationships_path(*slide);
  pugi::xml_node relationships = written_part_(relationships_part);
  if (!relationships) {
    relationships =
        m_written_parts[relationships_part].append_child("Relationships");
    relationships.append_attribute("xmlns").set_value(
        "http://schemas.openxmlformats.org/package/2006/relationships");
  }

  const std::string extension =
      image.media_type.substr(image.media_type.find('/') + 1);
  const AbsPath media =
      free_path_(AbsPath("/ppt/media"), "odrImage", extension);
  add_file_(media, image.data);
  if (!types.find_child_by_attribute("Default", "Extension",
                                     extension.c_str())) {
    pugi::xml_node type = types.prepend_child("Default");
    type.append_attribute("Extension").set_value(extension.c_str());
    type.append_attribute("ContentType").set_value(image.media_type.c_str());
  }
  std::string relationship_id;
  for (std::uint32_t n = 1; relationship_id.empty() ||
                            relationships.find_child_by_attribute(
                                "Relationship", "Id", relationship_id.c_str());
       ++n) {
    relationship_id = "odrImage" + std::to_string(n);
  }
  pugi::xml_node relationship = relationships.append_child("Relationship");
  relationship.append_attribute("Id").set_value(relationship_id.c_str());
  relationship.append_attribute("Type").set_value(
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
      "image");
  relationship.append_attribute("Target").set_value(
      media.rebase(slide->parent()).string().c_str());

  const pugi::xml_node extensions = tree.child("p:extLst");
  pugi::xml_node picture = extensions
                               ? tree.insert_child_before("p:pic", extensions)
                               : tree.append_child("p:pic");
  write_picture(picture, shape_id, relationship_id, emus(x), emus(y),
                emus(image.width), emus(image.height));

  const ElementIdentifier frame_id =
      parse_tree(m_element_registry, ParseContext(m_slides_xml), picture);
  m_element_registry.append_child(slide_id, frame_id);
  return frame_id;
}

ElementIdentifier Document::insert_stroke(const ElementIdentifier slide_id,
                                          const abstract::NewStroke &stroke) {
  auto [tree, shape_id] = shape_tree_(slide_id);
  const pugi::xml_node extensions = tree.child("p:extLst");
  pugi::xml_node shape = extensions
                             ? tree.insert_child_before("p:sp", extensions)
                             : tree.append_child("p:sp");
  pugi::xml_node non_visual = shape.append_child("p:nvSpPr");
  write_shape_name(non_visual, shape_id, "Freeform");
  non_visual.append_child("p:cNvSpPr");
  non_visual.append_child("p:nvPr");

  const StrokeOutline outline = stroke_outline(stroke.points, emus_per_point);
  pugi::xml_node properties = shape.append_child("p:spPr");
  write_transform(properties, outline.x, outline.y, outline.width,
                  outline.height);
  write_stroke(properties, outline, stroke);

  const ElementIdentifier frame_id =
      parse_tree(m_element_registry, ParseContext(m_slides_xml), shape);
  m_element_registry.append_child(slide_id, frame_id);
  return frame_id;
}

std::pair<pugi::xml_node, std::uint32_t>
Document::shape_tree_(const ElementIdentifier slide_id) const {
  const pugi::xml_node tree =
      m_element_registry.element_at(slide_id).node.child("p:cSld").child(
          "p:spTree");
  if (!tree) {
    throw UnsupportedOperation();
  }
  std::uint32_t shape_id = 1;
  for (const pugi::xpath_node properties : tree.select_nodes(".//p:cNvPr")) {
    shape_id =
        std::max(shape_id, properties.node().attribute("id").as_uint() + 1);
  }
  return {tree, shape_id};
}

const LayoutStyle *
Document::slide_style(const ElementIdentifier element_id) const {
  const auto it = m_slide_styles.find(element_id);
  return it == std::end(m_slide_styles) ? nullptr : it->second;
}

pugi::xml_node Document::default_text_style() const {
  return m_document_xml.document_element().child("p:defaultTextStyle");
}

PageLayout
Document::slide_page_layout(const ElementIdentifier element_id) const {
  PageLayout result = m_slide_layout;
  if (const auto it = m_slide_backgrounds.find(element_id);
      it != std::end(m_slide_backgrounds)) {
    result.background_color = it->second;
  }
  return result;
}

const ElementRegistry &Document::element_registry() const {
  return m_element_registry;
}

namespace {

using TreeEditor = xml::TreeEditor<ElementRegistry>;

/// [ECMA-376] 21.1.2.3.9 `CT_TextCharacterProperties`: the children are a
/// sequence, one fill among them.
constexpr std::array<std::string_view, 22> run_property_order{
    "a:ln",        "a:noFill",    "a:solidFill",  "a:gradFill",
    "a:blipFill",  "a:pattFill",  "a:grpFill",    "a:effectLst",
    "a:effectDag", "a:highlight", "a:uLnTx",      "a:uLn",
    "a:uFillTx",   "a:uFill",     "a:latin",      "a:ea",
    "a:cs",        "a:sym",       "a:hlinkClick", "a:hlinkMouseOver",
    "a:rtl",       "a:extLst"};

constexpr std::array<const char *, 6> fill_names{"a:noFill",   "a:solidFill",
                                                 "a:gradFill", "a:blipFill",
                                                 "a:pattFill", "a:grpFill"};

/// Writes the set fields of @p style into an `a:rPr`: the toggles and the
/// size as attributes, the colour and the highlight as children.
void write_run_properties(pugi::xml_node properties, const TextStyle &style) {
  const auto attribute = [&](const char *name, const std::string &value) {
    xml::set_attribute(properties, name, value.c_str());
  };
  const auto solid = [&](const char *name, const Color &color) {
    xml::insert_in_sequence(properties, name, run_property_order)
        .append_child("a:srgbClr")
        .append_attribute("val")
        .set_value(hex_color(color).c_str());
  };

  if (style.font_weight.has_value()) {
    attribute("b", *style.font_weight == FontWeight::bold ? "1" : "0");
  }
  if (style.font_style.has_value()) {
    attribute("i", *style.font_style == FontStyle::italic ? "1" : "0");
  }
  if (style.font_underline.has_value()) {
    attribute("u", *style.font_underline ? "sng" : "none");
  }
  if (style.font_line_through.has_value()) {
    attribute("strike", *style.font_line_through ? "sngStrike" : "noStrike");
  }
  if (style.font_size.has_value()) {
    attribute("sz",
              std::to_string(std::lround(
                  style.font_size->magnitude_in(KnownUnit::point) * 100.0)));
  }
  // PowerPoint's offsets, in thousandths of a percent
  if (style.font_position.has_value()) {
    attribute("baseline", *style.font_position == FontPosition::super ? "30000"
                          : *style.font_position == FontPosition::sub ? "-25000"
                                                                      : "0");
  }
  if (style.font_name.has_value()) {
    properties.remove_child("a:latin");
    xml::insert_in_sequence(properties, "a:latin", run_property_order)
        .append_attribute("typeface")
        .set_value(style.font_name->c_str());
  }
  if (style.font_color.has_value()) {
    for (const char *name : fill_names) {
      properties.remove_child(name);
    }
    // automatic is the fill the list styles give
    if (style.font_color->alpha != 0) {
      solid("a:solidFill", *style.font_color);
    }
  }
  if (style.background_color.has_value()) {
    // there is no `none`: an absent highlight is none
    properties.remove_child("a:highlight");
    if (style.background_color->alpha != 0) {
      solid("a:highlight", *style.background_color);
    }
  }
}
using xml::NodeSpan;

using AdapterBase = internal::RegistryElementAdapter<
    ElementRegistry, abstract::SlideView, abstract::LineBreakView,
    abstract::ParagraphView, abstract::SpanView, abstract::TextView,
    abstract::LinkView, abstract::BookmarkView, abstract::TableView,
    abstract::TableColumnView, abstract::TableRowView, abstract::TableCellView,
    abstract::FrameView, abstract::ImageView, abstract::ListView,
    abstract::ListItemView, abstract::ParagraphEditor, abstract::TextEditor,
    abstract::FrameEditor>;

class ElementAdapter final : public AdapterBase,
                             public abstract::PresentationView,
                             public abstract::PresentationEditor {
public:
  ElementAdapter(Document &document, ElementRegistry &registry)
      : AdapterBase(registry), m_document(&document) {}

  [[nodiscard]] bool
  element_is_editable(const ElementIdentifier element_id) const override {
    return !has_ancestor_or_self(get_node(element_id), "a:fld");
  }

  [[nodiscard]] ListType
  list_type(const ElementIdentifier element_id) const override {
    const ElementIdentifier paragraph_id = first_paragraph(element_id);
    return paragraph_id != null_element_id &&
                   is_numbered(get_bullet(paragraph_id))
               ? ListType::ordered
               : ListType::unordered;
  }

  /// A drawingml list has no style: its levels are those of the text body's
  /// list styles, and the editor's for a level they leave unmarked.
  [[nodiscard]] std::optional<ListDefinition>
  list_definition(const ElementIdentifier element_id) const override {
    const ElementIdentifier paragraph_id = first_paragraph(element_id);
    if (paragraph_id == null_element_id) {
      return std::nullopt;
    }
    const Bullet fallback = default_bullet(list_type(element_id));
    const std::array<pugi::xml_node, 5> list_styles =
        get_list_styles(paragraph_id);
    std::vector<ListLevel> levels;
    levels.reserve(9);
    for (std::uint32_t level = 0; level < 9; ++level) {
      const Bullet bullet = inherited_bullet(list_styles, level);
      levels.push_back(list_level_of(
          bullet.format == ListNumberFormat::none ? fallback : bullet, level));
    }
    return ListDefinition(fmt::format("txBody:{}", body_of(paragraph_id)),
                          std::move(levels))
        .without_restarts();
  }

  [[nodiscard]] TextStyle list_item_style(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }

  [[nodiscard]] std::string
  list_item_marker(const ElementIdentifier element_id) const override {
    const ElementIdentifier paragraph_id = item_paragraph(element_id);
    return paragraph_id == null_element_id ? "" : get_marker(paragraph_id).text;
  }

  [[nodiscard]] std::optional<std::uint32_t>
  list_item_number(const ElementIdentifier element_id) const override {
    const ElementIdentifier paragraph_id = item_paragraph(element_id);
    return paragraph_id == null_element_id ? std::nullopt
                                           : get_marker(paragraph_id).number;
  }

  [[nodiscard]] std::optional<ListCount>
  list_item_count(const ElementIdentifier element_id) const override {
    const ElementIdentifier paragraph_id = item_paragraph(element_id);
    return paragraph_id == null_element_id ? std::nullopt
                                           : get_marker(paragraph_id).count;
  }

  [[nodiscard]] std::optional<ParagraphList>
  paragraph_list(const ElementIdentifier element_id) const override {
    if (element_type(element_parent(element_id)) != ElementType::list_item) {
      return std::nullopt;
    }
    return ParagraphList(is_numbered(get_bullet(element_id))
                             ? ListType::ordered
                             : ListType::unordered,
                         paragraph_level(get_node(element_id)));
  }

  /// Writes `lvl` and a bullet where the list styles do not give the level
  /// one of the kind, and a hang where the paragraph has none; out of a list,
  /// `a:buNone` where they would give one.
  void paragraph_set_list(const ElementIdentifier element_id,
                          const std::optional<ParagraphList> &list) override {
    if (list.has_value() &&
        (list->has_indent() || list->level() > deepest_level(element_id))) {
      throw UnsupportedOperation();
    }
    // the paragraph's own bullet stays where nothing changes
    if (list == paragraph_list(element_id)) {
      return;
    }
    pugi::xml_node node = get_node(element_id);
    pugi::xml_node properties = node.child("a:pPr");
    if (!properties) {
      properties = node.prepend_child("a:pPr");
    }
    clear_bullet(properties);
    if (!list.has_value()) {
      if (get_inherited_bullet(element_id, paragraph_level(node)).format !=
          ListNumberFormat::none) {
        xml::insert_in_sequence(properties, "a:buNone",
                                paragraph_property_order);
      }
      // the hang the editor wrote goes with the list, an author's stays
      if (const std::uint32_t level = paragraph_level(node);
          properties.attribute("marL").as_llong() == editor_margin(level) &&
          properties.attribute("indent").as_llong() == editor_indent) {
        properties.remove_attribute("marL");
        properties.remove_attribute("indent");
      }
    } else {
      const std::uint32_t level = list->level();
      properties.remove_attribute("lvl");
      if (level > 0) {
        xml::set_attribute(properties, "lvl", std::to_string(level).c_str());
      }
      const Bullet inherited = get_inherited_bullet(element_id, level);
      if (inherited.format == ListNumberFormat::none ||
          is_numbered(inherited) != (list->type() == ListType::ordered)) {
        write_bullet(properties, default_bullet(list->type()), inherited);
      }
      if (const std::optional<Measure> indent =
              get_intermediate_style(element_id).paragraph_style.text_indent;
          !indent.has_value() || indent->magnitude() >= 0) {
        xml::set_attribute(properties, "marL",
                           std::to_string(editor_margin(level)).c_str());
        xml::set_attribute(properties, "indent",
                           std::to_string(editor_indent).c_str());
      }
    }
    if (!properties.first_child() && !properties.first_attribute()) {
      node.remove_child(properties);
    }
    relist(body_of(element_id));
  }

  [[nodiscard]] std::optional<std::uint32_t>
  paragraph_list_start(const ElementIdentifier element_id) const override {
    const std::optional<ListCount> count = get_marker(element_id).count;
    return count.has_value() && count->restarts() &&
                   is_numbered(get_bullet(element_id))
               ? std::optional(count->definition().start())
               : std::nullopt;
  }

  /// Marks every item of the text body at the paragraph's level and of its
  /// kind with @p label.
  void paragraph_set_list_label(const ElementIdentifier element_id,
                                const ListLabel &label) override {
    const Bullet current = get_bullet(element_id);
    const std::uint32_t level = paragraph_level(get_node(element_id));
    if (current.format == ListNumberFormat::none ||
        label.is_bulleted() != (current.format == ListNumberFormat::bullet)) {
      throw UnsupportedOperation();
    }
    if (!label.is_bulleted()) {
      Bullet numbered = current;
      numbered.format = label.number_format();
      if (autonumber_scheme(numbered).empty()) {
        throw UnsupportedOperation();
      }
    }
    const ElementIdentifier body_id = body_of(element_id);
    for (ElementIdentifier id = element_first_child(body_id);
         id != null_element_id; id = next_in(id, body_id)) {
      pugi::xml_node node = get_node(id);
      if (element_type(id) != ElementType::paragraph ||
          paragraph_level(node) != level) {
        continue;
      }
      Bullet bullet = get_bullet(id);
      if (bullet.format == ListNumberFormat::none ||
          is_numbered(bullet) == label.is_bulleted()) {
        continue;
      }
      if (label.is_bulleted()) {
        bullet.glyph = label.bullet();
        bullet.font.clear();
      } else {
        bullet.format = label.number_format();
      }
      pugi::xml_node properties = node.child("a:pPr");
      if (!properties) {
        properties = node.prepend_child("a:pPr");
      }
      clear_bullet(properties);
      write_bullet(properties, bullet,
                   get_inherited_bullet(id, paragraph_level(node)));
    }
  }

  void link_lists(const ElementIdentifier root_id) const {
    std::vector<ElementIdentifier> bodies;
    for (ElementIdentifier id = root_id; id != null_element_id;
         id = next_in(id, root_id)) {
      if (element_type(id) == ElementType::group) {
        bodies.push_back(id);
      }
    }
    for (const ElementIdentifier body_id : bodies) {
      std::vector<ElementIdentifier> run;
      std::optional<bool> numbered;
      const auto wrap = [&] {
        if (run.empty()) {
          return;
        }
        const ElementIdentifier next = element_next_sibling(run.back());
        for (const ElementIdentifier paragraph_id : run) {
          m_registry->unlink_child(paragraph_id);
        }
        const ElementIdentifier list_id =
            ooxml::link_list(*m_registry, run, paragraph_level);
        if (next != null_element_id) {
          m_registry->insert_sibling_before(next, list_id);
        } else {
          m_registry->append_child(body_id, list_id);
        }
        run.clear();
        numbered.reset();
      };
      for (ElementIdentifier id = element_first_child(body_id);
           id != null_element_id; id = element_next_sibling(id)) {
        const Bullet bullet = element_type(id) == ElementType::paragraph
                                  ? get_bullet(id)
                                  : Bullet{};
        if (bullet.format == ListNumberFormat::none) {
          wrap();
          continue;
        }
        // a first-level item of the other kind opens a list of its own
        if (paragraph_level(get_node(id)) == 0) {
          if (numbered.has_value() && *numbered != is_numbered(bullet)) {
            wrap();
          }
          numbered = is_numbered(bullet);
        }
        run.push_back(id);
      }
      wrap();
    }
  }

  [[nodiscard]] std::vector<ElementIdentifier>
  presentation_slide_layouts() const override {
    return m_document->slide_layouts();
  }
  [[nodiscard]] std::optional<std::uint32_t>
  presentation_usual_slide_layout() const override {
    return m_document->usual_slide_layout();
  }
  [[nodiscard]] ElementIdentifier
  presentation_text_box_layout() const override {
    return m_document->text_box_layout();
  }
  [[nodiscard]] ElementIdentifier
  presentation_insert_slide(const std::uint32_t index,
                            const std::uint32_t layout) override {
    return m_document->insert_slide(index, layout);
  }
  void presentation_move_slide(const ElementIdentifier slide,
                               const std::uint32_t index) override {
    m_document->move_slide(slide, index);
  }

  [[nodiscard]] ElementIdentifier
  presentation_insert_text_box(const ElementIdentifier slide, const Measure &x,
                               const Measure &y, const Measure &width,
                               const Measure &height) override {
    if (element_type(slide) != ElementType::slide) {
      throw UnsupportedOperation();
    }
    return m_document->insert_text_box(slide, x, y, width, height);
  }
  [[nodiscard]] ElementIdentifier
  presentation_insert_image(const ElementIdentifier slide, const Measure &x,
                            const Measure &y,
                            const abstract::NewImage &image) override {
    if (element_type(slide) != ElementType::slide) {
      throw UnsupportedOperation();
    }
    return m_document->insert_image(slide, x, y, image);
  }
  ElementIdentifier
  presentation_insert_stroke(const ElementIdentifier slide,
                             const abstract::NewStroke &stroke) override {
    return m_document->insert_stroke(slide, stroke);
  }

  [[nodiscard]] PageLayout
  slide_page_layout(const ElementIdentifier element_id) const override {
    return m_document->slide_page_layout(element_id);
  }
  /// TODO the slide master is not parsed into the tree, so a slide reports
  /// none. What the master paints is missing from the render with it.
  [[nodiscard]] ElementIdentifier slide_master_page(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }
  [[nodiscard]] std::string
  slide_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).child("p:cSld").attribute("name").value();
  }
  [[nodiscard]] bool
  slide_hidden(const ElementIdentifier element_id) const override {
    return !get_node(element_id).attribute("show").as_bool(true);
  }
  [[nodiscard]] std::optional<SlideTransition>
  slide_transition(const ElementIdentifier element_id) const override {
    return read_transition(get_node(element_id));
  }
  [[nodiscard]] std::vector<SlideAnimation>
  slide_animations(const ElementIdentifier element_id) const override {
    std::vector<SlideAnimation> result;
    for (const ReadAnimation &animation :
         read_animations(get_node(element_id))) {
      const ElementIdentifier target = find_element_(
          element_id, animation.target,
          animation.paragraph ? ElementType::paragraph : ElementType::frame);
      if (target != null_element_id) {
        SlideAnimation entry(Element(this, target), animation.step,
                             animation.kind, animation.effect,
                             animation.duration);
        entry = entry.with_delay(animation.delay);
        if (animation.direction.has_value()) {
          entry = entry.with_direction(*animation.direction);
        }
        result.push_back(entry);
      }
    }
    return result;
  }

  [[nodiscard]] TextStyle
  line_break_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] ParagraphStyle
  paragraph_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).paragraph_style;
  }
  [[nodiscard]] TextStyle
  paragraph_text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }
  /// [ECMA-376] 20.1.10.59 `ST_TextAlignType` names no `start` and no `end`,
  /// so those refuse.
  void paragraph_set_style(const ElementIdentifier element_id,
                           const ParagraphStyle &style) override {
    const char *algn = nullptr;
    if (style.text_align.has_value()) {
      switch (*style.text_align) {
      case TextAlign::left:
        algn = "l";
        break;
      case TextAlign::right:
        algn = "r";
        break;
      case TextAlign::center:
        algn = "ctr";
        break;
      case TextAlign::justify:
        algn = "just";
        break;
      case TextAlign::start:
      case TextAlign::end:
        throw UnsupportedOperation();
      }
    }
    // [ECMA-376] 20.1.10.72 `ST_TextMargin`, 0 to 51206400, and 20.1.10.70
    // `ST_TextIndent`, as far either way
    const std::int64_t margin =
        style.margin.left.has_value() ? emus(*style.margin.left) : 0;
    const std::int64_t indent =
        style.text_indent.has_value() ? emus(*style.text_indent) : 0;
    if (margin < 0 || margin > 51206400 || std::abs(indent) > 51206400) {
      throw std::invalid_argument("paragraph indent is out of range");
    }
    pugi::xml_node node = get_node(element_id);
    pugi::xml_node properties = node.child("a:pPr");
    if (!properties) {
      // the schema wants it ahead of the runs
      properties = node.prepend_child("a:pPr");
    }
    if (algn != nullptr) {
      xml::set_attribute(properties, "algn", algn);
    }
    if (style.margin.left.has_value()) {
      xml::set_attribute(properties, "marL", std::to_string(margin).c_str());
    }
    if (style.text_indent.has_value()) {
      xml::set_attribute(properties, "indent", std::to_string(indent).c_str());
    }
  }
  void paragraph_remove_indents(const ElementIdentifier element_id,
                                const bool left,
                                const bool first_line) override {
    pugi::xml_node properties = get_node(element_id).child("a:pPr");
    if (left) {
      properties.remove_attribute("marL");
    }
    if (first_line) {
      properties.remove_attribute("indent");
    }
  }

  [[nodiscard]] TextStyle
  span_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  [[nodiscard]] std::string
  text_content(const ElementIdentifier element_id) const override {
    const ElementRegistry::Text &text_element =
        m_registry->text_element_at(element_id);

    const pugi::xml_node first = get_node(element_id);
    const pugi::xml_node last = text_element.last;

    std::string result;
    for (pugi::xml_node node = first; node != last.next_sibling();
         node = node.next_sibling()) {
      result += get_text(node);
    }
    return result;
  }
  void text_set_content(const ElementIdentifier element_id,
                        const std::string &text) override {
    ElementRegistry::Element &element = m_registry->element_at(element_id);
    ElementRegistry::Text &text_element =
        m_registry->text_element_at(element_id);

    const NodeSpan old_span{element.node, text_element.last};
    pugi::xml_node parent = old_span.first.parent();
    const NodeSpan new_span =
        write_text_nodes(parent, old_span.first, text, "a");

    element.node = new_span.first;
    text_element.last = new_span.last;

    xml::remove_nodes(old_span);
  }

  [[nodiscard]] ElementIdentifier
  text_insert(const ElementIdentifier element_id, const Placement where,
              const std::string &text) override {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id ||
        element_type(parent_id) != ElementType::span) {
      throw UnsupportedOperation();
    }
    const TreeEditor editor(*m_registry);
    const ElementIdentifier run_id = editor.isolate(element_id);
    const ElementIdentifier new_run_id = editor.insert_sibling_after(run_id);
    if (where == Placement::before) {
      pugi::xml_node parent = get_node(run_id).parent();
      parent.insert_move_before(get_node(new_run_id), get_node(run_id));
      m_registry->unlink_child(new_run_id);
      m_registry->insert_sibling_before(run_id, new_run_id);
    }
    return element_append_text(new_run_id, text);
  }

  /// [ECMA-376] 21.1.2.2.1: an `a:br` beside the run's `a:r`, carrying its
  /// `a:rPr`.
  [[nodiscard]] ElementIdentifier
  text_insert_line_break(const ElementIdentifier element_id,
                         const Placement where) override {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id ||
        element_type(parent_id) != ElementType::span) {
      throw UnsupportedOperation();
    }
    const TreeEditor editor(*m_registry);
    const ElementIdentifier run_id = editor.isolate(element_id);
    const ElementIdentifier new_id =
        editor.insert_beside(run_id, where, "a:br", ElementType::line_break);
    if (const pugi::xml_node properties = get_node(run_id).child("a:rPr")) {
      get_node(new_id).append_copy(properties);
    }
    return new_id;
  }

  [[nodiscard]] ElementIdentifier
  element_append_line_break(const ElementIdentifier element_id) override {
    const auto &[new_id, unused] = m_registry->create_element(
        ElementType::line_break, append_before_end_(element_id, "a:br"));
    m_registry->append_child(element_id, new_id);
    return new_id;
  }

  /// Creates a missing `a:r` before `a:endParaRPr`.
  [[nodiscard]] ElementIdentifier
  element_append_text(const ElementIdentifier element_id,
                      const std::string &text) override {
    const ElementType type = element_type(element_id);
    if (type != ElementType::paragraph && type != ElementType::span) {
      throw UnsupportedOperation();
    }
    if (type == ElementType::span) {
      const ElementIdentifier child_id = element_first_child(element_id);
      if (child_id != null_element_id) {
        return text_insert(child_id, Placement::after, text);
      }
    }
    ElementIdentifier run_id = element_id;
    if (type != ElementType::span) {
      const auto &[new_run_id, unused_run] = m_registry->create_element(
          ElementType::span, append_before_end_(element_id, "a:r"));
      m_registry->append_child(element_id, new_run_id);
      run_id = new_run_id;
    }

    const NodeSpan span = write_text_nodes(get_node(run_id), {}, text, "a");
    const auto &[new_id, unused_element, unused_text] =
        m_registry->create_text_element(span.first, span.last);
    m_registry->append_child(run_id, new_id);
    return new_id;
  }

  void element_remove(const ElementIdentifier element_id) override {
    if (element_type(element_id) == ElementType::slide) {
      m_document->remove_slide(element_id);
      return;
    }
    const ElementIdentifier parent_id = element_parent(element_id);
    if (element_type(element_id) == ElementType::text &&
        parent_id != null_element_id &&
        element_type(parent_id) == ElementType::span &&
        element_first_child(parent_id) == element_id &&
        element_next_sibling(element_id) == null_element_id) {
      TreeEditor(*m_registry).remove(parent_id);
      return;
    }
    TreeEditor(*m_registry).remove(element_id);
  }

  ElementIdentifier
  element_restore(const ElementIdentifier element_id) override {
    if (m_document->restore_slide(element_id)) {
      return element_id;
    }
    return TreeEditor(*m_registry).restore(element_id);
  }

  /// Cuts the `a:r` around the run, each part keeping the `a:rPr`, and
  /// writes into the part that holds the run.
  void text_set_style(const ElementIdentifier element_id,
                      const TextStyle &style) override {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id ||
        element_type(parent_id) != ElementType::span) {
      throw std::invalid_argument("the run sits in no a:r");
    }
    const ElementIdentifier run_id =
        TreeEditor(*m_registry).isolate(element_id);
    pugi::xml_node run_node = get_node(run_id);
    pugi::xml_node properties = run_node.child("a:rPr");
    if (!properties) {
      // the schema wants it ahead of the text
      properties = run_node.prepend_child("a:rPr");
    }
    write_run_properties(properties, style);
  }

  [[nodiscard]] ElementIdentifier
  paragraph_split(const ElementIdentifier element_id,
                  const ElementIdentifier after_id) override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.split(element_id, after_id);
    // the copy kept the `a:pPr`, and with it the bullet
    if (const ElementIdentifier item_id = element_parent(element_id);
        element_type(item_id) == ElementType::list_item) {
      std::ignore = editor.split(item_id, element_id);
    }
    return next_id;
  }

  void paragraph_merge_next(const ElementIdentifier element_id) override {
    const TreeEditor editor(*m_registry);
    const ElementIdentifier next_id = editor.next_across_lists(element_id);
    if (next_id == null_element_id ||
        element_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("no paragraph follows the one to merge into");
    }
    editor.merge(element_id, next_id);
  }

  void paragraph_unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) override {
    TreeEditor(*m_registry)
        .unmerge(element_id, after_id, next_id,
                 [this](const ElementIdentifier id) {
                   return !element_is_editable(id);
                 });
  }

  [[nodiscard]] ElementIdentifier
  paragraph_insert_after(const ElementIdentifier element_id) override {
    return TreeEditor(*m_registry).insert_sibling_after(element_id);
  }

  [[nodiscard]] TextStyle
  text_style(const ElementIdentifier element_id) const override {
    return get_intermediate_style(element_id).text_style;
  }

  /// TODO an `a:hlinkClick` relationship is not resolved, so a link in a
  /// slide has no href.
  [[nodiscard]] std::string link_href(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return {};
  }

  [[nodiscard]] std::string
  bookmark_name(const ElementIdentifier element_id) const override {
    return get_node(element_id).attribute("text:name").value();
  }

  [[nodiscard]] TableDimensions
  table_dimensions(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);

    TableDimensions result;
    result.columns = static_cast<std::uint32_t>(
        std::ranges::distance(node.child("a:tblGrid").children("a:gridCol")));
    result.rows = static_cast<std::uint32_t>(
        std::ranges::distance(node.children("a:tr")));
    return result;
  }
  [[nodiscard]] ElementIdentifier
  table_first_column(const ElementIdentifier element_id) const override {
    return m_registry->table_element_at(element_id).first_column_id;
  }
  [[nodiscard]] ElementIdentifier
  table_first_row(const ElementIdentifier element_id) const override {
    return element_first_child(element_id);
  }
  [[nodiscard]] TableStyle
  table_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_style;
  }

  [[nodiscard]] TableColumnStyle
  table_column_style(const ElementIdentifier element_id) const override {
    TableColumnStyle result;
    if (const std::optional<Measure> width =
            read_emus_attribute(get_node(element_id).attribute("w"));
        width.has_value()) {
      result.width = width;
    }
    return result;
  }

  [[nodiscard]] TableRowStyle
  table_row_style(const ElementIdentifier element_id) const override {
    TableRowStyle result;
    if (const std::optional<Measure> height =
            read_emus_attribute(get_node(element_id).attribute("h"));
        height.has_value()) {
      result.height = height;
    }
    return result;
  }

  [[nodiscard]] bool
  table_cell_is_covered(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return node.attribute("hMerge").as_bool() ||
           node.attribute("vMerge").as_bool();
  }
  [[nodiscard]] TableDimensions
  table_cell_span(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    return {node.attribute("rowSpan").as_uint(1),
            node.attribute("gridSpan").as_uint(1)};
  }
  [[nodiscard]] ValueType table_cell_value_type(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return ValueType::string;
  }
  [[nodiscard]] TableCellStyle
  table_cell_style(const ElementIdentifier element_id) const override {
    return get_partial_style(element_id).table_cell_style;
  }

  /// `custom` where the outline reads; any other shape is its box.
  [[nodiscard]] ShapeType
  frame_shape_type(const ElementIdentifier element_id) const override {
    return frame_path(element_id).has_value() ? ShapeType::custom
                                              : ShapeType::none;
  }
  [[nodiscard]] std::optional<DrawingPath>
  frame_path(const ElementIdentifier element_id) const override {
    const pugi::xml_node shape = get_node(element_id);
    const pugi::xml_node geometry = shape.child("p:spPr").child("a:custGeom");
    // a picture's outline only crops it
    if (!geometry || std::string_view(shape.name()) != "p:sp" ||
        frame_text_path(element_id).has_value()) {
      return {};
    }
    return read_custom_geometry(geometry, get_frame_xfrm(element_id));
  }
  [[nodiscard]] AnchorType frame_anchor_type(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return AnchorType::at_page;
  }
  [[nodiscard]] std::optional<Measure>
  frame_x(const ElementIdentifier element_id) const override {
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:off").attribute("x"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_y(const ElementIdentifier element_id) const override {
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:off").attribute("y"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_width(const ElementIdentifier element_id) const override {
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:ext").attribute("cx"));
  }
  [[nodiscard]] std::optional<Measure>
  frame_height(const ElementIdentifier element_id) const override {
    return read_emus_attribute(
        get_frame_xfrm(element_id).child("a:ext").attribute("cy"));
  }
  void frame_move_to(const ElementIdentifier element_id, const Measure &x,
                     const Measure &y) override {
    pugi::xml_node offset = own_frame_xfrm(element_id).child("a:off");
    xml::set_attribute(offset, "x", std::to_string(emus(x)).c_str());
    xml::set_attribute(offset, "y", std::to_string(emus(y)).c_str());
  }
  void frame_resize(const ElementIdentifier element_id, const Measure &width,
                    const Measure &height) override {
    pugi::xml_node extent = own_frame_xfrm(element_id).child("a:ext");
    xml::set_attribute(extent, "cx", std::to_string(emus(width)).c_str());
    xml::set_attribute(extent, "cy", std::to_string(emus(height)).c_str());
  }
  [[nodiscard]] std::optional<std::int32_t> frame_z_index(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    return std::nullopt;
  }
  [[nodiscard]] std::optional<DrawingTransform> frame_transform(
      [[maybe_unused]] const ElementIdentifier element_id) const override {
    // TODO the rotation `a:xfrm` carries
    return std::nullopt;
  }
  [[nodiscard]] std::optional<TextPathMode>
  frame_text_path(const ElementIdentifier element_id) const override {
    const std::string_view preset = get_node(element_id)
                                        .child("p:txBody")
                                        .child("a:bodyPr")
                                        .child("a:prstTxWarp")
                                        .attribute("prst")
                                        .value();
    if (preset.empty() || preset == "textNoShape") {
      return {};
    }
    // the "follow path" presets keep the size of the text, the warps fill
    if (preset.starts_with("textArch") || preset.starts_with("textCircle") ||
        preset.starts_with("textButton")) {
      return TextPathMode::path;
    }
    return TextPathMode::shape;
  }

  [[nodiscard]] GraphicStyle
  frame_style(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    const pugi::xml_node shape_properties = node.child("p:spPr");

    GraphicStyle result;
    if (shape_properties.child("a:noFill")) {
      result.fill_color = Color(0, 0, 0, 0);
    } else if (const std::optional<Color> fill_color =
                   read_drawing_color(shape_properties.child("a:solidFill"),
                                      get_color_scheme(element_id));
               fill_color.has_value()) {
      result.fill_color = fill_color;
    }
    if (frame_path(element_id).has_value()) {
      read_outline_style(node, get_color_scheme(element_id), result);
    }
    const PlaceholderSources sources = get_placeholder_sources(element_id);
    for (const pugi::xml_node shape :
         {sources.master_shape, sources.layout_shape, node}) {
      if (const std::optional<VerticalAlign> vertical_align =
              read_drawing_vertical_align_attribute(shape.child("p:txBody")
                                                        .child("a:bodyPr")
                                                        .attribute("anchor"));
          vertical_align.has_value()) {
        result.vertical_align = vertical_align;
      }
    }
    return result;
  }

  [[nodiscard]] bool
  image_is_internal(const ElementIdentifier element_id) const override {
    try {
      const AbsPath path = Path(image_href(element_id)).make_absolute();
      return m_document->as_filesystem()->is_file(path);
    } catch (...) { // NOLINT(bugprone-empty-catch): any error => not internal
    }
    return false;
  }
  [[nodiscard]] std::optional<File>
  image_file(const ElementIdentifier element_id) const override {
    const AbsPath path = Path(image_href(element_id)).make_absolute();
    return File(m_document->as_filesystem()->open(path));
  }
  /// A picture's `p:blipFill` names its part by a relationship of the slide.
  [[nodiscard]] std::string
  image_href(const ElementIdentifier element_id) const override {
    const pugi::xml_node node = get_node(element_id);
    const std::optional<AbsPath> part = m_document->slide_related_part(
        node, node.child("a:blip").attribute("r:embed").value());
    return part.has_value() ? part->string() : "";
  }
  [[nodiscard]] std::optional<std::string>
  image_description(const ElementIdentifier element_id) const override {
    return read_image_description(
        get_node(element_id).parent().child("p:nvPicPr").child("p:cNvPr"));
  }

private:
  Document *m_document{nullptr};

  [[nodiscard]] pugi::xml_node
  get_node(const ElementIdentifier element_id) const {
    return m_registry->element_at(element_id).node;
  }

  /// The element of @p type under @p root that @p node is.
  [[nodiscard]] ElementIdentifier find_element_(const ElementIdentifier root,
                                                const pugi::xml_node node,
                                                const ElementType type) const {
    for (ElementIdentifier child = element_first_child(root);
         child != null_element_id; child = element_next_sibling(child)) {
      if (element_type(child) == type && get_node(child) == node) {
        return child;
      }
      if (const ElementIdentifier found = find_element_(child, node, type);
          found != null_element_id) {
        return found;
      }
    }
    return null_element_id;
  }

  /// A new last `<tag>` in the paragraph @p element_id, before `a:endParaRPr`
  /// and carrying its text properties, as PowerPoint does for typed text.
  [[nodiscard]] pugi::xml_node
  append_before_end_(const ElementIdentifier element_id,
                     const char *const tag) {
    pugi::xml_node paragraph = get_node(element_id);
    const pugi::xml_node end = paragraph.child("a:endParaRPr");
    if (!end) {
      return paragraph.append_child(tag);
    }
    pugi::xml_node node = paragraph.insert_child_before(tag, end);
    node.append_copy(end).set_name("a:rPr");
    return node;
  }

  /// The layout, master and theme of the slide the element sits on.
  [[nodiscard]] const LayoutStyle *
  get_layout_style(const ElementIdentifier element_id) const {
    for (ElementIdentifier id = element_id; id != null_element_id;
         id = element_parent(id)) {
      if (element_type(id) == ElementType::slide) {
        return m_document->slide_style(id);
      }
    }
    return nullptr;
  }

  [[nodiscard]] const Theme *
  get_theme(const ElementIdentifier element_id) const {
    const LayoutStyle *style = get_layout_style(element_id);
    return style == nullptr ? nullptr : style->theme;
  }

  [[nodiscard]] const ColorScheme *
  get_color_scheme(const ElementIdentifier element_id) const {
    const Theme *theme = get_theme(element_id);
    return theme == nullptr ? nullptr : &theme->color_scheme;
  }

  /// The placeholders of the layout and master the frame @p element_id
  /// inherits from; none for a shape that is no placeholder.
  [[nodiscard]] PlaceholderSources
  get_placeholder_sources(const ElementIdentifier element_id) const {
    const LayoutStyle *style = get_layout_style(element_id);
    if (style == nullptr) {
      return {};
    }
    return find_placeholder_sources(get_node(element_id), style->layout,
                                    style->master);
  }

  /// The frame's own transform, copied from its layout's where it states
  /// none, with an offset and an extent.
  [[nodiscard]] pugi::xml_node
  own_frame_xfrm(const ElementIdentifier element_id) {
    pugi::xml_node node = get_node(element_id);
    if (pugi::xml_node xfrm = node.child("p:xfrm")) {
      return xfrm;
    }
    pugi::xml_node properties = node.child("p:spPr");
    if (!properties) {
      throw UnsupportedOperation();
    }
    const pugi::xml_node own = properties.child("a:xfrm");
    const pugi::xml_node source = own ? own : get_frame_xfrm(element_id);
    if (!source.child("a:off") || !source.child("a:ext")) {
      throw UnsupportedOperation();
    }
    if (own) {
      return own;
    }
    // [ECMA-376] 20.1.2.2.35 `CT_ShapeProperties` opens with `a:xfrm`
    pugi::xml_node xfrm = properties.prepend_child("a:xfrm");
    xfrm.append_copy(source.child("a:off"));
    xfrm.append_copy(source.child("a:ext"));
    return xfrm;
  }

  /// `p:sp` carries its transform in `p:spPr/a:xfrm`, `p:graphicFrame` in
  /// `p:xfrm`. A placeholder that states none takes its layout's, else its
  /// master's.
  [[nodiscard]] pugi::xml_node
  get_frame_xfrm(const ElementIdentifier element_id) const {
    const pugi::xml_node node = get_node(element_id);
    if (const pugi::xml_node xfrm = node.child("p:spPr").child("a:xfrm")) {
      return xfrm;
    }
    if (const pugi::xml_node xfrm = node.child("p:xfrm")) {
      return xfrm;
    }
    const PlaceholderSources sources = get_placeholder_sources(element_id);
    if (const pugi::xml_node xfrm =
            sources.layout_shape.child("p:spPr").child("a:xfrm")) {
      return xfrm;
    }
    return sources.master_shape.child("p:spPr").child("a:xfrm");
  }

  /// The list styles a paragraph inherits, weakest first: the presentation's
  /// default, the master's title or body style, then the `a:lstStyle` of the
  /// master's, the layout's and the shape's own text body. [ECMA-376] 19.3.1.36
  [[nodiscard]] std::array<pugi::xml_node, 5>
  get_list_styles(const ElementIdentifier paragraph_id) const {
    pugi::xml_node text_body;
    ElementIdentifier frame_id = null_element_id;
    for (ElementIdentifier id = element_parent(paragraph_id);
         id != null_element_id; id = element_parent(id)) {
      const ElementType type = element_type(id);
      if (!text_body && type == ElementType::group) {
        text_body = get_node(id);
      }
      if (type == ElementType::frame) {
        frame_id = id;
        break;
      }
    }

    const PlaceholderSources sources = frame_id == null_element_id
                                           ? PlaceholderSources{}
                                           : get_placeholder_sources(frame_id);
    return {m_document->default_text_style(), sources.master_list_style,
            sources.master_shape.child("p:txBody").child("a:lstStyle"),
            sources.layout_shape.child("p:txBody").child("a:lstStyle"),
            text_body.child("a:lstStyle")};
  }

  [[nodiscard]] static std::string get_text(const pugi::xml_node node) {
    const std::string name = node.name();

    if (name == "a:t") {
      return node.text().get();
    }
    if (name == "a:tab") {
      return "\t";
    }

    return "";
  }

  [[nodiscard]] ResolvedStyle
  get_partial_style(const ElementIdentifier element_id) const {
    const ElementRegistry::Element &element =
        m_registry->element_at(element_id);
    if (element.type == ElementType::paragraph) {
      ResolvedStyle result;
      const Theme *theme = get_theme(element_id);
      const pugi::xml_node own = element.node.child("a:pPr");
      const std::string level =
          fmt::format("a:lvl{}pPr", paragraph_level(element.node) + 1);
      for (const pugi::xml_node list_style : get_list_styles(element_id)) {
        const pugi::xml_node properties = list_style.child(level.c_str());
        resolve_paragraph_properties(properties, result.paragraph_style);
        resolve_text_properties(properties.child("a:defRPr"), theme,
                                result.text_style);
      }
      resolve_paragraph_properties(own, result.paragraph_style);
      return result;
    }
    if (element.type == ElementType::span ||
        std::string_view(element.node.name()) == "a:fld") {
      ResolvedStyle result;
      resolve_text_properties(element.node.child("a:rPr"),
                              get_theme(element_id), result.text_style);
      return result;
    }
    return {};
  }

  /// The bullet the list styles give @p paragraph_id at @p level.
  [[nodiscard]] Bullet
  get_inherited_bullet(const ElementIdentifier paragraph_id,
                       const std::uint32_t level) const {
    return inherited_bullet(get_list_styles(paragraph_id), level);
  }

  /// The bullet @p list_styles give @p level.
  [[nodiscard]] static Bullet
  inherited_bullet(const std::array<pugi::xml_node, 5> &list_styles,
                   const std::uint32_t level) {
    const std::string name = fmt::format("a:lvl{}pPr", level + 1);
    Bullet result;
    for (const pugi::xml_node list_style : list_styles) {
      resolve_bullet_properties(list_style.child(name.c_str()), result);
    }
    return result;
  }

  /// The bullet of @p paragraph_id along the list styles of its level, then
  /// its own `a:pPr`.
  [[nodiscard]] Bullet get_bullet(const ElementIdentifier paragraph_id) const {
    return bullet_of(get_node(paragraph_id), get_list_styles(paragraph_id));
  }

  /// The bullet of the paragraph @p node along @p list_styles, those of its
  /// text body, then its own `a:pPr`.
  [[nodiscard]] static Bullet
  bullet_of(const pugi::xml_node node,
            const std::array<pugi::xml_node, 5> &list_styles) {
    Bullet result = inherited_bullet(list_styles, paragraph_level(node));
    resolve_bullet_properties(node.child("a:pPr"), result);
    return result;
  }

  /// Writes @p bullet into @p properties, which states none, over
  /// @p inherited.
  static void write_bullet(const pugi::xml_node properties,
                           const Bullet &bullet, const Bullet &inherited) {
    // a glyph or a number in Unicode, not in the symbol font the level has
    if (!inherited.font.empty()) {
      xml::insert_in_sequence(properties, "a:buFontTx",
                              paragraph_property_order);
    }
    if (is_numbered(bullet)) {
      pugi::xml_node number = xml::insert_in_sequence(properties, "a:buAutoNum",
                                                      paragraph_property_order);
      number.append_attribute("type").set_value(
          autonumber_scheme(bullet).c_str());
      if (bullet.start != 1) {
        number.append_attribute("startAt").set_value(bullet.start);
      }
    } else {
      xml::insert_in_sequence(properties, "a:buChar", paragraph_property_order)
          .append_attribute("char")
          .set_value(bullet.glyph.c_str());
    }
  }

  [[nodiscard]] ElementIdentifier
  body_of(const ElementIdentifier element_id) const {
    ElementIdentifier id = element_parent(element_id);
    while (id != null_element_id && element_type(id) != ElementType::group) {
      id = element_parent(id);
    }
    return id;
  }

  [[nodiscard]] ElementIdentifier
  first_paragraph(const ElementIdentifier element_id) const {
    for (ElementIdentifier id = element_first_child(element_id);
         id != null_element_id; id = next_in(id, element_id)) {
      if (element_type(id) == ElementType::paragraph) {
        return id;
      }
    }
    return null_element_id;
  }

  /// One below the item before @p paragraph_id, as docx and odf allow, in
  /// the nine `lvl` allows. [ECMA-376] 21.1.2.2.7
  [[nodiscard]] std::uint32_t
  deepest_level(const ElementIdentifier paragraph_id) const {
    const ElementIdentifier body_id = body_of(paragraph_id);
    ElementIdentifier before = null_element_id;
    for (ElementIdentifier id = element_first_child(body_id);
         id != null_element_id && id != paragraph_id;
         id = next_in(id, body_id)) {
      if (element_type(id) == ElementType::paragraph) {
        before = id;
      }
    }
    return before != null_element_id && element_type(element_parent(before)) ==
                                            ElementType::list_item
               ? std::min(paragraph_level(get_node(before)) + 1,
                          std::uint32_t{8})
               : 0;
  }

  /// Builds the lists of the text body @p body_id again, keeping its
  /// paragraphs.
  void relist(const ElementIdentifier body_id) const {
    std::vector<ElementIdentifier> paragraphs;
    for (ElementIdentifier id = element_first_child(body_id);
         id != null_element_id; id = next_in(id, body_id)) {
      if (element_type(id) == ElementType::paragraph) {
        paragraphs.push_back(id);
      }
    }
    while (element_first_child(body_id) != null_element_id) {
      m_registry->unlink_child(element_first_child(body_id));
    }
    for (const ElementIdentifier id : paragraphs) {
      if (element_parent(id) != null_element_id) {
        m_registry->unlink_child(id);
      }
      m_registry->append_child(body_id, id);
    }
    link_lists(body_id);
  }

  /// The element after @p element_id in a walk of @p root_id's subtree that
  /// does not descend into paragraphs.
  [[nodiscard]] ElementIdentifier
  next_in(const ElementIdentifier element_id,
          const ElementIdentifier root_id) const {
    if (const ElementIdentifier child = element_first_child(element_id);
        child != null_element_id &&
        element_type(element_id) != ElementType::paragraph) {
      return child;
    }
    for (ElementIdentifier id = element_id; id != root_id;
         id = element_parent(id)) {
      if (const ElementIdentifier next = element_next_sibling(id);
          next != null_element_id) {
        return next;
      }
    }
    return null_element_id;
  }

  /// How @p paragraph_id is marked, as LibreOffice counts. An `a:buAutoNum`
  /// counts on from the paragraph before at its level where that numbers in
  /// the same scheme, and starts again after any other; a bullet, or a
  /// paragraph at a level above, starts the deeper ones again. A paragraph
  /// that holds no text or no bullet counts nothing and starts nothing.
  [[nodiscard]] ListMarker
  get_marker(const ElementIdentifier paragraph_id) const {
    const ElementIdentifier body_id = body_of(paragraph_id);
    // every paragraph of one text body inherits the same list styles
    const std::array<pugi::xml_node, 5> list_styles =
        get_list_styles(paragraph_id);
    std::array<std::optional<std::uint32_t>, 9> numbers;
    std::array<Bullet, 9> schemes;
    const auto same_scheme = [](const Bullet &a, const Bullet &b) {
      return a.format == b.format && a.prefix == b.prefix &&
             a.suffix == b.suffix && a.start == b.start;
    };
    for (ElementIdentifier id = element_first_child(body_id);
         id != null_element_id; id = next_in(id, body_id)) {
      if (element_type(id) != ElementType::paragraph) {
        continue;
      }
      const pugi::xml_node node = get_node(id);
      const Bullet bullet = bullet_of(node, list_styles);
      if (!holds_text(node) || bullet.format == ListNumberFormat::none) {
        if (id == paragraph_id) {
          return {};
        }
        continue;
      }
      const std::uint32_t level = paragraph_level(node);
      std::fill(numbers.begin() + level + 1, numbers.end(), std::nullopt);
      ListCount count(fmt::format("txBody:{}", body_id), level,
                      list_level_of(bullet, level), {});
      if (bullet.format == ListNumberFormat::bullet) {
        numbers[level].reset();
        if (id == paragraph_id) {
          return {.text = count.definition().label(),
                  .number = std::nullopt,
                  .count = std::move(count)};
        }
        continue;
      }
      const bool restart =
          !numbers[level].has_value() || !same_scheme(schemes[level], bullet);
      const std::uint32_t number =
          restart ? bullet.start
                  : numbers[level]
                        .transform([](const std::uint32_t before) {
                          return before + 1;
                        })
                        .value_or(bullet.start);
      numbers[level] = number;
      schemes[level] = bullet;
      if (id == paragraph_id) {
        return {.text = bullet.prefix +
                        format_list_number(bullet.format, number) +
                        bullet.suffix,
                .number = number,
                .count = restart ? count.with_restart() : std::move(count)};
      }
    }
    return {};
  }

  [[nodiscard]] ElementIdentifier
  item_paragraph(const ElementIdentifier item_id) const {
    const ElementIdentifier child = element_first_child(item_id);
    return child != null_element_id &&
                   element_type(child) == ElementType::paragraph
               ? child
               : null_element_id;
  }

  [[nodiscard]] ResolvedStyle
  get_intermediate_style(const ElementIdentifier element_id) const {
    const ElementIdentifier parent_id = element_parent(element_id);
    if (parent_id == null_element_id) {
      return get_partial_style(element_id);
    }
    ResolvedStyle base = get_intermediate_style(parent_id);
    base.override(get_partial_style(element_id));
    return base;
  }
};

void link_lists(Document &document, ElementRegistry &registry,
                const ElementIdentifier root_id) {
  ElementAdapter(document, registry).link_lists(root_id);
}

EngineAdapters create_adapters(Document &document, ElementRegistry &registry) {
  auto adapter = std::make_unique<ElementAdapter>(document, registry);
  ElementAdapter *raw = adapter.get();
  return {.element = std::move(adapter),
          .presentation_view = raw,
          .element_editor = raw,
          .presentation_editor = raw};
}

} // namespace

} // namespace odr::internal::ooxml::presentation
