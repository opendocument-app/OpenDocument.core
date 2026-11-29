#include "odr_jni.hpp"

#include <odr/document.hpp>
#include <odr/file.hpp>
#include <odr/text.hpp>

namespace {

using odr_jni::from_handle;
using odr_jni::guarded;
using odr_jni::to_jstring;

} // namespace

// app.opendocument.core.PlainText (static entry points)

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PlainText_translateFile(JNIEnv *env, jclass,
                                                   jlong file_handle) {
  return guarded(env, [&] {
    return to_jstring(
        env, odr::text::translate(*from_handle<odr::DecodedFile>(file_handle)));
  });
}

extern "C" JNIEXPORT jstring JNICALL
Java_app_opendocument_core_PlainText_translateDocument(JNIEnv *env, jclass,
                                                       jlong document_handle) {
  return guarded(env, [&] {
    return to_jstring(env, odr::text::translate(
                               *from_handle<odr::Document>(document_handle)));
  });
}
