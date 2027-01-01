#include "jni_convert.hpp"
#include "odr_jni.hpp"

#include <odr/exceptions.hpp>

#include <algorithm>
#include <cstdarg>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace odr_jni {

jobject new_object(JNIEnv *env, const char *class_name, const char *signature,
                   ...) {
  jclass cls = env->FindClass(class_name);
  if (cls == nullptr) {
    return nullptr;
  }
  jmethodID ctor = env->GetMethodID(cls, "<init>", signature);
  if (ctor == nullptr) {
    env->DeleteLocalRef(cls);
    return nullptr;
  }
  va_list args;
  va_start(args, signature);
  jobject result = env->NewObjectV(cls, ctor, args);
  va_end(args);
  env->DeleteLocalRef(cls);
  return result;
}

namespace {

jobject call_static_object(JNIEnv *env, const char *class_name,
                           const char *method, const char *signature, ...) {
  jclass cls = env->FindClass(class_name);
  if (cls == nullptr) {
    return nullptr;
  }
  jmethodID mid = env->GetStaticMethodID(cls, method, signature);
  if (mid == nullptr) {
    env->DeleteLocalRef(cls);
    return nullptr;
  }
  va_list args;
  va_start(args, signature);
  jobject result = env->CallStaticObjectMethodV(cls, mid, args);
  va_end(args);
  env->DeleteLocalRef(cls);
  return result;
}

jobject box_boolean(JNIEnv *env, const std::optional<bool> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Boolean", "valueOf",
                            "(Z)Ljava/lang/Boolean;",
                            static_cast<jboolean>(*value));
}

jobject box_double(JNIEnv *env, const std::optional<double> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Double", "valueOf",
                            "(D)Ljava/lang/Double;", *value);
}

jobject box_long(JNIEnv *env, const std::optional<std::uint32_t> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Long", "valueOf",
                            "(J)Ljava/lang/Long;",
                            checked_integer<jlong>(*value));
}

jobject box_integer(JNIEnv *env, const std::optional<std::uint32_t> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Integer", "valueOf",
                            "(I)Ljava/lang/Integer;",
                            checked_integer<jint>(*value));
}

jobject box_long(JNIEnv *env, const std::optional<std::uint64_t> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Long", "valueOf",
                            "(J)Ljava/lang/Long;",
                            checked_integer<jlong>(*value));
}

/// Looks up an enum constant by its C++ code (= Java ordinal).
jobject enum_from_code(JNIEnv *env, const char *class_name, const jint code) {
  if (code < 0) {
    return nullptr;
  }
  jclass cls = env->FindClass(class_name);
  if (cls == nullptr) {
    return nullptr;
  }
  const std::string signature = std::string("()[L") + class_name + ";";
  jmethodID values = env->GetStaticMethodID(cls, "values", signature.c_str());
  if (values == nullptr) {
    env->DeleteLocalRef(cls);
    return nullptr;
  }
  auto array =
      static_cast<jobjectArray>(env->CallStaticObjectMethod(cls, values));
  env->DeleteLocalRef(cls);
  if (array == nullptr) {
    return nullptr;
  }
  // out of range means the java enum lags the C++ one; every JNI call after a
  // pending ArrayIndexOutOfBoundsException would be undefined
  jobject result = code < env->GetArrayLength(array)
                       ? env->GetObjectArrayElement(array, code)
                       : nullptr;
  env->DeleteLocalRef(array);
  return result;
}

jint enum_ordinal(JNIEnv *env, jobject value) {
  if (value == nullptr) {
    return -1;
  }
  jclass cls = env->FindClass("java/lang/Enum");
  jmethodID ordinal = env->GetMethodID(cls, "ordinal", "()I");
  const jint result = env->CallIntMethod(value, ordinal);
  env->DeleteLocalRef(cls);
  return result;
}

constexpr const char *font_face_class = "app/opendocument/core/HtmlFontFace";
constexpr const char *font_source_class =
    "app/opendocument/core/HtmlFontSource";

jobject font_face_to_java(JNIEnv *env, const odr::HtmlFontFace &face) {
  jclass cls = env->FindClass(font_face_class);
  jmethodID factory = env->GetStaticMethodID(
      cls, face.is_url() ? "url" : "file",
      "(Ljava/lang/String;Ljava/lang/String;Lapp/opendocument/core/"
      "FontWeight;Lapp/opendocument/core/FontStyle;)Lapp/opendocument/core/"
      "HtmlFontFace;");
  jstring family = to_jstring(env, face.family());
  jstring location = to_jstring(env, face.location());
  jobject weight = enum_from_code(env, "app/opendocument/core/FontWeight",
                                  static_cast<jint>(face.weight()));
  jobject style = enum_from_code(env, "app/opendocument/core/FontStyle",
                                 static_cast<jint>(face.style()));
  jobject result = env->CallStaticObjectMethod(cls, factory, family, location,
                                               weight, style);
  env->DeleteLocalRef(style);
  env->DeleteLocalRef(weight);
  env->DeleteLocalRef(location);
  env->DeleteLocalRef(family);
  env->DeleteLocalRef(cls);
  return result;
}

jobject font_source_to_java(JNIEnv *env, const odr::HtmlFontSource &source) {
  jclass cls = env->FindClass(font_source_class);
  jobject result = nullptr;
  switch (source.type()) {
  case odr::HtmlFontSource::Type::document:
  case odr::HtmlFontSource::Type::system:
    result = env->CallStaticObjectMethod(
        cls,
        env->GetStaticMethodID(
            cls,
            source.type() == odr::HtmlFontSource::Type::document ? "document"
                                                                 : "system",
            "()Lapp/opendocument/core/HtmlFontSource;"));
    break;
  case odr::HtmlFontSource::Type::directory: {
    jstring path = to_jstring(env, source.path());
    result = env->CallStaticObjectMethod(
        cls,
        env->GetStaticMethodID(cls, "directory",
                               "(Ljava/lang/String;)Lapp/opendocument/core/"
                               "HtmlFontSource;"),
        path);
    env->DeleteLocalRef(path);
    break;
  }
  case odr::HtmlFontSource::Type::faces: {
    jclass face_cls = env->FindClass(font_face_class);
    const auto count = checked_integer<jsize>(source.faces().size());
    jobjectArray faces = env->NewObjectArray(count, face_cls, nullptr);
    for (jsize i = 0; i < count; ++i) {
      jobject face = font_face_to_java(env, source.faces()[i]);
      env->SetObjectArrayElement(faces, i, face);
      env->DeleteLocalRef(face);
    }
    result = env->CallStaticObjectMethod(
        cls,
        env->GetStaticMethodID(cls, "faces",
                               "([Lapp/opendocument/core/HtmlFontFace;)Lapp/"
                               "opendocument/core/HtmlFontSource;"),
        faces);
    env->DeleteLocalRef(faces);
    env->DeleteLocalRef(face_cls);
    break;
  }
  }
  env->DeleteLocalRef(cls);
  return result;
}

odr::HtmlFontFace font_face_from_java(JNIEnv *env, jobject face) {
  jclass cls = env->GetObjectClass(face);
  const auto string_field = [&](const char *name) {
    auto value = static_cast<jstring>(env->GetObjectField(
        face, env->GetFieldID(cls, name, "Ljava/lang/String;")));
    std::string result = value == nullptr ? "" : to_string(env, value);
    env->DeleteLocalRef(value);
    return result;
  };
  const auto ordinal_field = [&](const char *name, const char *signature) {
    jobject value =
        env->GetObjectField(face, env->GetFieldID(cls, name, signature));
    const jint result = std::max<jint>(enum_ordinal(env, value), 0);
    env->DeleteLocalRef(value);
    return result;
  };
  std::string family = string_field("family");
  std::string location = string_field("location");
  const auto weight = static_cast<odr::FontWeight>(
      ordinal_field("weight", "Lapp/opendocument/core/FontWeight;"));
  const auto style = static_cast<odr::FontStyle>(
      ordinal_field("style", "Lapp/opendocument/core/FontStyle;"));
  const bool url = env->GetBooleanField(face, env->GetFieldID(cls, "url", "Z"));
  env->DeleteLocalRef(cls);
  return url ? odr::HtmlFontFace::url(std::move(family), std::move(location),
                                      weight, style)
             : odr::HtmlFontFace::file(std::move(family), std::move(location),
                                       weight, style);
}

std::optional<odr::HtmlFontSource> font_source_from_java(JNIEnv *env,
                                                         jobject source) {
  if (source == nullptr) {
    return std::nullopt;
  }
  jclass cls = env->GetObjectClass(source);
  jobject type = env->GetObjectField(
      source, env->GetFieldID(cls, "type",
                              "Lapp/opendocument/core/HtmlFontSource$Type;"));
  const jint code = enum_ordinal(env, type);
  env->DeleteLocalRef(type);
  std::optional<odr::HtmlFontSource> result;
  switch (code) {
  case static_cast<jint>(odr::HtmlFontSource::Type::document):
    result = odr::HtmlFontSource::document();
    break;
  case static_cast<jint>(odr::HtmlFontSource::Type::system):
    result = odr::HtmlFontSource::system();
    break;
  case static_cast<jint>(odr::HtmlFontSource::Type::directory): {
    auto path = static_cast<jstring>(env->GetObjectField(
        source, env->GetFieldID(cls, "path", "Ljava/lang/String;")));
    result = odr::HtmlFontSource::directory(
        path == nullptr ? "" : to_string(env, path));
    env->DeleteLocalRef(path);
    break;
  }
  case static_cast<jint>(odr::HtmlFontSource::Type::faces): {
    auto faces = static_cast<jobjectArray>(env->GetObjectField(
        source, env->GetFieldID(cls, "faces",
                                "[Lapp/opendocument/core/HtmlFontFace;")));
    std::vector<odr::HtmlFontFace> list;
    const jsize length = faces == nullptr ? 0 : env->GetArrayLength(faces);
    for (jsize i = 0; i < length; ++i) {
      jobject face = env->GetObjectArrayElement(faces, i);
      if (face != nullptr) {
        list.push_back(font_face_from_java(env, face));
      }
      env->DeleteLocalRef(face);
    }
    env->DeleteLocalRef(faces);
    result = odr::HtmlFontSource::faces(std::move(list));
    break;
  }
  default:
    break;
  }
  env->DeleteLocalRef(cls);
  return result;
}

} // namespace

jstring make_string_opt(JNIEnv *env, const std::optional<std::string> &value) {
  return value.has_value() ? to_jstring(env, *value) : nullptr;
}

jobject make_integer_opt(JNIEnv *env,
                         const std::optional<std::int32_t> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return call_static_object(env, "java/lang/Integer", "valueOf",
                            "(I)Ljava/lang/Integer;",
                            checked_integer<jint>(*value));
}

jobject make_measure(JNIEnv *env, const odr::Measure &value) {
  return new_object(env, "app/opendocument/core/Measure",
                    "(DLjava/lang/String;)V", value.magnitude(),
                    to_jstring(env, value.unit().to_string()));
}

jobject make_measure(JNIEnv *env, const std::optional<odr::Measure> &value) {
  return value.has_value() ? make_measure(env, *value) : nullptr;
}

jobject
make_drawing_transform(JNIEnv *env,
                       const std::optional<odr::DrawingTransform> &transform) {
  if (!transform.has_value()) {
    return nullptr;
  }
  return new_object(env, "app/opendocument/core/DrawingTransform",
                    "(DDDDLapp/opendocument/core/Measure;"
                    "Lapp/opendocument/core/Measure;)V",
                    transform->a, transform->b, transform->c, transform->d,
                    make_measure(env, transform->e),
                    make_measure(env, transform->f));
}

jobject make_drawing_path(JNIEnv *env,
                          const std::optional<odr::DrawingPath> &path) {
  if (!path.has_value()) {
    return nullptr;
  }
  return new_object(env, "app/opendocument/core/DrawingPath",
                    "(Ljava/lang/String;DDDD)V", to_jstring(env, path->data),
                    path->x, path->y, path->width, path->height);
}

jobject make_drawing_line(JNIEnv *env,
                          const std::optional<odr::DrawingLine> &line) {
  if (!line.has_value()) {
    return nullptr;
  }
  return new_object(
      env, "app/opendocument/core/DrawingLine",
      "(Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;"
      "Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;)V",
      make_measure(env, line->x1), make_measure(env, line->y1),
      make_measure(env, line->x2), make_measure(env, line->y2));
}

jobject make_color(JNIEnv *env, const std::optional<odr::Color> &value) {
  if (!value.has_value()) {
    return nullptr;
  }
  return new_object(
      env, "app/opendocument/core/Color", "(IIII)V",
      static_cast<jint>(value->red), static_cast<jint>(value->green),
      static_cast<jint>(value->blue), static_cast<jint>(value->alpha));
}

jobject
make_directional_measure(JNIEnv *env,
                         const odr::DirectionalStyle<odr::Measure> &style) {
  return new_object(
      env, "app/opendocument/core/DirectionalMeasure",
      "(Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;"
      "Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;)V",
      make_measure(env, style.right), make_measure(env, style.top),
      make_measure(env, style.left), make_measure(env, style.bottom));
}

std::optional<odr::Measure> measure_from_java(JNIEnv *env, jobject value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  jclass cls = env->GetObjectClass(value);
  const double magnitude =
      env->GetDoubleField(value, env->GetFieldID(cls, "magnitude", "D"));
  auto unit = static_cast<jstring>(env->GetObjectField(
      value, env->GetFieldID(cls, "unit", "Ljava/lang/String;")));
  const odr::Measure result(magnitude, odr::DynamicUnit(to_string(env, unit)));
  env->DeleteLocalRef(unit);
  env->DeleteLocalRef(cls);
  return result;
}

namespace {

/// A Java enum constant to the C++ enumerator it mirrors, by ordinal.
template <typename E>
std::optional<E> enum_from_java(JNIEnv *env, const jobject value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  jclass cls = env->GetObjectClass(value);
  const jint code =
      env->CallIntMethod(value, env->GetMethodID(cls, "ordinal", "()I"));
  env->DeleteLocalRef(cls);
  return static_cast<E>(code);
}

std::optional<bool> boolean_from_java(JNIEnv *env, const jobject value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  jclass cls = env->GetObjectClass(value);
  const jboolean result = env->CallBooleanMethod(
      value, env->GetMethodID(cls, "booleanValue", "()Z"));
  env->DeleteLocalRef(cls);
  return result != JNI_FALSE;
}

} // namespace

std::optional<odr::Color> color_from_java(JNIEnv *env, const jobject value) {
  if (value == nullptr) {
    return std::nullopt;
  }
  jclass cls = env->GetObjectClass(value);
  const auto channel = [&](const char *name) {
    return checked_integer<std::uint8_t>(
        env->GetIntField(value, env->GetFieldID(cls, name, "I")));
  };
  const odr::Color result(channel("red"), channel("green"), channel("blue"),
                          channel("alpha"));
  env->DeleteLocalRef(cls);
  return result;
}

odr::TextStyle text_style_from_java(JNIEnv *env, const jobject style) {
  odr::TextStyle result;
  if (style == nullptr) {
    return result;
  }
  jclass cls = env->GetObjectClass(style);
  const auto field = [&](const char *name, const char *signature) {
    return env->GetObjectField(style, env->GetFieldID(cls, name, signature));
  };
  const auto take = [&](jobject value, auto convert) {
    auto converted = convert(value);
    if (value != nullptr) {
      env->DeleteLocalRef(value);
    }
    return converted;
  };

  result.font_name =
      take(field("fontName", "Ljava/lang/String;"),
           [&](const jobject value) -> std::optional<std::string> {
             if (value == nullptr) {
               return std::nullopt;
             }
             return to_string(env, static_cast<jstring>(value));
           });
  result.font_size =
      take(field("fontSize", "Lapp/opendocument/core/Measure;"),
           [&](const jobject value) { return measure_from_java(env, value); });
  result.font_weight =
      take(field("fontWeight", "Lapp/opendocument/core/FontWeight;"),
           [&](const jobject value) {
             return enum_from_java<odr::FontWeight>(env, value);
           });
  result.font_style =
      take(field("fontStyle", "Lapp/opendocument/core/FontStyle;"),
           [&](const jobject value) {
             return enum_from_java<odr::FontStyle>(env, value);
           });
  result.font_underline =
      take(field("fontUnderline", "Ljava/lang/Boolean;"),
           [&](const jobject value) { return boolean_from_java(env, value); });
  result.font_line_through =
      take(field("fontLineThrough", "Ljava/lang/Boolean;"),
           [&](const jobject value) { return boolean_from_java(env, value); });
  result.font_shadow =
      take(field("fontShadow", "Ljava/lang/String;"),
           [&](const jobject value) -> std::optional<std::string> {
             if (value == nullptr) {
               return std::nullopt;
             }
             return to_string(env, static_cast<jstring>(value));
           });
  result.font_color =
      take(field("fontColor", "Lapp/opendocument/core/Color;"),
           [&](const jobject value) { return color_from_java(env, value); });
  result.background_color =
      take(field("backgroundColor", "Lapp/opendocument/core/Color;"),
           [&](const jobject value) { return color_from_java(env, value); });
  result.font_position =
      take(field("fontPosition", "Lapp/opendocument/core/FontPosition;"),
           [&](const jobject value) {
             return enum_from_java<odr::FontPosition>(env, value);
           });
  result.hidden =
      take(field("hidden", "Ljava/lang/Boolean;"),
           [&](const jobject value) { return boolean_from_java(env, value); });

  env->DeleteLocalRef(cls);
  return result;
}

odr::TableCellStyle table_cell_style_from_java(JNIEnv *env,
                                               const jobject style) {
  odr::TableCellStyle result;
  if (style == nullptr) {
    return result;
  }
  jclass cls = env->GetObjectClass(style);
  const auto field = [&](const char *name, const char *signature) {
    return env->GetObjectField(style, env->GetFieldID(cls, name, signature));
  };
  const auto take = [&](jobject value, auto convert) {
    auto converted = convert(value);
    if (value != nullptr) {
      env->DeleteLocalRef(value);
    }
    return converted;
  };

  for (const auto &[name, signature] :
       {std::pair{"padding", "Lapp/opendocument/core/DirectionalMeasure;"},
        std::pair{"border", "Lapp/opendocument/core/DirectionalString;"}}) {
    if (const jobject value = field(name, signature); value != nullptr) {
      env->DeleteLocalRef(value);
      env->DeleteLocalRef(cls);
      throw odr::UnsupportedOperation();
    }
  }
  result.horizontal_align =
      take(field("horizontalAlign", "Lapp/opendocument/core/HorizontalAlign;"),
           [&](const jobject value) {
             return enum_from_java<odr::HorizontalAlign>(env, value);
           });
  result.vertical_align =
      take(field("verticalAlign", "Lapp/opendocument/core/VerticalAlign;"),
           [&](const jobject value) {
             return enum_from_java<odr::VerticalAlign>(env, value);
           });
  result.background_color =
      take(field("backgroundColor", "Lapp/opendocument/core/Color;"),
           [&](const jobject value) { return color_from_java(env, value); });
  result.text_rotation =
      take(field("textRotation", "Ljava/lang/Double;"),
           [&](const jobject value) -> std::optional<double> {
             if (value == nullptr) {
               return std::nullopt;
             }
             jclass boxed = env->GetObjectClass(value);
             const jdouble unboxed = env->CallDoubleMethod(
                 value, env->GetMethodID(boxed, "doubleValue", "()D"));
             env->DeleteLocalRef(boxed);
             return unboxed;
           });
  result.wrap_text =
      take(field("wrapText", "Ljava/lang/Boolean;"),
           [&](const jobject value) { return boolean_from_java(env, value); });

  env->DeleteLocalRef(cls);
  return result;
}

odr::DirectionalStyle<odr::Measure>
directional_measure_from_java(JNIEnv *env, jobject value) {
  odr::DirectionalStyle<odr::Measure> result;
  if (value == nullptr) {
    return result;
  }

  jclass cls = env->GetObjectClass(value);
  const auto side = [&](const char *name) {
    jobject measure = env->GetObjectField(
        value, env->GetFieldID(cls, name, "Lapp/opendocument/core/Measure;"));
    std::optional<odr::Measure> parsed = measure_from_java(env, measure);
    env->DeleteLocalRef(measure);
    return parsed;
  };
  result.right = side("right");
  result.top = side("top");
  result.left = side("left");
  result.bottom = side("bottom");
  env->DeleteLocalRef(cls);
  return result;
}

odr::ParagraphStyle paragraph_style_from_java(JNIEnv *env,
                                              const jobject style) {
  odr::ParagraphStyle result;
  if (style == nullptr) {
    return result;
  }
  jclass cls = env->GetObjectClass(style);
  const auto field = [&](const char *name, const char *signature) {
    return env->GetObjectField(style, env->GetFieldID(cls, name, signature));
  };

  for (const auto &[name, signature] :
       {std::pair{"direction", "Lapp/opendocument/core/TextDirection;"},
        std::pair{"lineHeight", "Lapp/opendocument/core/Measure;"},
        std::pair{"breakBefore", "Lapp/opendocument/core/BreakType;"},
        std::pair{"breakAfter", "Lapp/opendocument/core/BreakType;"}}) {
    if (const jobject value = field(name, signature); value != nullptr) {
      env->DeleteLocalRef(value);
      env->DeleteLocalRef(cls);
      throw odr::UnsupportedOperation();
    }
  }
  const jobject margin =
      field("margin", "Lapp/opendocument/core/DirectionalMeasure;");
  const odr::DirectionalStyle<odr::Measure> sides =
      directional_measure_from_java(env, margin);
  if (margin != nullptr) {
    env->DeleteLocalRef(margin);
  }
  if (sides.right.has_value() || sides.top.has_value() ||
      sides.bottom.has_value()) {
    env->DeleteLocalRef(cls);
    throw odr::UnsupportedOperation();
  }
  result.margin.left = sides.left;
  const jobject text_indent =
      field("textIndent", "Lapp/opendocument/core/Measure;");
  result.text_indent = measure_from_java(env, text_indent);
  if (text_indent != nullptr) {
    env->DeleteLocalRef(text_indent);
  }
  const jobject text_align =
      field("textAlign", "Lapp/opendocument/core/TextAlign;");
  result.text_align = enum_from_java<odr::TextAlign>(env, text_align);
  if (text_align != nullptr) {
    env->DeleteLocalRef(text_align);
  }

  env->DeleteLocalRef(cls);
  return result;
}

jobject
make_directional_string(JNIEnv *env,
                        const odr::DirectionalStyle<std::string> &style) {
  return new_object(
      env, "app/opendocument/core/DirectionalString",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
      "Ljava/lang/String;)V",
      make_string_opt(env, style.right), make_string_opt(env, style.top),
      make_string_opt(env, style.left), make_string_opt(env, style.bottom));
}

jobject make_text_style(JNIEnv *env, const odr::TextStyle &style) {
  return new_object(
      env, "app/opendocument/core/TextStyle",
      "(Ljava/lang/String;Lapp/opendocument/core/Measure;II"
      "Ljava/lang/Boolean;Ljava/lang/Boolean;Ljava/lang/String;"
      "Lapp/opendocument/core/Color;Lapp/opendocument/core/Color;I"
      "Ljava/lang/Boolean;)V",
      make_string_opt(env, style.font_name), make_measure(env, style.font_size),
      enum_code(style.font_weight), enum_code(style.font_style),
      box_boolean(env, style.font_underline),
      box_boolean(env, style.font_line_through),
      make_string_opt(env, style.font_shadow),
      make_color(env, style.font_color),
      make_color(env, style.background_color), enum_code(style.font_position),
      box_boolean(env, style.hidden));
}

jobject make_paragraph_style(JNIEnv *env, const odr::ParagraphStyle &style) {
  return new_object(
      env, "app/opendocument/core/ParagraphStyle",
      "(IILapp/opendocument/core/DirectionalMeasure;"
      "Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;II)V",
      enum_code(style.text_align), enum_code(style.direction),
      make_directional_measure(env, style.margin),
      make_measure(env, style.line_height),
      make_measure(env, style.text_indent), enum_code(style.break_before),
      enum_code(style.break_after));
}

jobject make_table_style(JNIEnv *env, const odr::TableStyle &style) {
  return new_object(env, "app/opendocument/core/TableStyle",
                    "(Lapp/opendocument/core/Measure;I"
                    "Lapp/opendocument/core/DirectionalString;"
                    "Ljava/lang/String;Ljava/lang/String;)V",
                    make_measure(env, style.width), enum_code(style.layout),
                    make_directional_string(env, style.border),
                    make_string_opt(env, style.border_inside_horizontal),
                    make_string_opt(env, style.border_inside_vertical));
}

jobject make_table_column_style(JNIEnv *env,
                                const odr::TableColumnStyle &style) {
  return new_object(env, "app/opendocument/core/TableColumnStyle",
                    "(Lapp/opendocument/core/Measure;)V",
                    make_measure(env, style.width));
}

jobject make_table_row_style(JNIEnv *env, const odr::TableRowStyle &style) {
  return new_object(env, "app/opendocument/core/TableRowStyle",
                    "(Lapp/opendocument/core/Measure;)V",
                    make_measure(env, style.height));
}

jobject make_table_cell_style(JNIEnv *env, const odr::TableCellStyle &style) {
  return new_object(
      env, "app/opendocument/core/TableCellStyle",
      "(IILapp/opendocument/core/Color;"
      "Lapp/opendocument/core/DirectionalMeasure;"
      "Lapp/opendocument/core/DirectionalString;Ljava/lang/Double;"
      "Ljava/lang/Boolean;)V",
      enum_code(style.horizontal_align), enum_code(style.vertical_align),
      make_color(env, style.background_color),
      make_directional_measure(env, style.padding),
      make_directional_string(env, style.border),
      box_double(env, style.text_rotation), box_boolean(env, style.wrap_text));
}

namespace {

jobject make_gradient_fill(JNIEnv *env,
                           const std::optional<odr::GradientFill> &gradient) {
  if (!gradient.has_value()) {
    return nullptr;
  }
  return new_object(
      env, "app/opendocument/core/GradientFill",
      "(ILapp/opendocument/core/Color;Lapp/opendocument/core/Color;DDDD)V",
      static_cast<jint>(gradient->style),
      make_color(env, gradient->start_color),
      make_color(env, gradient->end_color), gradient->angle, gradient->border,
      gradient->center_x, gradient->center_y);
}

jobject make_hatch_fill(JNIEnv *env,
                        const std::optional<odr::HatchFill> &hatch) {
  if (!hatch.has_value()) {
    return nullptr;
  }
  return new_object(
      env, "app/opendocument/core/HatchFill",
      "(ILapp/opendocument/core/Color;Lapp/opendocument/core/Measure;D)V",
      static_cast<jint>(hatch->style), make_color(env, hatch->color),
      make_measure(env, hatch->distance), hatch->rotation);
}

jobject make_bitmap_fill(JNIEnv *env,
                         const std::optional<odr::BitmapFill> &bitmap) {
  if (!bitmap.has_value()) {
    return nullptr;
  }
  jstring href = to_jstring(env, bitmap->href);
  if (href == nullptr) {
    return nullptr;
  }
  HandleGuard<odr::File> guard(1);
  jobject result = new_object(
      env, "app/opendocument/core/BitmapFill", "(JLjava/lang/String;I)V",
      guard.add(bitmap->file), href, static_cast<jint>(bitmap->repeat));
  env->DeleteLocalRef(href);
  if (result != nullptr) {
    // the Java `File` owns the handle now
    guard.release();
  }
  return result;
}

jobject make_shadow(JNIEnv *env, const std::optional<odr::Shadow> &shadow) {
  if (!shadow.has_value()) {
    return nullptr;
  }
  return new_object(
      env, "app/opendocument/core/Shadow",
      "(Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;"
      "Lapp/opendocument/core/Color;Lapp/opendocument/core/Measure;)V",
      make_measure(env, shadow->offset_x), make_measure(env, shadow->offset_y),
      make_color(env, shadow->color), make_measure(env, shadow->blur));
}

} // namespace

jobject make_graphic_style(JNIEnv *env, const odr::GraphicStyle &style) {
  return new_object(
      env, "app/opendocument/core/GraphicStyle",
      "(Lapp/opendocument/core/Measure;Lapp/opendocument/core/Color;I"
      "Lapp/opendocument/core/Color;III"
      "Lapp/opendocument/core/GradientFill;"
      "Lapp/opendocument/core/HatchFill;"
      "Lapp/opendocument/core/BitmapFill;"
      "Lapp/opendocument/core/Shadow;)V",
      make_measure(env, style.stroke_width),
      make_color(env, style.stroke_color), enum_code(style.stroke_cap),
      make_color(env, style.fill_color), enum_code(style.vertical_align),
      enum_code(style.text_wrap), enum_code(style.horizontal_position),
      make_gradient_fill(env, style.fill_gradient),
      make_hatch_fill(env, style.fill_hatch),
      make_bitmap_fill(env, style.fill_bitmap), make_shadow(env, style.shadow));
}

jobject make_page_layout(JNIEnv *env, const odr::PageLayout &layout) {
  return new_object(
      env, "app/opendocument/core/PageLayout",
      "(Lapp/opendocument/core/Measure;Lapp/opendocument/core/Measure;I"
      "Lapp/opendocument/core/DirectionalMeasure;"
      "Lapp/opendocument/core/Color;I)V",
      make_measure(env, layout.width), make_measure(env, layout.height),
      enum_code(layout.print_orientation),
      make_directional_measure(env, layout.margin),
      make_color(env, layout.background_color), enum_code(layout.direction));
}

jobject make_table_dimensions(JNIEnv *env,
                              const odr::TableDimensions &dimensions) {
  return new_object(env, "app/opendocument/core/TableDimensions", "(II)V",
                    checked_integer<jint>(dimensions.rows),
                    checked_integer<jint>(dimensions.columns));
}

jobject make_html_sheet_cut(JNIEnv *env,
                            const std::optional<odr::HtmlSheetCut> &cut) {
  if (!cut.has_value()) {
    return nullptr;
  }
  return new_object(env, "app/opendocument/core/HtmlSheetCut",
                    "(Lapp/opendocument/core/TableDimensions;Lapp/opendocument/"
                    "core/TableDimensions;)V",
                    make_table_dimensions(env, cut->content),
                    make_table_dimensions(env, cut->rendered));
}

jobject make_html_page_size(JNIEnv *env,
                            const std::optional<odr::HtmlPageSize> &size) {
  if (!size.has_value()) {
    return nullptr;
  }
  return new_object(env, "app/opendocument/core/HtmlPageSize", "(DD)V",
                    static_cast<jdouble>(size->width),
                    static_cast<jdouble>(size->height));
}

jobject make_table_position(JNIEnv *env, const odr::TablePosition &position) {
  return new_object(env, "app/opendocument/core/TablePosition", "(II)V",
                    checked_integer<jint>(position.column),
                    checked_integer<jint>(position.row));
}

jobject make_file_meta(JNIEnv *env, const odr::FileMeta &meta) {
  return new_object(
      env, "app/opendocument/core/FileMeta",
      "(ILjava/lang/String;ZILjava/lang/Long;Ljava/lang/String;"
      "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
      "Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
      "Ljava/lang/String;)V",
      static_cast<jint>(meta.type), to_jstring(env, meta.mimetype),
      static_cast<jboolean>(meta.password_encrypted),
      static_cast<jint>(meta.document_type), box_long(env, meta.entry_count),
      make_string_opt(env, meta.title), make_string_opt(env, meta.author),
      make_string_opt(env, meta.subject), make_string_opt(env, meta.keywords),
      make_string_opt(env, meta.creator), make_string_opt(env, meta.producer),
      make_string_opt(env, meta.creation_date),
      make_string_opt(env, meta.modification_date));
}

jobject
make_file_type_capabilities(JNIEnv *env,
                            const odr::FileTypeCapabilities &capabilities) {
  return new_object(env, "app/opendocument/core/FileTypeCapabilities",
                    "(ZZZZZZZZZZZ)V",
                    static_cast<jboolean>(capabilities.detect_by_content),
                    static_cast<jboolean>(capabilities.open),
                    static_cast<jboolean>(capabilities.decrypt),
                    static_cast<jboolean>(capabilities.translate_html),
                    static_cast<jboolean>(capabilities.translate_text),
                    static_cast<jboolean>(capabilities.color_scheme),
                    static_cast<jboolean>(capabilities.edit),
                    static_cast<jboolean>(capabilities.save),
                    static_cast<jboolean>(capabilities.encrypt),
                    static_cast<jboolean>(capabilities.annotate),
                    static_cast<jboolean>(capabilities.create));
}

jobject make_pdf_permissions(JNIEnv *env,
                             const odr::PdfPermissions &permissions) {
  return new_object(env, "app/opendocument/core/PdfPermissions", "(ZZZZZZZZ)V",
                    static_cast<jboolean>(permissions.print),
                    static_cast<jboolean>(permissions.modify_contents),
                    static_cast<jboolean>(permissions.copy),
                    static_cast<jboolean>(permissions.modify_annotations),
                    static_cast<jboolean>(permissions.fill_forms),
                    static_cast<jboolean>(permissions.copy_for_accessibility),
                    static_cast<jboolean>(permissions.assemble),
                    static_cast<jboolean>(permissions.print_high_quality));
}

jobject html_config_to_java(JNIEnv *env, const odr::HtmlConfig &config) {
  jclass cls = env->FindClass("app/opendocument/core/HtmlConfig");
  if (cls == nullptr) {
    return nullptr;
  }
  jmethodID ctor = env->GetMethodID(cls, "<init>", "()V");
  jobject result = env->NewObject(cls, ctor);

  const auto set_string = [&](const char *name, const std::string &value) {
    env->SetObjectField(result,
                        env->GetFieldID(cls, name, "Ljava/lang/String;"),
                        to_jstring(env, value));
  };
  const auto set_boolean = [&](const char *name, const bool value) {
    env->SetBooleanField(result, env->GetFieldID(cls, name, "Z"),
                         static_cast<jboolean>(value));
  };
  const auto set_int = [&](const char *name, const jint value) {
    env->SetIntField(result, env->GetFieldID(cls, name, "I"), value);
  };
  const auto set_double = [&](const char *name, const double value) {
    env->SetDoubleField(result, env->GetFieldID(cls, name, "D"), value);
  };
  const auto set_long = [&](const char *name, const jlong value) {
    env->SetLongField(result, env->GetFieldID(cls, name, "J"), value);
  };
  const auto set_object = [&](const char *name, const char *signature,
                              jobject value) {
    env->SetObjectField(result, env->GetFieldID(cls, name, signature), value);
  };

  set_string("documentOutputFileName", config.document_output_file_name);
  set_string("slideOutputFileName", config.slide_output_file_name);
  set_string("sheetOutputFileName", config.sheet_output_file_name);
  set_string("pageOutputFileName", config.page_output_file_name);
  set_boolean("embedImages", config.embed_images);
  set_boolean("embedFonts", config.embed_fonts);
  set_boolean("allowExternalContent", config.allow_external_content);
  set_boolean("embedShippedResources", config.embed_shipped_resources);
  set_string("resourcePath", config.resource_path);
  set_boolean("relativeResourcePaths", config.relative_resource_paths);
  set_boolean("editable", config.editable);
  set_object("editingScope", "Lapp/opendocument/core/HtmlEditingScope;",
             enum_from_code(env, "app/opendocument/core/HtmlEditingScope",
                            static_cast<jint>(config.editing_scope)));
  set_object("editingFramePrompt", "Ljava/lang/String;",
             make_string_opt(env, config.editing_frame_prompt));
  set_boolean("collaborativeEditing", config.collaborative_editing);
  set_boolean("keyboardNavigation", config.keyboard_navigation);
  set_boolean("keyboardShortcuts", config.keyboard_shortcuts);
  set_object("sheetEditOnClick", "Ljava/lang/Boolean;",
             box_boolean(env, config.sheet_edit_on_click));
  set_string("hostMessageHandler", config.host_message_handler);
  set_string("hostOrigin", config.host_origin);
  set_boolean("textDocumentMargin", config.text_document_margin);
  set_boolean("textDocumentPagination", config.text_document_pagination);
  set_boolean("textDocumentPageBreaks", config.text_document_page_breaks);
  set_boolean("textDocumentPageBorders", config.text_document_page_borders);
  set_boolean("textDocumentPageAnimation", config.text_document_page_animation);
  set_double("textScale", config.text_scale);
  set_object("colorScheme", "Lapp/opendocument/core/HtmlColorScheme;",
             enum_from_code(env, "app/opendocument/core/HtmlColorScheme",
                            static_cast<jint>(config.color_scheme)));
  set_object("spreadsheetLimit", "Lapp/opendocument/core/TableDimensions;",
             config.spreadsheet_limit.has_value()
                 ? make_table_dimensions(env, *config.spreadsheet_limit)
                 : nullptr);
  set_object("spreadsheetCellLimit", "Ljava/lang/Long;",
             box_long(env, config.spreadsheet_cell_limit));
  set_boolean("spreadsheetLimitByContent", config.spreadsheet_limit_by_content);
  set_boolean("spreadsheetGrid", config.spreadsheet_grid);
  set_long("spreadsheetStyleBuffer",
           checked_integer<jlong>(config.spreadsheet_style_buffer));
  set_object("spreadsheetGridlines",
             "Lapp/opendocument/core/HtmlTableGridlines;",
             enum_from_code(env, "app/opendocument/core/HtmlTableGridlines",
                            static_cast<jint>(config.spreadsheet_gridlines)));
  set_object("viewportMode", "Lapp/opendocument/core/HtmlViewportMode;",
             enum_from_code(env, "app/opendocument/core/HtmlViewportMode",
                            static_cast<jint>(config.viewport_mode)));
  set_object(
      "spreadsheetViewportMode", "Lapp/opendocument/core/HtmlViewportMode;",
      enum_from_code(env, "app/opendocument/core/HtmlViewportMode",
                     config.spreadsheet_viewport_mode.has_value()
                         ? static_cast<jint>(*config.spreadsheet_viewport_mode)
                         : -1));
  set_object("pageLayout", "Lapp/opendocument/core/HtmlPageLayout;",
             enum_from_code(env, "app/opendocument/core/HtmlPageLayout",
                            static_cast<jint>(config.page_layout)));
  set_boolean("pageBorders", config.page_borders);
  set_object("viewportContent", "Ljava/lang/String;",
             make_string_opt(env, config.viewport_content));
  set_object("viewportWidth", "Ljava/lang/Integer;",
             box_integer(env, config.viewport_width));
  set_object("initialZoom", "Ljava/lang/Double;",
             box_double(env, config.initial_zoom));
  set_boolean("lazyLayout", config.lazy_layout);
  set_boolean("lazyLoading", config.lazy_loading);
  set_object("minContentMargin", "Lapp/opendocument/core/DirectionalMeasure;",
             make_directional_measure(env, config.min_content_margin));
  set_string("nameSuffix", config.name_suffix);
  set_boolean("fragment", config.fragment);
  set_boolean("formatHtml", config.format_html);
  set_int("htmlIndent", config.html_indent);
  set_string("htmlIndentString", config.html_indent_string);
  set_int("pageRangeBegin", checked_integer<jint>(config.page_range_begin));
  set_object("pageRangeEnd", "Ljava/lang/Integer;",
             box_integer(env, config.page_range_end));
  set_object("pdfTextMode", "Lapp/opendocument/core/PdfTextMode;",
             enum_from_code(env, "app/opendocument/core/PdfTextMode",
                            static_cast<jint>(config.pdf_text_mode)));
  {
    jclass string_cls = env->FindClass("java/lang/String");
    const auto font_count =
        checked_integer<jsize>(config.pdf_dual_layer_fallback_fonts.size());
    jobjectArray fonts = env->NewObjectArray(font_count, string_cls, nullptr);
    for (jsize i = 0; i < font_count; ++i) {
      jstring font = to_jstring(env, config.pdf_dual_layer_fallback_fonts[i]);
      env->SetObjectArrayElement(fonts, i, font);
      env->DeleteLocalRef(font);
    }
    set_object("pdfDualLayerFallbackFonts", "[Ljava/lang/String;", fonts);
    env->DeleteLocalRef(string_cls);
  }
  {
    jclass source_cls = env->FindClass(font_source_class);
    const auto count = checked_integer<jsize>(config.font_sources.size());
    jobjectArray sources = env->NewObjectArray(count, source_cls, nullptr);
    for (jsize i = 0; i < count; ++i) {
      jobject source = font_source_to_java(env, config.font_sources[i]);
      env->SetObjectArrayElement(sources, i, source);
      env->DeleteLocalRef(source);
    }
    set_object("fontSources", "[Lapp/opendocument/core/HtmlFontSource;",
               sources);
    env->DeleteLocalRef(source_cls);
  }
  set_double("pdfDualLayerFallbackFontSizeAdjust",
             config.pdf_dual_layer_fallback_font_size_adjust);
  set_boolean("pdfAnnotationMarkOnSelection",
              config.pdf_annotation_mark_on_selection);
  set_boolean("pdfEnforcePermissions", config.pdf_enforce_permissions);
  set_object("outputPath", "Ljava/lang/String;",
             make_string_opt(env, config.output_path));

  env->DeleteLocalRef(cls);
  return result;
}

odr::HtmlConfig html_config_from_java(JNIEnv *env, jobject config) {
  // Start from the C++ defaults so unexposed members (resource_locator) keep
  // their standard values.
  odr::HtmlConfig result;
  if (config == nullptr) {
    return result;
  }

  jclass cls = env->GetObjectClass(config);

  const auto get_string = [&](const char *name) {
    auto value = static_cast<jstring>(env->GetObjectField(
        config, env->GetFieldID(cls, name, "Ljava/lang/String;")));
    return to_string(env, value);
  };
  const auto get_string_opt =
      [&](const char *name) -> std::optional<std::string> {
    auto value = static_cast<jstring>(env->GetObjectField(
        config, env->GetFieldID(cls, name, "Ljava/lang/String;")));
    if (value == nullptr) {
      return std::nullopt;
    }
    return to_string(env, value);
  };
  const auto get_boolean = [&](const char *name) {
    return env->GetBooleanField(config, env->GetFieldID(cls, name, "Z")) !=
           JNI_FALSE;
  };
  const auto get_int = [&](const char *name) {
    return env->GetIntField(config, env->GetFieldID(cls, name, "I"));
  };
  const auto get_double = [&](const char *name) {
    return env->GetDoubleField(config, env->GetFieldID(cls, name, "D"));
  };
  const auto get_long = [&](const char *name) {
    return env->GetLongField(config, env->GetFieldID(cls, name, "J"));
  };
  const auto get_object = [&](const char *name, const char *signature) {
    return env->GetObjectField(config, env->GetFieldID(cls, name, signature));
  };

  result.document_output_file_name = get_string("documentOutputFileName");
  result.slide_output_file_name = get_string("slideOutputFileName");
  result.sheet_output_file_name = get_string("sheetOutputFileName");
  result.page_output_file_name = get_string("pageOutputFileName");
  result.embed_images = get_boolean("embedImages");
  result.embed_fonts = get_boolean("embedFonts");
  result.allow_external_content = get_boolean("allowExternalContent");
  result.embed_shipped_resources = get_boolean("embedShippedResources");
  if (const auto resource_path = get_string_opt("resourcePath");
      resource_path.has_value()) {
    result.resource_path = *resource_path;
  }
  result.relative_resource_paths = get_boolean("relativeResourcePaths");
  result.editable = get_boolean("editable");
  {
    const jint code = enum_ordinal(
        env,
        get_object("editingScope", "Lapp/opendocument/core/HtmlEditingScope;"));
    if (code >= 0) {
      result.editing_scope = static_cast<odr::HtmlEditingScope>(code);
    }
  }
  result.editing_frame_prompt = get_string_opt("editingFramePrompt");
  result.collaborative_editing = get_boolean("collaborativeEditing");
  result.keyboard_navigation = get_boolean("keyboardNavigation");
  result.keyboard_shortcuts = get_boolean("keyboardShortcuts");
  {
    jobject on_click = get_object("sheetEditOnClick", "Ljava/lang/Boolean;");
    result.sheet_edit_on_click = boolean_from_java(env, on_click);
    env->DeleteLocalRef(on_click);
  }
  result.host_message_handler = get_string("hostMessageHandler");
  result.host_origin = get_string("hostOrigin");
  result.text_document_margin = get_boolean("textDocumentMargin");
  result.text_document_pagination = get_boolean("textDocumentPagination");
  result.text_document_page_breaks = get_boolean("textDocumentPageBreaks");
  result.text_document_page_borders = get_boolean("textDocumentPageBorders");
  result.text_document_page_animation =
      get_boolean("textDocumentPageAnimation");
  result.text_scale = get_double("textScale");
  {
    const jint code = enum_ordinal(
        env,
        get_object("colorScheme", "Lapp/opendocument/core/HtmlColorScheme;"));
    if (code >= 0) {
      result.color_scheme = static_cast<odr::HtmlColorScheme>(code);
    }
  }
  {
    jobject limit = get_object("spreadsheetLimit",
                               "Lapp/opendocument/core/TableDimensions;");
    if (limit == nullptr) {
      result.spreadsheet_limit = std::nullopt;
    } else {
      jclass dimensions_cls = env->GetObjectClass(limit);
      const jint rows =
          env->GetIntField(limit, env->GetFieldID(dimensions_cls, "rows", "I"));
      const jint columns = env->GetIntField(
          limit, env->GetFieldID(dimensions_cls, "columns", "I"));
      result.spreadsheet_limit =
          odr::TableDimensions(checked_integer<std::uint32_t>(rows),
                               checked_integer<std::uint32_t>(columns));
      env->DeleteLocalRef(dimensions_cls);
    }
  }
  {
    jobject cell_limit = get_object("spreadsheetCellLimit", "Ljava/lang/Long;");
    if (cell_limit == nullptr) {
      result.spreadsheet_cell_limit = std::nullopt;
    } else {
      jclass long_cls = env->GetObjectClass(cell_limit);
      jmethodID long_value = env->GetMethodID(long_cls, "longValue", "()J");
      result.spreadsheet_cell_limit = checked_integer<std::uint64_t>(
          env->CallLongMethod(cell_limit, long_value));
      env->DeleteLocalRef(long_cls);
    }
  }
  result.spreadsheet_style_buffer =
      checked_integer<std::uint64_t>(get_long("spreadsheetStyleBuffer"));
  result.spreadsheet_limit_by_content =
      get_boolean("spreadsheetLimitByContent");
  result.spreadsheet_grid = get_boolean("spreadsheetGrid");
  {
    const jint code = enum_ordinal(
        env, get_object("spreadsheetGridlines",
                        "Lapp/opendocument/core/HtmlTableGridlines;"));
    if (code >= 0) {
      result.spreadsheet_gridlines = static_cast<odr::HtmlTableGridlines>(code);
    }
  }
  {
    const jint code = enum_ordinal(
        env,
        get_object("viewportMode", "Lapp/opendocument/core/HtmlViewportMode;"));
    if (code >= 0) {
      result.viewport_mode = static_cast<odr::HtmlViewportMode>(code);
    }
  }
  {
    const jint code = enum_ordinal(
        env, get_object("spreadsheetViewportMode",
                        "Lapp/opendocument/core/HtmlViewportMode;"));
    result.spreadsheet_viewport_mode =
        code < 0 ? std::nullopt
                 : std::make_optional(static_cast<odr::HtmlViewportMode>(code));
  }
  {
    const jint code =
        enum_ordinal(env, get_object("pageLayout",
                                     "Lapp/opendocument/core/HtmlPageLayout;"));
    if (code >= 0) {
      result.page_layout = static_cast<odr::HtmlPageLayout>(code);
    }
  }
  result.page_borders = get_boolean("pageBorders");
  result.viewport_content = get_string_opt("viewportContent");
  {
    jobject width = get_object("viewportWidth", "Ljava/lang/Integer;");
    if (width == nullptr) {
      result.viewport_width = std::nullopt;
    } else {
      jclass integer_cls = env->GetObjectClass(width);
      jmethodID int_value = env->GetMethodID(integer_cls, "intValue", "()I");
      result.viewport_width =
          checked_integer<std::uint32_t>(env->CallIntMethod(width, int_value));
      env->DeleteLocalRef(integer_cls);
    }
    env->DeleteLocalRef(width);
  }
  {
    jobject zoom = get_object("initialZoom", "Ljava/lang/Double;");
    if (zoom == nullptr) {
      result.initial_zoom = std::nullopt;
    } else {
      jclass double_cls = env->GetObjectClass(zoom);
      jmethodID double_value =
          env->GetMethodID(double_cls, "doubleValue", "()D");
      result.initial_zoom = env->CallDoubleMethod(zoom, double_value);
      env->DeleteLocalRef(double_cls);
    }
    env->DeleteLocalRef(zoom);
  }
  result.lazy_layout = get_boolean("lazyLayout");
  result.lazy_loading = get_boolean("lazyLoading");
  {
    jobject margin = get_object("minContentMargin",
                                "Lapp/opendocument/core/DirectionalMeasure;");
    result.min_content_margin = directional_measure_from_java(env, margin);
    env->DeleteLocalRef(margin);
  }
  result.name_suffix = get_string("nameSuffix");
  result.fragment = get_boolean("fragment");
  result.format_html = get_boolean("formatHtml");
  result.html_indent = checked_integer<std::uint8_t>(get_int("htmlIndent"));
  result.html_indent_string = get_string("htmlIndentString");
  result.page_range_begin =
      checked_integer<std::uint32_t>(get_int("pageRangeBegin"));
  {
    jobject end = get_object("pageRangeEnd", "Ljava/lang/Integer;");
    if (end == nullptr) {
      result.page_range_end = std::nullopt;
    } else {
      jclass integer_cls = env->GetObjectClass(end);
      jmethodID int_value = env->GetMethodID(integer_cls, "intValue", "()I");
      result.page_range_end =
          checked_integer<std::uint32_t>(env->CallIntMethod(end, int_value));
      env->DeleteLocalRef(integer_cls);
    }
  }
  {
    const jint code = enum_ordinal(
        env, get_object("pdfTextMode", "Lapp/opendocument/core/PdfTextMode;"));
    if (code >= 0) {
      result.pdf_text_mode = static_cast<odr::PdfTextMode>(code);
    }
  }
  {
    auto fonts = static_cast<jobjectArray>(
        get_object("pdfDualLayerFallbackFonts", "[Ljava/lang/String;"));
    if (fonts != nullptr) {
      const jsize length = env->GetArrayLength(fonts);
      result.pdf_dual_layer_fallback_fonts.clear();
      for (jsize i = 0; i < length; ++i) {
        auto font = static_cast<jstring>(env->GetObjectArrayElement(fonts, i));
        result.pdf_dual_layer_fallback_fonts.push_back(to_string(env, font));
        env->DeleteLocalRef(font);
      }
    }
  }
  {
    auto sources = static_cast<jobjectArray>(
        get_object("fontSources", "[Lapp/opendocument/core/HtmlFontSource;"));
    if (sources != nullptr) {
      const jsize length = env->GetArrayLength(sources);
      result.font_sources.clear();
      for (jsize i = 0; i < length; ++i) {
        jobject source = env->GetObjectArrayElement(sources, i);
        if (std::optional<odr::HtmlFontSource> read =
                font_source_from_java(env, source);
            read.has_value()) {
          result.font_sources.push_back(std::move(*read));
        }
        env->DeleteLocalRef(source);
      }
    }
  }
  result.pdf_dual_layer_fallback_font_size_adjust =
      get_double("pdfDualLayerFallbackFontSizeAdjust");
  result.pdf_annotation_mark_on_selection =
      get_boolean("pdfAnnotationMarkOnSelection");
  result.pdf_enforce_permissions = get_boolean("pdfEnforcePermissions");
  result.output_path = get_string_opt("outputPath");

  env->DeleteLocalRef(cls);
  return result;
}

} // namespace odr_jni
