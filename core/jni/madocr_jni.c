/* JNI sloj za Android: tanak prelaz izmedju Jave i zajednickog OCR jezgra (izdvojena proba, nije deo aplikacije).
 * Modeli i slika stizu kao direktni ByteBuffer-i (bez kopiranja); rezultat je JSON u UTF-8 bajtovima.
 * Greska jezgra postaje IllegalStateException sa porukom "MADOCR_<KOD>: <opis>"; proces se ne prekida. */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "madocr.h"

typedef struct { MadOcr* h; jobject refs[3]; } Handle;

static void throw_code(JNIEnv* env, int code, const char* msg) {
  char buf[640]; jclass cls = (*env)->FindClass(env, "java/lang/IllegalStateException");
  snprintf(buf, sizeof buf, "MADOCR_%s: %s", madocr_error_name(code), msg ? msg : "");
  if (cls) (*env)->ThrowNew(env, cls, buf);
}

JNIEXPORT jlong JNICALL Java_app_mojautodnevnik_ocrcore_MadOcrNative_nativeCreate(JNIEnv* env, jclass cls, jobject det, jobject latin, jobject cyrillic, jint threads) {
  MadOcrModels m; Handle* hd; char err[512]; int code, i; jobject src[3];
  (void)cls; src[0] = det; src[1] = latin; src[2] = cyrillic;
  for (i = 0; i < 3; i++) if (!src[i] || !(*env)->GetDirectBufferAddress(env, src[i]) || (*env)->GetDirectBufferCapacity(env, src[i]) <= 0) { throw_code(env, MADOCR_ERR_ARG, "model mora biti direktni ByteBuffer"); return 0; }
  hd = (Handle*)calloc(1, sizeof *hd);
  if (!hd) { throw_code(env, MADOCR_ERR_MEMORY, "nema memorije"); return 0; }
  /* bajtovi modela moraju ostati dostupni dok jezgro postoji */
  for (i = 0; i < 3; i++) hd->refs[i] = (*env)->NewGlobalRef(env, src[i]);
  m.det = (*env)->GetDirectBufferAddress(env, det); m.det_len = (size_t)(*env)->GetDirectBufferCapacity(env, det);
  m.latin = (*env)->GetDirectBufferAddress(env, latin); m.latin_len = (size_t)(*env)->GetDirectBufferCapacity(env, latin);
  m.cyrillic = (*env)->GetDirectBufferAddress(env, cyrillic); m.cyrillic_len = (size_t)(*env)->GetDirectBufferCapacity(env, cyrillic);
  m.threads = (int)threads;
  code = madocr_create(&m, &hd->h, err, sizeof err);
  if (code != MADOCR_OK) {
    for (i = 0; i < 3; i++) if (hd->refs[i]) (*env)->DeleteGlobalRef(env, hd->refs[i]);
    free(hd); throw_code(env, code, err); return 0;
  }
  return (jlong)(intptr_t)hd;
}

JNIEXPORT jbyteArray JNICALL Java_app_mojautodnevnik_ocrcore_MadOcrNative_nativeRun(JNIEnv* env, jclass cls, jlong handle, jobject pixels, jint width, jint height, jint stride, jint format, jint max_side, jint timeout_ms) {
  Handle* hd = (Handle*)(intptr_t)handle; MadOcrImage im; MadOcrOptions opt; MadOcrResult* r = NULL; int code; char* json; jbyteArray out; jlong cap; size_t n; int bpp;
  (void)cls;
  if (!hd || !hd->h) { throw_code(env, MADOCR_ERR_ARG, "jezgro nije ucitano"); return NULL; }
  im.data = pixels ? (const uint8_t*)(*env)->GetDirectBufferAddress(env, pixels) : NULL; cap = pixels ? (*env)->GetDirectBufferCapacity(env, pixels) : 0;
  bpp = format == MADOCR_PIXEL_GRAY ? 1 : format == MADOCR_PIXEL_RGB ? 3 : 4;
  /* bafer mora pokriti celu sliku: jezgro nikad ne cita izvan njega */
  if (!im.data || width <= 0 || height <= 0 || stride < width * bpp || (jlong)stride * (jlong)(height - 1) + (jlong)width * bpp > cap) { throw_code(env, MADOCR_ERR_ARG, "slika i bafer se ne slazu"); return NULL; }
  im.width = (int)width; im.height = (int)height; im.stride = (int)stride; im.format = (int)format;
  memset(&opt, 0, sizeof opt); /* sva ostala podesavanja: podrazumevano */
  opt.max_side = (int)max_side; opt.timeout_ms = (int)timeout_ms;
  code = madocr_run(hd->h, &im, &opt, &r);
  if (code != MADOCR_OK) { throw_code(env, code, madocr_last_error(hd->h)); return NULL; }
  json = madocr_result_json(r); madocr_result_free(r);
  if (!json) { throw_code(env, MADOCR_ERR_MEMORY, "nema memorije"); return NULL; }
  n = strlen(json); out = (*env)->NewByteArray(env, (jsize)n);
  if (out) (*env)->SetByteArrayRegion(env, out, 0, (jsize)n, (const jbyte*)json);
  madocr_free(json); return out;
}

JNIEXPORT void JNICALL Java_app_mojautodnevnik_ocrcore_MadOcrNative_nativeCancel(JNIEnv* env, jclass cls, jlong handle) {
  Handle* hd = (Handle*)(intptr_t)handle; (void)env; (void)cls;
  if (hd && hd->h) madocr_cancel(hd->h);
}

JNIEXPORT void JNICALL Java_app_mojautodnevnik_ocrcore_MadOcrNative_nativeDestroy(JNIEnv* env, jclass cls, jlong handle) {
  Handle* hd = (Handle*)(intptr_t)handle; int i; (void)cls;
  if (!hd) return;
  madocr_destroy(hd->h);
  for (i = 0; i < 3; i++) if (hd->refs[i]) (*env)->DeleteGlobalRef(env, hd->refs[i]);
  free(hd);
}

JNIEXPORT jstring JNICALL Java_app_mojautodnevnik_ocrcore_MadOcrNative_nativeVersion(JNIEnv* env, jclass cls) {
  char buf[96]; (void)cls; snprintf(buf, sizeof buf, "%s / ONNX Runtime %s", MADOCR_VERSION, madocr_runtime_version());
  return (*env)->NewStringUTF(env, buf);
}
