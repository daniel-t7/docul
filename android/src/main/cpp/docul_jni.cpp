#include <jni.h>

#include <cstring>
#include <string>
#include <vector>

#include "docul/docul.h"
#include "docul/docul_types.h"

namespace {

std::string jstring_to_utf8(JNIEnv* env, jstring value) {
  if (!value) return {};
  const char* chars = env->GetStringUTFChars(value, nullptr);
  if (!chars) return {};
  std::string out(chars);
  env->ReleaseStringUTFChars(value, chars);
  return out;
}

jstring utf8_to_jstring(JNIEnv* env, const char* value) {
  return env->NewStringUTF(value ? value : "");
}

template <typename T>
T* from_handle(jlong handle) {
  return reinterpret_cast<T*>(static_cast<intptr_t>(handle));
}

jlong to_handle(const void* pointer) {
  return reinterpret_cast<jlong>(const_cast<void*>(pointer));
}

}  // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_createEngine(JNIEnv*, jclass) {
  return to_handle(docul_engine_create());
}

JNIEXPORT void JNICALL
Java_expo_modules_docul_DoculNative_destroyEngine(JNIEnv*, jclass, jlong engine) {
  docul_engine_destroy(from_handle<docul_engine>(engine));
}

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_openFile(JNIEnv* env, jclass,
                                             jlong engine, jstring path,
                                             jstring password) {
  std::string path_utf8 = jstring_to_utf8(env, path);
  std::string password_utf8 = jstring_to_utf8(env, password);
  docul_document* document = docul_open_file(
      from_handle<docul_engine>(engine), path_utf8.c_str(),
      password ? password_utf8.c_str() : nullptr);
  if (!document) return 0;
  return to_handle(document);
}

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_openMemory(JNIEnv* env, jclass,
                                               jlong engine, jbyteArray data,
                                               jstring password) {
  if (!data) return 0;
  jsize size = env->GetArrayLength(data);
  jbyte* bytes = env->GetByteArrayElements(data, nullptr);
  if (!bytes) return 0;
  std::string password_utf8 = jstring_to_utf8(env, password);
  docul_document* document = docul_open_memory(
      from_handle<docul_engine>(engine), bytes, static_cast<size_t>(size),
      password_utf8.empty() ? nullptr : password_utf8.c_str());
  env->ReleaseByteArrayElements(data, bytes, JNI_ABORT);
  if (!document) return 0;
  return to_handle(document);
}

JNIEXPORT jint JNICALL
Java_expo_modules_docul_DoculNative_closeDocument(JNIEnv*, jclass, jlong document) {
  docul_result result = docul_document_close(from_handle<docul_document>(document));
  return static_cast<jint>(result.code);
}

JNIEXPORT jint JNICALL
Java_expo_modules_docul_DoculNative_getPageCount(JNIEnv*, jclass, jlong document) {
  int32_t count = 0;
  docul_result result =
      docul_get_page_count(from_handle<docul_document>(document), &count);
  if (result.code != DOCUL_OK) return -1;
  return static_cast<jint>(count);
}

JNIEXPORT jfloatArray JNICALL
Java_expo_modules_docul_DoculNative_getPageSize(JNIEnv* env, jclass,
                                                jlong document, jint index) {
  float width = 0.0f;
  float height = 0.0f;
  docul_result result = docul_get_page_size(
      from_handle<docul_document>(document), index, &width, &height);
  if (result.code != DOCUL_OK) return nullptr;
  jfloatArray out = env->NewFloatArray(2);
  if (!out) return nullptr;
  jfloat values[2] = {width, height};
  env->SetFloatArrayRegion(out, 0, 2, values);
  return out;
}

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_renderPage(JNIEnv*, jclass,
                                               jlong document, jint page_index,
                                               jint width_px, jint height_px,
                                               jint format) {
  docul_render_params params{};
  params.page_index = page_index;
  params.scale = 1.0f;
  params.use_target_size = 1;
  params.width_px = width_px;
  params.height_px = height_px;
  params.rotation = 0;
  params.flags = 0x01;  // DOCUL_RENDER_ANNOTATIONS
  params.format = format == 1 ? DOCUL_FMT_RGBA : DOCUL_FMT_BGRA;
  params.no_cache = 0;
  docul_bitmap* bitmap =
      docul_render_page(from_handle<docul_document>(document), &params);
  if (!bitmap) return 0;
  return to_handle(bitmap);
}

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_renderPageProgressive(
    JNIEnv*, jclass, jlong document, jint page_index, jint width_px,
    jint height_px, jint format) {
  docul_render_params params{};
  params.page_index = page_index;
  params.scale = 1.0f;
  params.use_target_size = 1;
  params.width_px = width_px;
  params.height_px = height_px;
  params.rotation = 0;
  params.flags = 0x01;
  params.format = format == 1 ? DOCUL_FMT_RGBA : DOCUL_FMT_BGRA;
  params.no_cache = 0;
  return to_handle(docul_render_page_progressive(
      from_handle<docul_document>(document), &params, nullptr, nullptr));
}

JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_renderThumbnail(JNIEnv*, jclass,
                                                    jlong document,
                                                    jint page_index,
                                                    jint max_edge,
                                                    jint format) {
  docul_bitmap* bitmap = docul_render_thumbnail(
      from_handle<docul_document>(document), page_index,
      static_cast<uint32_t>(max_edge),
      format == 1 ? DOCUL_FMT_RGBA : DOCUL_FMT_BGRA);
  if (!bitmap) return 0;
  return to_handle(bitmap);
}

JNIEXPORT jint JNICALL
Java_expo_modules_docul_DoculNative_destroyBitmap(JNIEnv*, jclass,
                                                  jlong bitmap) {
  docul_result result =
      docul_bitmap_destroy(from_handle<docul_bitmap>(bitmap));
  return static_cast<jint>(result.code);
}

JNIEXPORT jintArray JNICALL
Java_expo_modules_docul_DoculNative_bitmapInfo(JNIEnv* env, jclass,
                                               jlong bitmap) {
  docul_bitmap_info info{};
  docul_result result =
      docul_bitmap_get_info(from_handle<docul_bitmap>(bitmap), &info);
  if (result.code != DOCUL_OK) return nullptr;
  jintArray out = env->NewIntArray(4);
  if (!out) return nullptr;
  jint values[4] = {info.width, info.height, info.stride,
                    static_cast<jint>(info.format)};
  env->SetIntArrayRegion(out, 0, 4, values);
  return out;
}

// Copies the locked pixel view into a new Java byte[] (stride preserved).
// The view is released before returning; the bitmap handle stays owned by
// native code and must still be destroyed by the caller.
JNIEXPORT jbyteArray JNICALL
Java_expo_modules_docul_DoculNative_copyBitmapPixels(JNIEnv* env, jclass,
                                                     jlong bitmap) {
  docul_bitmap* handle = from_handle<docul_bitmap>(bitmap);
  const docul_pixel_view* view = nullptr;
  docul_result result = docul_bitmap_lock(handle, &view);
  if (result.code != DOCUL_OK || !view) return nullptr;

  jsize length = static_cast<jsize>(view->stride * view->height);
  jbyteArray out = env->NewByteArray(length);
  if (out) {
    jbyte* target = env->GetByteArrayElements(out, nullptr);
    if (target) {
      const uint8_t* source = view->data;
      for (int32_t row = 0; row < view->height; ++row) {
        std::memcpy(target + static_cast<jsize>(row) * view->stride,
                    source + static_cast<size_t>(row) * view->stride,
                    static_cast<size_t>(view->stride));
      }
      env->ReleaseByteArrayElements(out, target, 0);
    }
  }
  docul_view_release(view);
  return out;
}

JNIEXPORT jint JNICALL
Java_expo_modules_docul_DoculNative_lastErrorCode(JNIEnv*, jclass) {
  return static_cast<jint>(docul_last_error().code);
}

JNIEXPORT jstring JNICALL
Java_expo_modules_docul_DoculNative_lastErrorMessage(JNIEnv* env, jclass) {
  return utf8_to_jstring(env, docul_last_error().message);
}

}  // extern "C"
