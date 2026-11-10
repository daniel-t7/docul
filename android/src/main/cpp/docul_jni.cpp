#include <jni.h>

#include "docul/docul.h"

extern "C" JNIEXPORT jlong JNICALL
Java_expo_modules_docul_DoculNative_createEngine(JNIEnv*, jclass) {
  return reinterpret_cast<jlong>(docul_engine_create());
}

extern "C" JNIEXPORT void JNICALL
Java_expo_modules_docul_DoculNative_destroyEngine(JNIEnv*, jclass, jlong handle) {
  docul_engine_destroy(reinterpret_cast<docul_engine*>(handle));
}
