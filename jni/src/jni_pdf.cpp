#include "jni_convert.hpp"
#include "odr_jni.hpp"

#include <odr/file.hpp>
#include <odr/logger.hpp>
#include <odr/pdf.hpp>

#include <jni.h>

#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {

using odr_jni::checked_integer;
using odr_jni::destroy_handle;
using odr_jni::from_handle;
using odr_jni::make_handle;
using odr_jni::new_object;
using odr_jni::to_jbytes;
using odr_jni::to_jstring;
using odr_jni::to_string;

/// `guarded`, with `std::out_of_range` as Java's `IndexOutOfBoundsException`.
template <typename F> auto indexed(JNIEnv *env, F &&f) -> decltype(f()) {
  return odr_jni::guarded(env, [&]() -> decltype(f()) {
    try {
      return std::forward<F>(f)();
    } catch (const std::out_of_range &e) {
      const jclass cls = env->FindClass("java/lang/IndexOutOfBoundsException");
      if (cls != nullptr) {
        env->ThrowNew(cls, e.what());
        env->DeleteLocalRef(cls);
      }
      return decltype(f()){};
    }
  });
}

/// Hands @p value to a new wrapper of @p class_name, whose `(long)`
/// constructor takes ownership.
template <typename T>
jobject wrap(JNIEnv *env, const char *class_name, T value) {
  const jlong handle = make_handle(std::move(value));
  jobject result = new_object(env, class_name, "(J)V", handle);
  if (result == nullptr) {
    delete from_handle<T>(handle);
  }
  return result;
}

constexpr auto object_class = "app/opendocument/core/PdfObject";
constexpr auto page_class = "app/opendocument/core/PdfPage";
constexpr auto annotation_class = "app/opendocument/core/PdfAnnotation";
constexpr auto font_class = "app/opendocument/core/PdfFont";
constexpr auto image_class = "app/opendocument/core/PdfImage";

const char *content_class(const odr::PdfContent &content) {
  struct Visitor {
    const char *operator()(const odr::PdfText &) const {
      return "app/opendocument/core/PdfText";
    }
    const char *operator()(const odr::PdfPath &) const {
      return "app/opendocument/core/PdfPath";
    }
    const char *operator()(const odr::PdfImageDraw &) const {
      return "app/opendocument/core/PdfImageDraw";
    }
    const char *operator()(const odr::PdfShadingFill &) const {
      return "app/opendocument/core/PdfShadingFill";
    }
    const char *operator()(const odr::PdfGroup &) const {
      return "app/opendocument/core/PdfGroup";
    }
  };
  return std::visit(Visitor{}, content);
}

jobject wrap_content(JNIEnv *env, odr::PdfContent content) {
  const char *class_name = content_class(content);
  return wrap(env, class_name, std::move(content));
}

template <typename T, typename Wrap>
jobjectArray to_array(JNIEnv *env, const char *element_class,
                      std::vector<T> values, Wrap &&wrap_one) {
  const jclass cls = env->FindClass(element_class);
  if (cls == nullptr) {
    return nullptr;
  }
  jobjectArray result =
      env->NewObjectArray(checked_integer<jsize>(values.size()), cls, nullptr);
  env->DeleteLocalRef(cls);
  if (result == nullptr) {
    return nullptr;
  }
  for (std::size_t i = 0; i < values.size(); ++i) {
    // An element may build objects of its own, such as a segment its points.
    if (env->PushLocalFrame(8) != JNI_OK) {
      return nullptr;
    }
    jobject element = env->PopLocalFrame(wrap_one(std::move(values[i])));
    if (element == nullptr) {
      return nullptr;
    }
    env->SetObjectArrayElement(result, static_cast<jsize>(i), element);
    env->DeleteLocalRef(element);
  }
  return result;
}

template <typename T>
jobjectArray wrap_all(JNIEnv *env, const char *class_name,
                      std::vector<T> values) {
  return to_array(env, class_name, std::move(values), [&](T value) {
    return wrap(env, class_name, std::move(value));
  });
}

jobjectArray wrap_contents(JNIEnv *env, std::vector<odr::PdfContent> values) {
  return to_array(env, "app/opendocument/core/PdfContent", std::move(values),
                  [&](odr::PdfContent value) {
                    return wrap_content(env, std::move(value));
                  });
}

jobject make_reference(JNIEnv *env, const odr::PdfObjectReference &reference) {
  return new_object(env, "app/opendocument/core/PdfObjectReference", "(JI)V",
                    static_cast<jlong>(reference.id),
                    static_cast<jint>(reference.generation));
}

jobject make_rect(JNIEnv *env, const odr::PdfRect &rect) {
  return new_object(env, "app/opendocument/core/PdfRect", "(DDDD)V", rect.x1,
                    rect.y1, rect.x2, rect.y2);
}

jobject make_matrix(JNIEnv *env, const odr::PdfMatrix &matrix) {
  return new_object(env, "app/opendocument/core/PdfMatrix", "(DDDDDD)V",
                    matrix.a, matrix.b, matrix.c, matrix.d, matrix.e, matrix.f);
}

jobject make_point(JNIEnv *env, const odr::PdfPoint &point) {
  return new_object(env, "app/opendocument/core/PdfPoint", "(DD)V", point.x,
                    point.y);
}

jobject make_segment(JNIEnv *env, const odr::PdfPathSegment &segment) {
  return new_object(
      env, "app/opendocument/core/PdfPathSegment",
      "(ILapp/opendocument/core/PdfPoint;"
      "Lapp/opendocument/core/PdfPoint;"
      "Lapp/opendocument/core/PdfPoint;)V",
      static_cast<jint>(segment.type), make_point(env, segment.control1),
      make_point(env, segment.control2), make_point(env, segment.end));
}

jobject make_subpath(JNIEnv *env, const odr::PdfSubpath &subpath) {
  jobjectArray segments =
      to_array(env, "app/opendocument/core/PdfPathSegment", subpath.segments,
               [&](const odr::PdfPathSegment &segment) {
                 return make_segment(env, segment);
               });
  if (segments == nullptr) {
    return nullptr;
  }
  return new_object(env, "app/opendocument/core/PdfSubpath",
                    "(Lapp/opendocument/core/PdfPoint;"
                    "[Lapp/opendocument/core/PdfPathSegment;Z)V",
                    make_point(env, subpath.start), segments,
                    static_cast<jboolean>(subpath.closed));
}

jobject make_color(JNIEnv *env, const odr::Color &color) {
  return odr_jni::make_color(env, std::optional<odr::Color>(color));
}

jdoubleArray to_jdoubles(JNIEnv *env, const std::vector<double> &values) {
  jdoubleArray result =
      env->NewDoubleArray(checked_integer<jsize>(values.size()));
  if (result == nullptr) {
    return nullptr;
  }
  env->SetDoubleArrayRegion(result, 0, checked_integer<jsize>(values.size()),
                            values.data());
  return result;
}

const odr::PdfObject &object(const jlong handle) {
  return *from_handle<odr::PdfObject>(handle);
}
const odr::PdfDocument &document(const jlong handle) {
  return *from_handle<odr::PdfDocument>(handle);
}
const odr::PdfPage &page(const jlong handle) {
  return *from_handle<odr::PdfPage>(handle);
}
const odr::PdfAnnotation &annotation(const jlong handle) {
  return *from_handle<odr::PdfAnnotation>(handle);
}
const odr::PdfFont &font(const jlong handle) {
  return *from_handle<odr::PdfFont>(handle);
}
const odr::PdfImage &image(const jlong handle) {
  return *from_handle<odr::PdfImage>(handle);
}
template <typename T> const T &content(const jlong handle) {
  return std::get<T>(*from_handle<odr::PdfContent>(handle));
}

} // namespace

// app.opendocument.core.PdfFile

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_PdfFile_documentNative(JNIEnv *env, jobject,
                                                  jlong handle, jlong logger) {
  return odr_jni::guarded(env, [&] {
    const odr::PdfFile file =
        from_handle<odr::DecodedFile>(handle)->as_pdf_file();
    return make_handle(file.document(
        logger == 0 ? odr::Logger::null() : *from_handle<odr::Logger>(logger)));
  });
}

// app.opendocument.core.PdfDocument

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_PdfDocument_destroy(JNIEnv *env, jclass,
                                               jlong handle) {
  destroy_handle<odr::PdfDocument>(env, handle);
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfDocument_pageCountNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(env, [&] {
    return checked_integer<jint>(document(handle).page_count());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfDocument_pageNative(JNIEnv *env, jobject,
                                                  jlong handle, jint index) {
  return indexed(env, [&]() -> jobject {
    if (index < 0) {
      throw std::out_of_range("negative page index");
    }
    return wrap(env, page_class,
                document(handle).page(static_cast<std::size_t>(index)));
  });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfDocument_pagesNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap_all(env, page_class, document(handle).pages()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfDocument_trailerNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, document(handle).trailer()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfDocument_catalogNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, document(handle).catalog()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfDocument_objectNative(JNIEnv *env, jobject,
                                                    jlong handle, jlong id,
                                                    jint generation) {
  return odr_jni::guarded(env, [&] {
    return wrap(env, object_class,
                document(handle).object(odr::PdfObjectReference(
                    checked_integer<std::uint32_t>(id),
                    checked_integer<std::uint16_t>(generation))));
  });
}

// app.opendocument.core.PdfObject

extern "C" JNIEXPORT void JNICALL Java_app_opendocument_core_PdfObject_destroy(
    JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::PdfObject>(env, handle);
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfObject_typeNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jint>(object(handle).type()); });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfObject_isNullNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jboolean>(object(handle).is_null()); });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfObject_asBooleanNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jboolean>(object(handle).as_boolean()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_PdfObject_asIntegerNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jlong>(object(handle).as_integer()); });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfObject_asRealNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(env, [&] { return object(handle).as_real(); });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_PdfObject_asStringNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(
      env, [&] { return to_jbytes(env, object(handle).as_string()); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfObject_asNameNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(
      env, [&] { return to_jstring(env, object(handle).as_name()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfObject_asReferenceNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(
      env, [&] { return make_reference(env, object(handle).as_reference()); });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfObject_sizeNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return checked_integer<jint>(object(handle).size()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfObject_atNative(JNIEnv *env, jobject,
                                              jlong handle, jint index) {
  return indexed(env, [&]() -> jobject {
    if (index < 0) {
      throw std::out_of_range("negative array index");
    }
    return wrap(env, object_class,
                object(handle).at(static_cast<std::size_t>(index)));
  });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfObject_keysNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_array(env, "java/lang/String", object(handle).keys(),
                    [&](const std::string &key) -> jobject {
                      return to_jstring(env, key);
                    });
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfObject_hasKeyNative(JNIEnv *env, jobject,
                                                  jlong handle, jstring key) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(object(handle).has_key(to_string(env, key)));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfObject_getNative(JNIEnv *env, jobject,
                                               jlong handle, jstring key) {
  return odr_jni::guarded(env, [&] {
    return wrap(env, object_class, object(handle).get(to_string(env, key)));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfObject_resolveNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, object(handle).resolve()); });
}

// app.opendocument.core.Odr

/// A blank page has no handle.
extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_Odr_writePdfNative(JNIEnv *env, jclass,
                                              jlongArray pages,
                                              jintArray rotations) {
  return odr_jni::guarded(env, [&] {
    const jsize count = env->GetArrayLength(pages);
    std::vector<jlong> handles(static_cast<std::size_t>(count));
    std::vector<jint> degrees(handles.size());
    env->GetLongArrayRegion(pages, 0, count, handles.data());
    env->GetIntArrayRegion(rotations, 0, count, degrees.data());
    std::vector<odr::PdfPageEdit> edits;
    edits.reserve(handles.size());
    for (std::size_t i = 0; i < handles.size(); ++i) {
      edits.push_back((handles[i] == 0 ? odr::PdfPageEdit::blank()
                                       : odr::PdfPageEdit::of(page(handles[i])))
                          .rotated(degrees[i]));
    }
    std::ostringstream out;
    odr::write_pdf(edits, out);
    return to_jbytes(env, std::move(out).str());
  });
}

// app.opendocument.core.PdfPage

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_PdfPage_destroy(JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::PdfPage>(env, handle);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfPage_equalsNative(JNIEnv *env, jobject,
                                                jlong handle, jlong other) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jboolean>(page(handle) == page(other)); });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfPage_indexNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return odr_jni::guarded(
      env, [&] { return checked_integer<jint>(page(handle).index()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPage_referenceNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return make_reference(env, page(handle).reference()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPage_mediaBoxNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(
      env, [&] { return make_rect(env, page(handle).media_box()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPage_cropBoxNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(
      env, [&] { return make_rect(env, page(handle).crop_box()); });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfPage_rotationNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(env, [&] { return page(handle).rotation(); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfPage_annotationsNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(env, [&] {
    return wrap_all(env, annotation_class, page(handle).annotations());
  });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfPage_fontsNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap_all(env, font_class, page(handle).fonts()); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfPage_imagesNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap_all(env, image_class, page(handle).images()); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfPage_contentNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap_contents(env, page(handle).content()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPage_objectNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, page(handle).object()); });
}

// app.opendocument.core.PdfAnnotation

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_PdfAnnotation_destroy(JNIEnv *env, jclass,
                                                 jlong handle) {
  destroy_handle<odr::PdfAnnotation>(env, handle);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfAnnotation_equalsNative(JNIEnv *env, jobject,
                                                      jlong handle,
                                                      jlong other) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(annotation(handle) == annotation(other));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfAnnotation_referenceNative(JNIEnv *env, jobject,
                                                         jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const odr::PdfAnnotation &a = annotation(handle);
    return a.has_reference() ? make_reference(env, a.reference()) : nullptr;
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfAnnotation_subtypeNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(
      env, [&] { return to_jstring(env, annotation(handle).subtype()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfAnnotation_rectNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const odr::PdfAnnotation &a = annotation(handle);
    return a.has_rect() ? make_rect(env, a.rect()) : nullptr;
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfAnnotation_contentsNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return odr_jni::guarded(env, [&]() -> jstring {
    const odr::PdfAnnotation &a = annotation(handle);
    return a.has_contents() ? to_jstring(env, a.contents()) : nullptr;
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfAnnotation_colorNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const odr::PdfAnnotation &a = annotation(handle);
    return a.has_color() ? make_color(env, a.color()) : nullptr;
  });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfAnnotation_contentNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap_contents(env, annotation(handle).content()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfAnnotation_objectNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return odr_jni::guarded(env, [&] {
    return wrap(env, object_class, annotation(handle).object());
  });
}

// app.opendocument.core.PdfFont

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_PdfFont_destroy(JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::PdfFont>(env, handle);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfFont_equalsNative(JNIEnv *env, jobject,
                                                jlong handle, jlong other) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jboolean>(font(handle) == font(other)); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfFont_referenceNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const odr::PdfFont &f = font(handle);
    return f.has_reference() ? make_reference(env, f.reference()) : nullptr;
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfFont_subtypeNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(
      env, [&] { return to_jstring(env, font(handle).subtype()); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfFont_nameNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return odr_jni::guarded(env, [&]() -> jstring {
    const odr::PdfFont &f = font(handle);
    return f.has_name() ? to_jstring(env, f.name()) : nullptr;
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfFont_isEmbeddedNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jboolean>(font(handle).is_embedded()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfFont_objectNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, font(handle).object()); });
}

// app.opendocument.core.PdfImage

extern "C" JNIEXPORT void JNICALL
Java_app_opendocument_core_PdfImage_destroy(JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::PdfImage>(env, handle);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfImage_equalsNative(JNIEnv *env, jobject,
                                                 jlong handle, jlong other) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(image(handle) == image(other));
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfImage_referenceNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(
      env, [&] { return make_reference(env, image(handle).reference()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_PdfImage_widthNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jlong>(image(handle).width()); });
}

extern "C" JNIEXPORT jlong JNICALL
Java_app_opendocument_core_PdfImage_heightNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(
      env, [&] { return static_cast<jlong>(image(handle).height()); });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_PdfImage_dataNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return odr_jni::guarded(env,
                          [&] { return to_jbytes(env, image(handle).data()); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfImage_mimeTypeNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return to_jstring(env, image(handle).mime_type()); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfImage_objectNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(
      env, [&] { return wrap(env, object_class, image(handle).object()); });
}

// app.opendocument.core.PdfContent and its kinds

extern "C" JNIEXPORT void JNICALL Java_app_opendocument_core_PdfContent_destroy(
    JNIEnv *env, jclass, jlong handle) {
  destroy_handle<odr::PdfContent>(env, handle);
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfText_transformNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_matrix(env, content<odr::PdfText>(handle).transform());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfText_fontNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const auto &text = content<odr::PdfText>(handle);
    return text.has_font() ? wrap(env, font_class, text.font()) : nullptr;
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfText_sizeNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return odr_jni::guarded(env,
                          [&] { return content<odr::PdfText>(handle).size(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfText_textNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_jstring(env, content<odr::PdfText>(handle).text());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfText_widthNative(JNIEnv *env, jobject,
                                               jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfText>(handle).width(); });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfText_renderingModeNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jint>(content<odr::PdfText>(handle).rendering_mode());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfText_fillColorNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_color(env, content<odr::PdfText>(handle).fill_color());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfText_strokeColorNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_color(env, content<odr::PdfText>(handle).stroke_color());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfText_fillAlphaNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfText>(handle).fill_alpha(); });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfText_strokeAlphaNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfText>(handle).stroke_alpha(); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfPath_subpathsNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_array(env, "app/opendocument/core/PdfSubpath",
                    content<odr::PdfPath>(handle).subpaths(),
                    [&](const odr::PdfSubpath &subpath) {
                      return make_subpath(env, subpath);
                    });
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfPath_fillNative(JNIEnv *env, jobject,
                                              jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(content<odr::PdfPath>(handle).fill());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfPath_strokeNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(content<odr::PdfPath>(handle).stroke());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfPath_evenOddNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(content<odr::PdfPath>(handle).even_odd());
  });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_app_opendocument_core_PdfPath_hasFillPatternNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jboolean>(
        content<odr::PdfPath>(handle).has_fill_pattern());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPath_fillColorNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_color(env, content<odr::PdfPath>(handle).fill_color());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfPath_strokeColorNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_color(env, content<odr::PdfPath>(handle).stroke_color());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfPath_fillAlphaNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfPath>(handle).fill_alpha(); });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfPath_strokeAlphaNative(JNIEnv *env, jobject,
                                                     jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfPath>(handle).stroke_alpha(); });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfPath_lineWidthNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfPath>(handle).line_width(); });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfPath_lineCapNative(JNIEnv *env, jobject,
                                                 jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jint>(content<odr::PdfPath>(handle).line_cap());
  });
}

extern "C" JNIEXPORT jint JNICALL
Java_app_opendocument_core_PdfPath_lineJoinNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(env, [&] {
    return static_cast<jint>(content<odr::PdfPath>(handle).line_join());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfPath_miterLimitNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfPath>(handle).miter_limit(); });
}

extern "C" JNIEXPORT jdoubleArray JNICALL
Java_app_opendocument_core_PdfPath_dashArrayNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_jdoubles(env, content<odr::PdfPath>(handle).dash_array());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfPath_dashPhaseNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfPath>(handle).dash_phase(); });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfImageDraw_transformNative(JNIEnv *env, jobject,
                                                        jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_matrix(env, content<odr::PdfImageDraw>(handle).transform());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfImageDraw_alphaNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfImageDraw>(handle).alpha(); });
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_app_opendocument_core_PdfImageDraw_dataNative(JNIEnv *env, jobject,
                                                   jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_jbytes(env, content<odr::PdfImageDraw>(handle).data());
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PdfImageDraw_mimeTypeNative(JNIEnv *env, jobject,
                                                       jlong handle) {
  return odr_jni::guarded(env, [&] {
    return to_jstring(env, content<odr::PdfImageDraw>(handle).mime_type());
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfImageDraw_imageNative(JNIEnv *env, jobject,
                                                    jlong handle) {
  return odr_jni::guarded(env, [&]() -> jobject {
    const auto &draw = content<odr::PdfImageDraw>(handle);
    return draw.has_image() ? wrap(env, image_class, draw.image()) : nullptr;
  });
}

extern "C" JNIEXPORT jobject JNICALL
Java_app_opendocument_core_PdfShadingFill_transformNative(JNIEnv *env, jobject,
                                                          jlong handle) {
  return odr_jni::guarded(env, [&] {
    return make_matrix(env, content<odr::PdfShadingFill>(handle).transform());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfShadingFill_alphaNative(JNIEnv *env, jobject,
                                                      jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfShadingFill>(handle).alpha(); });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_app_opendocument_core_PdfGroup_contentNative(JNIEnv *env, jobject,
                                                  jlong handle) {
  return odr_jni::guarded(env, [&] {
    return wrap_contents(env, content<odr::PdfGroup>(handle).content());
  });
}

extern "C" JNIEXPORT jdouble JNICALL
Java_app_opendocument_core_PdfGroup_alphaNative(JNIEnv *env, jobject,
                                                jlong handle) {
  return odr_jni::guarded(
      env, [&] { return content<odr::PdfGroup>(handle).alpha(); });
}
