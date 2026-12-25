#pragma once

#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

#include <jni.h>

#include <optional>
#include <string>
#include <string_view>

namespace odr_jni {

/// `NewObject` of @p class_name through the constructor of @p signature;
/// nullptr with a pending exception where that fails.
jobject new_object(JNIEnv *env, const char *class_name, const char *signature,
                   ...);

// C++ to Java; optionals map to null.
jstring make_string_opt(JNIEnv *env, const std::optional<std::string> &value);
jobject make_integer_opt(JNIEnv *env, const std::optional<std::int32_t> &value);
jobject make_measure(JNIEnv *env, const odr::Measure &value);
jobject make_measure(JNIEnv *env, const std::optional<odr::Measure> &value);
jobject make_color(JNIEnv *env, const std::optional<odr::Color> &value);
jobject make_directional_measure(JNIEnv *env,
                                 const odr::DirectionalStyle<odr::Measure> &);
jobject make_directional_string(JNIEnv *env,
                                const odr::DirectionalStyle<std::string> &);
jobject make_text_style(JNIEnv *env, const odr::TextStyle &style);
jobject make_paragraph_style(JNIEnv *env, const odr::ParagraphStyle &style);
jobject make_table_style(JNIEnv *env, const odr::TableStyle &style);
jobject make_table_column_style(JNIEnv *env,
                                const odr::TableColumnStyle &style);
jobject make_table_row_style(JNIEnv *env, const odr::TableRowStyle &style);
jobject make_table_cell_style(JNIEnv *env, const odr::TableCellStyle &style);
jobject make_graphic_style(JNIEnv *env, const odr::GraphicStyle &style);
jobject
make_drawing_transform(JNIEnv *env,
                       const std::optional<odr::DrawingTransform> &transform);
jobject make_drawing_path(JNIEnv *env,
                          const std::optional<odr::DrawingPath> &path);
jobject make_drawing_line(JNIEnv *env,
                          const std::optional<odr::DrawingLine> &line);
jobject make_page_layout(JNIEnv *env, const odr::PageLayout &layout);
jobject make_table_dimensions(JNIEnv *env,
                              const odr::TableDimensions &dimensions);
jobject make_table_position(JNIEnv *env, const odr::TablePosition &position);
/// `nullptr` where nothing was cut.
jobject make_html_sheet_cut(JNIEnv *env,
                            const std::optional<odr::HtmlSheetCut> &cut);
jobject make_html_page_size(JNIEnv *env,
                            const std::optional<odr::HtmlPageSize> &size);
jobject make_file_meta(JNIEnv *env, const odr::FileMeta &meta);
jobject make_file_type_capabilities(JNIEnv *env,
                                    const odr::FileTypeCapabilities &);
jobject make_pdf_permissions(JNIEnv *env, const odr::PdfPermissions &);

jobject html_config_to_java(JNIEnv *env, const odr::HtmlConfig &config);
odr::HtmlConfig html_config_from_java(JNIEnv *env, jobject config);
/// `nullopt` for a null reference.
std::optional<odr::Measure> measure_from_java(JNIEnv *env, jobject value);
/// `nullopt` for a null reference.
std::optional<odr::Color> color_from_java(JNIEnv *env, jobject value);
/// The fields a Java `TextStyle` states.
odr::TextStyle text_style_from_java(JNIEnv *env, jobject style);
/// The fields a Java `TableCellStyle` states; a padding or a border is
/// refused, since no engine writes one.
odr::TableCellStyle table_cell_style_from_java(JNIEnv *env, jobject style);
/// The fields a Java `ParagraphStyle` states; any but `textAlign`,
/// `margin.left` and `textIndent` is refused, since no engine writes one.
odr::ParagraphStyle paragraph_style_from_java(JNIEnv *env, jobject style);

/// Optional enum to a Java-side code; -1 encodes absent.
template <typename E> jint enum_code(const std::optional<E> &value) {
  return value.has_value() ? static_cast<jint>(*value) : jint{-1};
}

} // namespace odr_jni
