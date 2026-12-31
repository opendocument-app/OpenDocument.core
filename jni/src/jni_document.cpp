#include "jni_convert.hpp"
#include "odr_jni.hpp"

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/filesystem.hpp>
#include <odr/html.hpp>
#include <odr/quantity.hpp>

#include <optional>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {

using odr_jni::checked_integer;
using odr_jni::color_from_java;
using odr_jni::destroy_handle;
using odr_jni::from_handle;
using odr_jni::guarded;
using odr_jni::HandleGuard;
using odr_jni::make_handle;
using odr_jni::measure_from_java;
using odr_jni::to_jbytes;
using odr_jni::to_jstring;
using odr_jni::to_string;

jobject make_list_level(JNIEnv *env, const odr::ListLevel &level) {
  return odr_jni::new_object(
      env, "app/opendocument/core/ListLevel", "(ILjava/lang/String;I)V",
      static_cast<jint>(level.format()), to_jstring(env, level.label()),
      checked_integer<jint>(level.start()));
}

jobjectArray make_refused_edits(JNIEnv *env,
                                const std::vector<odr::RefusedEdit> &edits) {
  jclass cls = env->FindClass("app/opendocument/core/RefusedEdit");
  if (cls == nullptr) {
    return nullptr;
  }
  jobjectArray result =
      env->NewObjectArray(checked_integer<jsize>(edits.size()), cls, nullptr);
  env->DeleteLocalRef(cls);
  if (result == nullptr) {
    return nullptr;
  }
  for (std::size_t i = 0; i < edits.size(); ++i) {
    jstring op = to_jstring(env, edits[i].op());
    jstring message = to_jstring(env, edits[i].message());
    jobject edit = odr_jni::new_object(
        env, "app/opendocument/core/RefusedEdit",
        "(ILjava/lang/String;Ljava/lang/String;)V",
        checked_integer<jint>(edits[i].index()), op, message);
    if (edit == nullptr) {
      return nullptr;
    }
    env->SetObjectArrayElement(result, checked_integer<jsize>(i), edit);
    env->DeleteLocalRef(edit);
    env->DeleteLocalRef(message);
    env->DeleteLocalRef(op);
  }
  return result;
}

jobjectArray make_list_levels(JNIEnv *env,
                              const std::vector<odr::ListLevel> &levels) {
  jclass cls = env->FindClass("app/opendocument/core/ListLevel");
  if (cls == nullptr) {
    return nullptr;
  }
  jobjectArray result =
      env->NewObjectArray(checked_integer<jsize>(levels.size()), cls, nullptr);
  env->DeleteLocalRef(cls);
  if (result == nullptr) {
    return nullptr;
  }
  for (std::size_t i = 0; i < levels.size(); ++i) {
    jobject level = make_list_level(env, levels[i]);
    if (level == nullptr) {
      return nullptr;
    }
    env->SetObjectArrayElement(result, checked_integer<jsize>(i), level);
    env->DeleteLocalRef(level);
  }
  return result;
}

odr::Element &element(jlong handle) {
  return *from_handle<odr::Element>(handle);
}

/// Elements cross JNI as plain `odr::Element` copies; typed Java views
/// re-derive the typed C++ view per call via `as_*`.
jlong wrap_element(const odr::Element value) {
  if (!value) {
    return 0;
  }
  return make_handle(value);
}

template <typename Range>
jlongArray wrap_elements(JNIEnv *env, const Range &range) {
  HandleGuard<odr::Element> guard;
  for (const odr::Element &value : range) {
    guard.add(value);
  }
  const std::vector<jlong> &handles = guard.handles();
  jlongArray result = env->NewLongArray(checked_integer<jsize>(handles.size()));
  if (result == nullptr) {
    return nullptr;
  }
  env->SetLongArrayRegion(result, 0, checked_integer<jsize>(handles.size()),
                          handles.data());
  guard.release();
  return result;
}

odr::Measure text_box_measure(JNIEnv *env, const jobject value) {
  const std::optional<odr::Measure> result = measure_from_java(env, value);
  if (!result.has_value()) {
    throw std::invalid_argument("a frame's box needs every length");
  }
  return *result;
}

std::string bytes_of(JNIEnv *env, const jbyteArray array) {
  if (array == nullptr) {
    throw std::invalid_argument("a picture needs data");
  }
  std::string result(checked_integer<std::size_t>(env->GetArrayLength(array)),
                     '\0');
  env->GetByteArrayRegion(array, 0, checked_integer<jsize>(result.size()),
                          reinterpret_cast<jbyte *>(result.data()));
  return result;
}

std::vector<double> doubles_of(JNIEnv *env, const jdoubleArray array) {
  if (array == nullptr) {
    throw std::invalid_argument("a stroke needs points");
  }
  std::vector<double> result(
      checked_integer<std::size_t>(env->GetArrayLength(array)));
  env->GetDoubleArrayRegion(array, 0, checked_integer<jsize>(result.size()),
                            result.data());
  return result;
}

odr::Color stroke_color(JNIEnv *env, const jobject value) {
  const std::optional<odr::Color> result = color_from_java(env, value);
  if (!result.has_value()) {
    throw std::invalid_argument("a stroke needs a color");
  }
  return *result;
}

} // namespace

// app.opendocument.core.Document

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_destroy(JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::Document>(env, handle);
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_editNative(JNIEnv *env, jobject,
                                               jlong handle, jstring diff) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->edit(to_string(env, diff));
  });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_Document_editFittingNative(JNIEnv *env, jobject,
                                                      jlong handle,
                                                      jstring operations) {
  return guarded(env, [&] {
    return make_refused_edits(env,
                              from_handle<odr::Document>(handle)->edit_fitting(
                                  to_string(env, operations)));
  });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_app_opendocument_core_Document_recalculateNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return guarded(env, [&]() -> jintArray {
    const odr::Document &document = *from_handle<odr::Document>(handle);
    const odr::Recalculation result =
        document.document_type() == odr::DocumentType::spreadsheet
            ? document.as_spreadsheet().recalculate()
            : odr::Recalculation();
    // three counts, then each position as its sheet, column and row
    std::vector<jint> stated;
    for (const auto *positions :
         {&result.changed(), &result.circular(), &result.unevaluated()}) {
      stated.push_back(checked_integer<jint>(positions->size()));
    }
    for (const auto *positions :
         {&result.changed(), &result.circular(), &result.unevaluated()}) {
      for (const odr::SheetPosition &position : *positions) {
        stated.push_back(checked_integer<jint>(position.sheet));
        stated.push_back(checked_integer<jint>(position.cell.column));
        stated.push_back(checked_integer<jint>(position.cell.row));
      }
    }
    jintArray array = env->NewIntArray(checked_integer<jsize>(stated.size()));
    if (array == nullptr) {
      return nullptr;
    }
    env->SetIntArrayRegion(array, 0, checked_integer<jsize>(stated.size()),
                           stated.data());
    return array;
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Document_isEditableNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(
        from_handle<odr::Document>(handle)->is_editable());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Document_isSavableNative(JNIEnv *env, jobject,
                                                    jlong handle,
                                                    jboolean encrypted) {
  return guarded(env, [&] {
    return static_cast<jboolean>(
        from_handle<odr::Document>(handle)->is_savable(encrypted != JNI_FALSE));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_removePasswordNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  guarded(env, [&] { from_handle<odr::Document>(handle)->remove_password(); });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_saveNative(JNIEnv *env, jobject,
                                               jlong handle, jstring path) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->save(to_string(env, path));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_saveEncryptedNative(JNIEnv *env, jobject,
                                                        jlong handle,
                                                        jstring path,
                                                        jstring password) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->save(to_string(env, path),
                                             to_string(env, password));
  });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_Document_saveToMemoryNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return guarded(env, [&] {
    std::ostringstream out;
    from_handle<odr::Document>(handle)->save(out);
    return to_jbytes(env, out.str());
  });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_Document_saveToMemoryEncryptedNative(
    JNIEnv *env, jobject, jlong handle, jstring password) {
  return guarded(env, [&] {
    std::ostringstream out;
    from_handle<odr::Document>(handle)->save(out, to_string(env, password));
    return to_jbytes(env, out.str());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Document_fileTypeNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(from_handle<odr::Document>(handle)->file_type());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Document_documentTypeNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(
        from_handle<odr::Document>(handle)->document_type());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Document_localeNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_string_opt(
        env, from_handle<odr::Document>(handle)->locale());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_rootElementNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->root_element());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_elementByIdNative(JNIEnv *env, jobject,
                                                      jlong handle,
                                                      jlong identifier) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->element_by_id(
        static_cast<odr::ElementIdentifier>(identifier)));
  });
}

// Structural edits. A zero element handle is the element that does not exist,
// which `splitParagraph` takes to mean "move every child".

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_removeNative(JNIEnv *env, jobject,
                                                 jlong handle,
                                                 jlong element_handle) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->remove(element(element_handle));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertTextBeforeNative(JNIEnv *env, jobject,
                                                           jlong handle,
                                                           jlong anchor_handle,
                                                           jstring text) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->insert_text_before(
        element(anchor_handle).as_text(), to_string(env, text)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertTextAfterNative(JNIEnv *env, jobject,
                                                          jlong handle,
                                                          jlong anchor_handle,
                                                          jstring text) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->insert_text_after(
        element(anchor_handle).as_text(), to_string(env, text)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_appendTextNative(JNIEnv *env, jobject,
                                                     jlong handle,
                                                     jlong parent_handle,
                                                     jstring text) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->append_text(
        element(parent_handle), to_string(env, text)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertImageNative(
    JNIEnv *env, jobject, jlong handle, jlong anchor_handle, jboolean after,
    jbyteArray data, jstring media_type, jobject width, jobject height) {
  return guarded(env, [&] {
    const odr::Document &document = *from_handle<odr::Document>(handle);
    const odr::Text anchor = element(anchor_handle).as_text();
    const std::string bytes = bytes_of(env, data);
    const std::string type = to_string(env, media_type);
    const odr::Measure w = text_box_measure(env, width);
    const odr::Measure h = text_box_measure(env, height);
    return wrap_element(
        after == JNI_TRUE
            ? document.insert_image_after(anchor, bytes, type, w, h)
            : document.insert_image_before(anchor, bytes, type, w, h));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertAnnotationNative(
    JNIEnv *env, jobject, jlong handle, jlong anchor_handle, jboolean after,
    jstring author, jstring date, jstring text) {
  return guarded(env, [&] {
    const odr::Document &document = *from_handle<odr::Document>(handle);
    const odr::Text anchor = element(anchor_handle).as_text();
    const std::string a = to_string(env, author);
    const std::string d = to_string(env, date);
    const std::string t = to_string(env, text);
    return wrap_element(
        after == JNI_TRUE ? document.insert_annotation_after(anchor, a, d, t)
                          : document.insert_annotation_before(anchor, a, d, t));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_appendAnnotationNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle, jstring author,
    jstring date, jstring text) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->append_annotation(
        element(paragraph_handle).as_paragraph(), to_string(env, author),
        to_string(env, date), to_string(env, text)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_appendImageNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle, jbyteArray data,
    jstring media_type, jobject width, jobject height) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->append_image(
        element(paragraph_handle).as_paragraph(), bytes_of(env, data),
        to_string(env, media_type), text_box_measure(env, width),
        text_box_measure(env, height)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertStrokeNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle,
    jdoubleArray points, jobject color, jobject width) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->insert_stroke(
        element(paragraph_handle).as_paragraph(), doubles_of(env, points),
        stroke_color(env, color), text_box_measure(env, width)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_splitParagraphNative(JNIEnv *env, jobject,
                                                         jlong handle,
                                                         jlong paragraph_handle,
                                                         jlong after_handle) {
  return guarded(env, [&] {
    const odr::Element after =
        after_handle == 0 ? odr::Element() : element(after_handle);
    return wrap_element(from_handle<odr::Document>(handle)->split_paragraph(
        element(paragraph_handle).as_paragraph(), after));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Document_mergeParagraphWithNextNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->merge_paragraph_with_next(
        element(paragraph_handle).as_paragraph());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertParagraphAfterNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->insert_paragraph_after(
            element(paragraph_handle).as_paragraph()));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_insertTableBeforeNative(
    JNIEnv *env, jobject, jlong handle, jlong paragraph_handle, jint rows,
    jint columns) {
  return guarded(env, [&] {
    return wrap_element(from_handle<odr::Document>(handle)->insert_table_before(
        element(paragraph_handle).as_paragraph(),
        checked_integer<std::uint32_t>(rows),
        checked_integer<std::uint32_t>(columns)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_asFilesystemNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return guarded(env, [&] {
    return make_handle(from_handle<odr::Document>(handle)->as_filesystem());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_asTextDocumentNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  return guarded(env, [&] {
    return make_handle(
        odr::Document(from_handle<odr::Document>(handle)->as_text_document()));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_asSpreadsheetNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return guarded(env, [&] {
    return make_handle(
        odr::Document(from_handle<odr::Document>(handle)->as_spreadsheet()));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_asPresentationNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  return guarded(env, [&] {
    return make_handle(
        odr::Document(from_handle<odr::Document>(handle)->as_presentation()));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Document_asDrawingNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(env, [&] {
    return make_handle(
        odr::Document(from_handle<odr::Document>(handle)->as_drawing()));
  });
}

// app.opendocument.core.Spreadsheet

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Spreadsheet_insertSheetNative(JNIEnv *env, jobject,
                                                         jlong handle,
                                                         jint index,
                                                         jstring name) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_spreadsheet().insert_sheet(
            checked_integer<std::uint32_t>(index), to_string(env, name)));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Spreadsheet_moveSheetNative(JNIEnv *env, jobject,
                                                       jlong handle,
                                                       jlong sheet_handle,
                                                       jint index) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->as_spreadsheet().move_sheet(
        element(sheet_handle).as_sheet(),
        checked_integer<std::uint32_t>(index));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Spreadsheet_insertStrokeNative(
    JNIEnv *env, jobject, jlong handle, jlong sheet_handle, jdoubleArray points,
    jobject color, jobject width) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_spreadsheet().insert_stroke(
            element(sheet_handle).as_sheet(), doubles_of(env, points),
            stroke_color(env, color), text_box_measure(env, width)));
  });
}

// app.opendocument.core.Presentation

extern "C" JNIEXPORT jlongArray JNICALL
Java_app_opendocument_core_Presentation_slideLayoutsNative(JNIEnv *env, jobject,
                                                           jlong handle) {
  return guarded(env, [&] {
    return wrap_elements(
        env,
        from_handle<odr::Document>(handle)->as_presentation().slide_layouts());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Presentation_insertSlideNative(JNIEnv *env, jobject,
                                                          jlong handle,
                                                          jint index,
                                                          jint layout) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_presentation().insert_slide(
            checked_integer<std::uint32_t>(index),
            checked_integer<std::uint32_t>(layout)));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Presentation_moveSlideNative(JNIEnv *env, jobject,
                                                        jlong handle,
                                                        jlong slide_handle,
                                                        jint index) {
  guarded(env, [&] {
    from_handle<odr::Document>(handle)->as_presentation().move_slide(
        element(slide_handle).as_slide(),
        checked_integer<std::uint32_t>(index));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Presentation_insertTextBoxNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jobject x, jobject y,
    jobject width, jobject height) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_presentation().insert_text_box(
            element(page_handle), text_box_measure(env, x),
            text_box_measure(env, y), text_box_measure(env, width),
            text_box_measure(env, height)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Presentation_insertStrokeNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jdoubleArray points,
    jobject color, jobject width) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_presentation().insert_stroke(
            element(page_handle), doubles_of(env, points),
            stroke_color(env, color), text_box_measure(env, width)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Presentation_insertImageNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jobject x, jobject y,
    jobject width, jobject height, jbyteArray data, jstring media_type) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_presentation().insert_image(
            element(page_handle), text_box_measure(env, x),
            text_box_measure(env, y), text_box_measure(env, width),
            text_box_measure(env, height), bytes_of(env, data),
            to_string(env, media_type)));
  });
}

// app.opendocument.core.Drawing

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Drawing_insertStrokeNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jdoubleArray points,
    jobject color, jobject width) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_drawing().insert_stroke(
            element(page_handle), doubles_of(env, points),
            stroke_color(env, color), text_box_measure(env, width)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Drawing_insertImageNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jobject x, jobject y,
    jobject width, jobject height, jbyteArray data, jstring media_type) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_drawing().insert_image(
            element(page_handle), text_box_measure(env, x),
            text_box_measure(env, y), text_box_measure(env, width),
            text_box_measure(env, height), bytes_of(env, data),
            to_string(env, media_type)));
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Drawing_insertTextBoxNative(
    JNIEnv *env, jobject, jlong handle, jlong page_handle, jobject x, jobject y,
    jobject width, jobject height) {
  return guarded(env, [&] {
    return wrap_element(
        from_handle<odr::Document>(handle)->as_drawing().insert_text_box(
            element(page_handle), text_box_measure(env, x),
            text_box_measure(env, y), text_box_measure(env, width),
            text_box_measure(env, height)));
  });
}

// app.opendocument.core.Element

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Element_destroy(JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::Element>(env, handle);
}

extern "C" JNIEXPORT jint JNICALL Java_app_opendocument_core_Element_typeNative(
    JNIEnv *env, jobject, jlong handle) {
  return guarded(env,
                 [&] { return static_cast<jint>(element(handle).type()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Element_identifierNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(
      env, [&] { return static_cast<jlong>(element(handle).identifier()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Element_parentNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] { return wrap_element(element(handle).parent()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Element_firstChildNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(env,
                 [&] { return wrap_element(element(handle).first_child()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Element_previousSiblingNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  return guarded(
      env, [&] { return wrap_element(element(handle).previous_sibling()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Element_nextSiblingNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env,
                 [&] { return wrap_element(element(handle).next_sibling()); });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Element_isUniqueNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(
      env, [&] { return static_cast<jboolean>(element(handle).is_unique()); });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Element_isSelfLocatableNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle).is_self_locatable());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Element_isEditableNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle).is_editable());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Element_isSameNative(JNIEnv *env, jobject,
                                                jlong handle,
                                                jlong other_handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle) == element(other_handle));
  });
}

// The typed accessors return a fresh `odr::Element` copy when the element
// supports the typed view, 0 otherwise.
#define ODR_JNI_ELEMENT_AS(java_name, method)                                  \
  extern "C" JNIEXPORT jlong JNICALL                                           \
      Java_app_opendocument_core_Element_as##java_name##Native(                \
          JNIEnv *env, jobject, jlong handle) {                                \
    return guarded(env, [&]() -> jlong {                                       \
      if (!element(handle).method()) {                                         \
        return 0;                                                              \
      }                                                                        \
      return make_handle(odr::Element(element(handle)));                       \
    });                                                                        \
  }

ODR_JNI_ELEMENT_AS(TextRoot, as_text_root)
ODR_JNI_ELEMENT_AS(Slide, as_slide)
ODR_JNI_ELEMENT_AS(Sheet, as_sheet)
ODR_JNI_ELEMENT_AS(Page, as_page)
ODR_JNI_ELEMENT_AS(SheetCell, as_sheet_cell)
ODR_JNI_ELEMENT_AS(MasterPage, as_master_page)
ODR_JNI_ELEMENT_AS(LineBreak, as_line_break)
ODR_JNI_ELEMENT_AS(Paragraph, as_paragraph)
ODR_JNI_ELEMENT_AS(Span, as_span)
ODR_JNI_ELEMENT_AS(Text, as_text)
ODR_JNI_ELEMENT_AS(Link, as_link)
ODR_JNI_ELEMENT_AS(Bookmark, as_bookmark)
ODR_JNI_ELEMENT_AS(Annotation, as_annotation)
ODR_JNI_ELEMENT_AS(List, as_list)
ODR_JNI_ELEMENT_AS(ListItem, as_list_item)
ODR_JNI_ELEMENT_AS(Table, as_table)
ODR_JNI_ELEMENT_AS(TableColumn, as_table_column)
ODR_JNI_ELEMENT_AS(TableRow, as_table_row)
ODR_JNI_ELEMENT_AS(TableCell, as_table_cell)
ODR_JNI_ELEMENT_AS(Frame, as_frame)
ODR_JNI_ELEMENT_AS(Image, as_image)

#undef ODR_JNI_ELEMENT_AS

// app.opendocument.core.TextRoot

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_TextRoot_pageLayoutNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_page_layout(
        env, element(handle).as_text_root().page_layout());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_TextRoot_firstMasterPageNative(JNIEnv *env, jobject,
                                                          jlong handle) {
  return guarded(env, [&] {
    return wrap_element(element(handle).as_text_root().first_master_page());
  });
}

// app.opendocument.core.Slide

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Slide_nameNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(
      env, [&] { return to_jstring(env, element(handle).as_slide().name()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Slide_pageLayoutNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_page_layout(env,
                                     element(handle).as_slide().page_layout());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Slide_masterPageNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return wrap_element(element(handle).as_slide().master_page());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Slide_backgroundNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_graphic_style(env,
                                       element(handle).as_slide().background());
  });
}

// app.opendocument.core.Sheet

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Sheet_nameNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(
      env, [&] { return to_jstring(env, element(handle).as_sheet().name()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_pageLayoutNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_page_layout(env,
                                     element(handle).as_sheet().page_layout());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_dimensionsNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_dimensions(
        env, element(handle).as_sheet().dimensions());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_contentNative(JNIEnv *env, jobject,
                                               jlong handle, jint rows,
                                               jint columns) {
  return guarded(env, [&] {
    std::optional<odr::TableDimensions> range;
    if (rows != -1 || columns != -1) {
      range = odr::TableDimensions(checked_integer<std::uint32_t>(rows),
                                   checked_integer<std::uint32_t>(columns));
    }
    return odr_jni::make_table_dimensions(
        env, element(handle).as_sheet().content(range));
  });
}

extern "C" JNIEXPORT jlong JNICALL Java_app_opendocument_core_Sheet_cellNative(
    JNIEnv *env, jobject, jlong handle, jint column, jint row) {
  return guarded(env, [&] {
    return wrap_element(
        element(handle).as_sheet().cell(checked_integer<std::uint32_t>(column),
                                        checked_integer<std::uint32_t>(row)));
  });
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_app_opendocument_core_Sheet_shapesNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return guarded(env, [&] {
    return wrap_elements(env, element(handle).as_sheet().shapes());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_styleNative(JNIEnv *env, jobject,
                                             jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_style(env, element(handle).as_sheet().style());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_columnStyleNative(JNIEnv *env, jobject,
                                                   jlong handle, jint column) {
  return guarded(env, [&] {
    return odr_jni::make_table_column_style(
        env, element(handle).as_sheet().column_style(
                 checked_integer<std::uint32_t>(column)));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_rowStyleNative(JNIEnv *env, jobject,
                                                jlong handle, jint row) {
  return guarded(env, [&] {
    return odr_jni::make_table_row_style(
        env, element(handle).as_sheet().row_style(
                 checked_integer<std::uint32_t>(row)));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Sheet_cellStyleNative(JNIEnv *env, jobject,
                                                 jlong handle, jint column,
                                                 jint row) {
  return guarded(env, [&] {
    return odr_jni::make_table_cell_style(
        env, element(handle).as_sheet().cell_style(
                 checked_integer<std::uint32_t>(column),
                 checked_integer<std::uint32_t>(row)));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_setCellStyleNative(JNIEnv *env, jobject,
                                                    jlong handle, jint column,
                                                    jint row,
                                                    jobject cell_style,
                                                    jobject text_style) {
  guarded(env, [&] {
    element(handle).as_sheet().set_cell_style(
        checked_integer<std::uint32_t>(column),
        checked_integer<std::uint32_t>(row),
        odr_jni::table_cell_style_from_java(env, cell_style),
        odr_jni::text_style_from_java(env, text_style));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_setRowStyleNative(JNIEnv *env, jobject,
                                                   jlong handle, jint row,
                                                   jobject cell_style,
                                                   jobject text_style) {
  guarded(env, [&] {
    element(handle).as_sheet().set_row_style(
        checked_integer<std::uint32_t>(row),
        odr_jni::table_cell_style_from_java(env, cell_style),
        odr_jni::text_style_from_java(env, text_style));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_setColumnStyleNative(JNIEnv *env, jobject,
                                                      jlong handle, jint column,
                                                      jobject cell_style,
                                                      jobject text_style) {
  guarded(env, [&] {
    element(handle).as_sheet().set_column_style(
        checked_integer<std::uint32_t>(column),
        odr_jni::table_cell_style_from_java(env, cell_style),
        odr_jni::text_style_from_java(env, text_style));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_insertRowsNative(JNIEnv *env, jobject,
                                                  jlong handle, jint row,
                                                  jint count) {
  guarded(env, [&] {
    element(handle).as_sheet().insert_rows(
        checked_integer<std::uint32_t>(row),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_deleteRowsNative(JNIEnv *env, jobject,
                                                  jlong handle, jint row,
                                                  jint count) {
  guarded(env, [&] {
    element(handle).as_sheet().delete_rows(
        checked_integer<std::uint32_t>(row),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_insertColumnsNative(JNIEnv *env, jobject,
                                                     jlong handle, jint column,
                                                     jint count) {
  guarded(env, [&] {
    element(handle).as_sheet().insert_columns(
        checked_integer<std::uint32_t>(column),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Sheet_deleteColumnsNative(JNIEnv *env, jobject,
                                                     jlong handle, jint column,
                                                     jint count) {
  guarded(env, [&] {
    element(handle).as_sheet().delete_columns(
        checked_integer<std::uint32_t>(column),
        checked_integer<std::uint32_t>(count));
  });
}

// app.opendocument.core.SheetCell

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_SheetCell_positionNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_position(
        env, element(handle).as_sheet_cell().position());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_SheetCell_isCoveredNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle).as_sheet_cell().is_covered());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_SheetCell_spanNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_dimensions(
        env, element(handle).as_sheet_cell().span());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_SheetCell_valueTypeNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(element(handle).as_sheet_cell().value_type());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_SheetCell_numberFormatNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_string_opt(
        env, element(handle).as_sheet_cell().number_format());
  });
}

// app.opendocument.core.Page

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Page_nameNative(JNIEnv *env, jobject, jlong handle) {
  return guarded(
      env, [&] { return to_jstring(env, element(handle).as_page().name()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Page_pageLayoutNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_page_layout(env,
                                     element(handle).as_page().page_layout());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Page_masterPageNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return wrap_element(element(handle).as_page().master_page());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Page_backgroundNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_graphic_style(env,
                                       element(handle).as_page().background());
  });
}

// app.opendocument.core.MasterPage

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_MasterPage_pageLayoutNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_page_layout(
        env, element(handle).as_master_page().page_layout());
  });
}

// app.opendocument.core.LineBreak

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_LineBreak_styleNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_text_style(env,
                                    element(handle).as_line_break().style());
  });
}

// app.opendocument.core.Paragraph

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Paragraph_styleNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_paragraph_style(
        env, element(handle).as_paragraph().style());
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_setStyleNative(JNIEnv *env, jobject,
                                                    jlong handle,
                                                    jobject style) {
  guarded(env, [&] {
    element(handle).as_paragraph().set_style(
        odr_jni::paragraph_style_from_java(env, style));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_removeIndentNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  guarded(env, [&] { element(handle).as_paragraph().remove_indent(); });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_removeTextIndentNative(JNIEnv *env,
                                                            jobject,
                                                            jlong handle) {
  guarded(env, [&] { element(handle).as_paragraph().remove_text_indent(); });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Paragraph_hasListNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(
        element(handle).as_paragraph().list().has_value());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Paragraph_listTypeNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(
        element(handle).as_paragraph().list().value().type());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Paragraph_listLevelNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(
        element(handle).as_paragraph().list().value().level());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Paragraph_listStyleNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    const odr::ParagraphList list =
        element(handle).as_paragraph().list().value();
    return to_jstring(env, list.has_style() ? list.style() : "");
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_setListNative(JNIEnv *env, jobject,
                                                   jlong handle, jint type,
                                                   jint level, jstring style,
                                                   jobject indent) {
  guarded(env, [&] {
    odr::ParagraphList list(static_cast<odr::ListType>(type),
                            static_cast<std::uint32_t>(level));
    if (std::string name = to_string(env, style); !name.empty()) {
      list = list.with_style(std::move(name));
    }
    if (const std::optional<odr::Measure> measure =
            measure_from_java(env, indent);
        measure.has_value()) {
      list = list.with_indent(*measure);
    }
    element(handle).as_paragraph().set_list(list);
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Paragraph_listStartNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    const std::optional<std::uint32_t> start =
        element(handle).as_paragraph().list_start();
    return start.has_value() ? static_cast<jint>(*start) : jint{-1};
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_setListStartNative(JNIEnv *env, jobject,
                                                        jlong handle,
                                                        jint start) {
  guarded(env, [&] {
    element(handle).as_paragraph().set_list_start(
        start < 0 ? std::nullopt
                  : std::optional(static_cast<std::uint32_t>(start)));
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Paragraph_listFormatNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return guarded(env, [&] {
    const odr::ListLabel label = element(handle).as_paragraph().list_label();
    return static_cast<jint>(label.is_bulleted() ? odr::ListNumberFormat::bullet
                                                 : label.number_format());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Paragraph_listBulletNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return guarded(env, [&] {
    const odr::ListLabel label = element(handle).as_paragraph().list_label();
    return to_jstring(env, label.is_bulleted() ? label.bullet() : "");
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_setListLabelNative(JNIEnv *env, jobject,
                                                        jlong handle,
                                                        jint format,
                                                        jstring bullet) {
  guarded(env, [&] {
    const auto number_format = static_cast<odr::ListNumberFormat>(format);
    element(handle).as_paragraph().set_list_label(
        number_format == odr::ListNumberFormat::bullet
            ? odr::ListLabel::bulleted(to_string(env, bullet))
            : odr::ListLabel::numbered(number_format));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Paragraph_removeListNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  guarded(env, [&] { element(handle).as_paragraph().remove_list(); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Paragraph_textStyleNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_text_style(
        env, element(handle).as_paragraph().text_style());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Paragraph_markerNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return to_jstring(env, element(handle).as_paragraph().marker());
  });
}

// app.opendocument.core.Span

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Span_styleNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_text_style(env, element(handle).as_span().style());
  });
}

// app.opendocument.core.Text

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Text_contentNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return guarded(env, [&] {
    return to_jstring(env, element(handle).as_text().content());
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Text_setContentNative(JNIEnv *env, jobject,
                                                 jlong handle, jstring text) {
  guarded(env,
          [&] { element(handle).as_text().set_content(to_string(env, text)); });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Text_setStyleNative(JNIEnv *env, jobject,
                                               jlong handle, jobject style) {
  guarded(env, [&] {
    element(handle).as_text().set_style(
        odr_jni::text_style_from_java(env, style));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Text_styleNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_text_style(env, element(handle).as_text().style());
  });
}

// app.opendocument.core.Link

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Link_hrefNative(JNIEnv *env, jobject, jlong handle) {
  return guarded(
      env, [&] { return to_jstring(env, element(handle).as_link().href()); });
}

// app.opendocument.core.Bookmark

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Bookmark_nameNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return guarded(env, [&] {
    return to_jstring(env, element(handle).as_bookmark().name());
  });
}

// app.opendocument.core.Annotation

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Annotation_authorNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&]() -> jstring {
    const std::optional<std::string> author =
        element(handle).as_annotation().author();
    return author.has_value() ? to_jstring(env, *author) : nullptr;
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Annotation_dateNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&]() -> jstring {
    const std::optional<std::string> date =
        element(handle).as_annotation().date();
    return date.has_value() ? to_jstring(env, *date) : nullptr;
  });
}

// app.opendocument.core.ListElement

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_ListElement_listTypeNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return guarded(
      env, [&] { return static_cast<jint>(element(handle).as_list().type()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_ListElement_definitionNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return guarded(env, [&]() -> jobject {
    const std::optional<odr::ListDefinition> definition =
        element(handle).as_list().definition();
    if (!definition.has_value()) {
      return nullptr;
    }
    return odr_jni::new_object(
        env, "app/opendocument/core/ListDefinition",
        "(Ljava/lang/String;Ljava/lang/String;[Lapp/opendocument/core/"
        "ListLevel;ZZLapp/opendocument/core/Measure;)V",
        to_jstring(env, definition->style()),
        definition->has_family() ? to_jstring(env, definition->family())
                                 : nullptr,
        make_list_levels(env, definition->levels()),
        static_cast<jboolean>(definition->can_restart()),
        static_cast<jboolean>(definition->numbers_headings()),
        definition->has_indent()
            ? odr_jni::make_measure(env, definition->indent())
            : nullptr);
  });
}

// app.opendocument.core.ListItem

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_ListItem_styleNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_text_style(env,
                                    element(handle).as_list_item().style());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_ListItem_markerNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return to_jstring(env, element(handle).as_list_item().marker());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_ListItem_numberNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    std::optional<std::int32_t> number;
    if (const std::optional<std::uint32_t> value =
            element(handle).as_list_item().number();
        value.has_value()) {
      number = checked_integer<std::int32_t>(*value);
    }
    return odr_jni::make_integer_opt(env, number);
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_ListItem_countNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&]() -> jobject {
    const std::optional<odr::ListCount> count =
        element(handle).as_list_item().count();
    if (!count.has_value()) {
      return nullptr;
    }
    return odr_jni::new_object(
        env, "app/opendocument/core/ListCount",
        "(Ljava/lang/String;ILapp/opendocument/core/ListLevel;Z"
        "[Lapp/opendocument/core/ListLevel;)V",
        to_jstring(env, count->counter()),
        checked_integer<jint>(count->level()),
        make_list_level(env, count->definition()),
        static_cast<jboolean>(count->restarts()),
        make_list_levels(env, count->above()));
  });
}

// app.opendocument.core.Table

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Table_firstRowNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return wrap_element(element(handle).as_table().first_row());
  });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_Table_firstColumnNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&] {
    return wrap_element(element(handle).as_table().first_column());
  });
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_app_opendocument_core_Table_columnsNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return guarded(env, [&] {
    return wrap_elements(env, element(handle).as_table().columns());
  });
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_app_opendocument_core_Table_rowsNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(env, [&] {
    return wrap_elements(env, element(handle).as_table().rows());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Table_dimensionsNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_dimensions(
        env, element(handle).as_table().dimensions());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Table_styleNative(JNIEnv *env, jobject,
                                             jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_style(env, element(handle).as_table().style());
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Table_insertRowsNative(JNIEnv *env, jobject,
                                                  jlong handle, jint row,
                                                  jint count) {
  guarded(env, [&] {
    element(handle).as_table().insert_rows(
        checked_integer<std::uint32_t>(row),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Table_deleteRowsNative(JNIEnv *env, jobject,
                                                  jlong handle, jint row,
                                                  jint count) {
  guarded(env, [&] {
    element(handle).as_table().delete_rows(
        checked_integer<std::uint32_t>(row),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Table_insertColumnsNative(JNIEnv *env, jobject,
                                                     jlong handle, jint column,
                                                     jint count) {
  guarded(env, [&] {
    element(handle).as_table().insert_columns(
        checked_integer<std::uint32_t>(column),
        checked_integer<std::uint32_t>(count));
  });
}

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_Table_deleteColumnsNative(JNIEnv *env, jobject,
                                                     jlong handle, jint column,
                                                     jint count) {
  guarded(env, [&] {
    element(handle).as_table().delete_columns(
        checked_integer<std::uint32_t>(column),
        checked_integer<std::uint32_t>(count));
  });
}

// app.opendocument.core.TableColumn

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_TableColumn_styleNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_column_style(
        env, element(handle).as_table_column().style());
  });
}

// app.opendocument.core.TableRow

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_TableRow_styleNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_row_style(
        env, element(handle).as_table_row().style());
  });
}

// app.opendocument.core.TableCell

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_TableCell_isCoveredNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle).as_table_cell().is_covered());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_TableCell_spanNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_dimensions(
        env, element(handle).as_table_cell().span());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_TableCell_valueTypeNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(element(handle).as_table_cell().value_type());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_TableCell_styleNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_table_cell_style(
        env, element(handle).as_table_cell().style());
  });
}

// app.opendocument.core.Frame

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Frame_shapeTypeNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(element(handle).as_frame().shape_type());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Frame_anchorTypeNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return static_cast<jint>(element(handle).as_frame().anchor_type());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_xNative(JNIEnv *env, jobject, jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_measure(env, element(handle).as_frame().x());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_yNative(JNIEnv *env, jobject, jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_measure(env, element(handle).as_frame().y());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_widthNative(JNIEnv *env, jobject,
                                             jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_measure(env, element(handle).as_frame().width());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_heightNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_measure(env, element(handle).as_frame().height());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_zIndexNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_integer_opt(env, element(handle).as_frame().z_index());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_transformNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_drawing_transform(
        env, element(handle).as_frame().transform());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_pathNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_drawing_path(env, element(handle).as_frame().path());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_lineNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_drawing_line(env, element(handle).as_frame().line());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_Frame_textPathNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return guarded(env, [&] {
    return odr_jni::enum_code(element(handle).as_frame().text_path());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_Frame_styleNative(JNIEnv *env, jobject,
                                             jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_graphic_style(env, element(handle).as_frame().style());
  });
}

extern "C" JNIEXPORT void JNICALL Java_app_opendocument_core_Frame_moveToNative(
    JNIEnv *env, jobject, jlong handle, jobject x, jobject y) {
  guarded(env, [&] {
    element(handle).as_frame().move_to(text_box_measure(env, x),
                                       text_box_measure(env, y));
  });
}

extern "C" JNIEXPORT void JNICALL Java_app_opendocument_core_Frame_resizeNative(
    JNIEnv *env, jobject, jlong handle, jobject width, jobject height) {
  guarded(env, [&] {
    element(handle).as_frame().resize(text_box_measure(env, width),
                                      text_box_measure(env, height));
  });
}

// app.opendocument.core.Image

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_Image_isInternalNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return guarded(env, [&] {
    return static_cast<jboolean>(element(handle).as_image().is_internal());
  });
}

extern "C" JNIEXPORT jlong JNICALL Java_app_opendocument_core_Image_fileNative(
    JNIEnv *env, jobject, jlong handle) {
  return guarded(env, [&]() -> jlong {
    const std::optional<odr::File> file = element(handle).as_image().file();
    if (!file.has_value()) {
      return 0;
    }
    return make_handle(odr::File(*file));
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Image_hrefNative(JNIEnv *env, jobject,
                                            jlong handle) {
  return guarded(
      env, [&] { return to_jstring(env, element(handle).as_image().href()); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_Image_descriptionNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return guarded(env, [&] {
    return odr_jni::make_string_opt(env,
                                    element(handle).as_image().description());
  });
}
