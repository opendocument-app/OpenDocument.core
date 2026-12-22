#include <odr/internal/ooxml/ooxml_geometry.hpp>

#include <odr/document_element.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/common/pen_stroke.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/util/number_util.hpp>

#include <cstdlib>
#include <string>
#include <string_view>

#include <fmt/format.h>

namespace odr::internal {

namespace {

/// A coordinate; none for the name of a guide.
std::optional<double> read_coordinate(const pugi::xml_attribute attribute) {
  char *end = nullptr;
  const double value = std::strtod(attribute.value(), &end);
  if (end == attribute.value() || *end != '\0') {
    return {};
  }
  return value;
}

} // namespace

std::optional<DrawingPath>
ooxml::read_custom_geometry(const pugi::xml_node geometry,
                            const pugi::xml_node transform) {
  const pugi::xml_node extent = transform.child("a:ext");
  const double width = extent.attribute("cx").as_double(0);
  const double height = extent.attribute("cy").as_double(0);
  const bool flip_x = transform.attribute("flipH").as_bool();
  const bool flip_y = transform.attribute("flipV").as_bool();
  DrawingPath result{
      .data = "", .x = 0, .y = 0, .width = width, .height = height};
  if (width <= 0 || height <= 0) {
    return {};
  }
  for (const pugi::xml_node path :
       geometry.child("a:pathLst").children("a:path")) {
    // without a size of its own a path is in the shape's EMUs
    const double path_width = path.attribute("w").as_double(0);
    const double path_height = path.attribute("h").as_double(0);
    const double scale_x = path_width > 0 ? width / path_width : 1;
    const double scale_y = path_height > 0 ? height / path_height : 1;
    for (const pugi::xml_node command : path.children()) {
      const std::string_view name = command.name();
      if (name == "a:close") {
        result.data += "Z";
        continue;
      }
      if (name == "a:moveTo") {
        result.data += "M";
      } else if (name == "a:lnTo") {
        result.data += "L";
      } else if (name == "a:cubicBezTo") {
        result.data += "C";
      } else if (name == "a:quadBezTo") {
        result.data += "Q";
      } else {
        return {};
      }
      for (const pugi::xml_node point : command.children("a:pt")) {
        const std::optional<double> x = read_coordinate(point.attribute("x"));
        const std::optional<double> y = read_coordinate(point.attribute("y"));
        if (!x.has_value() || !y.has_value()) {
          return {};
        }
        const double left = *x * scale_x;
        const double top = *y * scale_y;
        result.data += util::number::to_string_significant(
                           flip_x ? width - left : left, 9) +
                       " " +
                       util::number::to_string_significant(
                           flip_y ? height - top : top, 9) +
                       " ";
      }
    }
  }
  if (result.data.empty()) {
    return {};
  }
  return result;
}

bool ooxml::is_rgb_freeform(const pugi::xml_node shape_properties) {
  return shape_properties.child("a:custGeom") &&
         (read_drawing_rgb_color(shape_properties.child("a:solidFill"))
              .has_value() ||
          read_drawing_rgb_color(
              shape_properties.child("a:ln").child("a:solidFill"))
              .has_value());
}

GraphicStyle
ooxml::read_rgb_freeform_style(const pugi::xml_node shape_properties) {
  const Color none(0, 0, 0, 0);
  const pugi::xml_node line = shape_properties.child("a:ln");
  GraphicStyle result;
  result.fill_color =
      read_drawing_rgb_color(shape_properties.child("a:solidFill"))
          .value_or(none);
  result.stroke_color =
      read_drawing_rgb_color(line.child("a:solidFill")).value_or(none);
  result.stroke_width = read_emus_attribute(line.attribute("w"));
  result.stroke_cap = read_line_cap_attribute(line.attribute("cap"));
  return result;
}

std::optional<DrawingPath>
ooxml::read_freeform_path(const pugi::xml_node shape_properties) {
  const pugi::xml_node extent = shape_properties.child("a:xfrm").child("a:ext");
  return read_custom_geometry(shape_properties.child("a:custGeom"),
                              extent.attribute("cx").as_double(0),
                              extent.attribute("cy").as_double(0));
}

void ooxml::write_transform(pugi::xml_node shape_properties,
                            const std::int64_t x, const std::int64_t y,
                            const std::int64_t width,
                            const std::int64_t height) {
  pugi::xml_node transform = shape_properties.append_child("a:xfrm");
  pugi::xml_node offset = transform.append_child("a:off");
  offset.append_attribute("x").set_value(x);
  offset.append_attribute("y").set_value(y);
  pugi::xml_node extent = transform.append_child("a:ext");
  extent.append_attribute("cx").set_value(width);
  extent.append_attribute("cy").set_value(height);
}

void ooxml::write_stroke(pugi::xml_node shape_properties,
                         const StrokeOutline &outline,
                         const abstract::NewStroke &stroke) {
  pugi::xml_node geometry = shape_properties.append_child("a:custGeom");
  for (const char *name : {"a:avLst", "a:gdLst", "a:ahLst", "a:cxnLst"}) {
    geometry.append_child(name);
  }
  pugi::xml_node text = geometry.append_child("a:rect");
  text.append_attribute("l").set_value("0");
  text.append_attribute("t").set_value("0");
  text.append_attribute("r").set_value("r");
  text.append_attribute("b").set_value("b");
  pugi::xml_node path =
      geometry.append_child("a:pathLst").append_child("a:path");
  path.append_attribute("w").set_value(outline.width);
  path.append_attribute("h").set_value(outline.height);
  path.append_attribute("fill").set_value("none");
  const char *command = "a:moveTo";
  for (const auto &[x, y] : outline.points) {
    pugi::xml_node point = path.append_child(command).append_child("a:pt");
    point.append_attribute("x").set_value(x);
    point.append_attribute("y").set_value(y);
    command = "a:lnTo";
  }

  shape_properties.append_child("a:noFill");
  pugi::xml_node line = shape_properties.append_child("a:ln");
  line.append_attribute("w").set_value(emus(stroke.width));
  line.append_attribute("cap").set_value("rnd");
  line.append_child("a:solidFill")
      .append_child("a:srgbClr")
      .append_attribute("val")
      .set_value(fmt::format("{:06X}", stroke.color.rgb()).c_str());
  line.append_child("a:round");
}

} // namespace odr::internal
