/* Probni program za izdvojenu proveru ONNX Runtime biblioteke (nije deo aplikacije).
 * Bez mreze: cita samo fajlove sa diska i ispisuje merenja.
 *
 *   ortprobe run <ime> <model.ort> <ulaz.bin> <ref.bin> <N> <C> <H> <W> <izlaz.bin>
 *   ortprobe loadall <m1.ort> <m2.ort> <m3.ort>   (memorija kada su sva tri modela ucitana odjednom)
 *   ortprobe reject <model.onnx>
 *   ortprobe version
 *
 * Izlazni kodovi: 0 uspeh; 1 greska biblioteke ili fajla; 2 strukturno odstupanje (oblik, NaN, drugaciji
 * znak/maska); 3 obican ONNX model je PRIHVACEN (mora biti odbijen). Brojcano odstupanje iznad 1e-5 se
 * ispisuje (DIFF_OVER_TOL), a o njemu odlucuje skripta koja poziva program.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/resource.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#ifndef NO_ORT
#include "onnxruntime_c_api.h"
#endif

#define TOL 1e-5

#ifndef NO_ORT
static double now_ms(void) {
  struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
#endif
/* Trenutno zauzece memorije procesa u bajtovima (iOS/macOS: phys_footprint; drugde 0). */
static double footprint(void) {
#ifdef __APPLE__
  task_vm_info_data_t info; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) == KERN_SUCCESS) return (double)info.phys_footprint;
#endif
  return 0;
}
#ifndef NO_ORT
/* Najvece zauzece od pocetka procesa u bajtovima. */
static double peak_rss(void) {
  struct rusage u; getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
  return (double)u.ru_maxrss;
#else
  return (double)u.ru_maxrss * 1024.0;
#endif
}
static float* read_floats(const char* path, size_t expect, size_t* got) {
  FILE* f = fopen(path, "rb"); if (!f) { printf("ERROR=cannot open %s\n", path); return NULL; }
  fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
  size_t n = (size_t)sz / sizeof(float);
  if (expect && n != expect) { printf("ERROR=%s has %zu floats, expected %zu\n", path, n, expect); fclose(f); return NULL; }
  float* p = (float*)malloc(n * sizeof(float));
  if (fread(p, sizeof(float), n, f) != n) { printf("ERROR=short read %s\n", path); fclose(f); free(p); return NULL; }
  fclose(f); *got = n; return p;
}
static int cmp_double(const void* a, const void* b) { double x = *(const double*)a, y = *(const double*)b; return x < y ? -1 : x > y; }

#endif

#ifdef NO_ORT
int main(void) { printf("MODE=stub\nFOOTPRINT_BYTES=%.0f\n", footprint()); return 0; }
#else
static const OrtApi* g;
#define CK(x) do { OrtStatus* s_ = (x); if (s_) { printf("ERROR=%s\n", g->GetErrorMessage(s_)); g->ReleaseStatus(s_); return 1; } } while (0)

static int do_reject(const char* path) {
  OrtEnv* env; CK(g->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "probe", &env));
  OrtSessionOptions* so; CK(g->CreateSessionOptions(&so));
  OrtSession* sess = NULL;
  printf("REJECT_ATTEMPT=%s\n", path); fflush(stdout);
  OrtStatus* s = g->CreateSession(env, path, so, &sess);
  if (s) { printf("REJECTED=1\nREJECT_MESSAGE=%s\n", g->GetErrorMessage(s)); g->ReleaseStatus(s); return 0; }
  printf("REJECTED=0\nERROR=plain ONNX model was accepted\n"); return 3;
}

static int do_loadall(char** m) {
  double fp0 = footprint();
  OrtEnv* env; CK(g->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "probe", &env));
  OrtSessionOptions* so; CK(g->CreateSessionOptions(&so));
  CK(g->SetIntraOpNumThreads(so, 1)); CK(g->SetInterOpNumThreads(so, 1));
  OrtSession* sess[3]; double t0 = now_ms();
  for (int i = 0; i < 3; i++) CK(g->CreateSession(env, m[i], so, &sess[i]));
  printf("LOADALL_MODELS=3\nLOADALL_MS=%.2f\nFOOTPRINT_START_MB=%.2f\nFOOTPRINT_ALL_LOADED_MB=%.2f\nPEAK_MB=%.2f\n",
         now_ms() - t0, fp0 / 1048576.0, footprint() / 1048576.0, peak_rss() / 1048576.0);
  return 0;
}

static int do_run(char** a) {
  const char* name = a[0]; const char* model = a[1];
  int64_t shp[4] = { atoll(a[4]), atoll(a[5]), atoll(a[6]), atoll(a[7]) };
  size_t n_in = (size_t)(shp[0] * shp[1] * shp[2] * shp[3]), got = 0, n_ref = 0;
  float* in = read_floats(a[2], n_in, &got); if (!in) return 1;
  float* ref = read_floats(a[3], 0, &n_ref); if (!ref) return 1;
  printf("CASE=%s\nMODEL=%s\n", name, model);
  double fp0 = footprint();

  OrtEnv* env; CK(g->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "probe", &env));
  OrtSessionOptions* so; CK(g->CreateSessionOptions(&so));
  CK(g->SetIntraOpNumThreads(so, 1)); CK(g->SetInterOpNumThreads(so, 1));
  double t0 = now_ms();
  OrtSession* sess; CK(g->CreateSession(env, model, so, &sess));
  double t_load = now_ms() - t0, fp_load = footprint();

  OrtMemoryInfo* mi; CK(g->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mi));
  OrtValue* iv = NULL;
  CK(g->CreateTensorWithDataAsOrtValue(mi, in, n_in * sizeof(float), shp, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &iv));
  OrtAllocator* al; CK(g->GetAllocatorWithDefaultOptions(&al));
  char* iname; char* oname;
  CK(g->SessionGetInputName(sess, 0, al, &iname)); CK(g->SessionGetOutputName(sess, 0, al, &oname));
  const char* ins[1] = { iname }; const char* outs[1] = { oname };

  enum { RUNS = 5 };
  double times[RUNS]; OrtValue* ov = NULL;
  for (int r = 0; r < RUNS; r++) {
    if (ov) { g->ReleaseValue(ov); ov = NULL; }
    double t = now_ms();
    CK(g->Run(sess, NULL, ins, (const OrtValue* const*)&iv, 1, outs, 1, &ov));
    times[r] = now_ms() - t;
  }
  double first = times[0], fp_run = footprint();
  qsort(times, RUNS, sizeof(double), cmp_double);

  OrtTensorTypeAndShapeInfo* ti; CK(g->GetTensorTypeAndShape(ov, &ti));
  size_t cnt; CK(g->GetTensorShapeElementCount(ti, &cnt));
  size_t nd; CK(g->GetDimensionsCount(ti, &nd)); int64_t d[8] = { 0 }; if (nd > 8) nd = 8; CK(g->GetDimensions(ti, d, nd));
  float* o; CK(g->GetTensorMutableData(ov, (void**)&o));
  printf("INPUT_NAME=%s\nOUTPUT_NAME=%s\nOUTPUT_SHAPE=", iname, oname);
  for (size_t i = 0; i < nd; i++) printf("%lld%s", (long long)d[i], i + 1 < nd ? "x" : "\n");
  printf("LOAD_MS=%.2f\nRUN_FIRST_MS=%.2f\nRUN_MEDIAN_MS=%.2f\nRUN_MIN_MS=%.2f\n", t_load, first, times[RUNS / 2], times[0]);
  printf("FOOTPRINT_START_MB=%.2f\nFOOTPRINT_LOADED_MB=%.2f\nFOOTPRINT_AFTER_RUN_MB=%.2f\nPEAK_MB=%.2f\n",
         fp0 / 1048576.0, fp_load / 1048576.0, fp_run / 1048576.0, peak_rss() / 1048576.0);

  FILE* f = fopen(a[8], "wb"); if (f) { fwrite(o, sizeof(float), cnt, f); fclose(f); }
  if (cnt != n_ref) { printf("ERROR=output has %zu values, reference %zu\nSTRUCT_OK=0\n", cnt, n_ref); return 2; }

  double maxd = 0, sumd = 0; size_t maxi = 0, over = 0, nans = 0;
  for (size_t i = 0; i < cnt; i++) {
    if (isnan(o[i]) || isinf(o[i])) { nans++; continue; }
    double x = fabs((double)o[i] - (double)ref[i]); sumd += x;
    if (x > maxd) { maxd = x; maxi = i; }
    if (x > TOL) over++;
  }
  printf("VALUES=%zu\nMAX_ABS_DIFF=%.3e\nMEAN_ABS_DIFF=%.3e\nMAX_DIFF_INDEX=%zu\nMAX_DIFF_OUT=%.9g\nMAX_DIFF_REF=%.9g\nVALUES_OVER_TOL=%zu\nNAN_OR_INF=%zu\n",
         cnt, maxd, sumd / (double)cnt, maxi, (double)o[maxi], (double)ref[maxi], over, nans);

  /* Strukturno poredjenje: ono od cega zavisi procitani tekst. */
  size_t mismatch = 0, units = 0;
  if (nd == 3) {            /* prepoznavanje: najverovatniji znak po koraku */
    size_t T = (size_t)d[1], K = (size_t)d[2]; units = T;
    for (size_t t = 0; t < T; t++) {
      size_t ao = 0, ar = 0;
      for (size_t k = 1; k < K; k++) { if (o[t * K + k] > o[t * K + ao]) ao = k; if (ref[t * K + k] > ref[t * K + ar]) ar = k; }
      if (ao != ar) mismatch++;
    }
    printf("COMPARE=argmax_per_step\n");
  } else {                  /* detekcija: maska teksta na pragu 0.3 */
    units = cnt;
    for (size_t i = 0; i < cnt; i++) if ((o[i] > 0.3f) != (ref[i] > 0.3f)) mismatch++;
    printf("COMPARE=mask_threshold_0.3\n");
  }
  printf("STRUCT_UNITS=%zu\nSTRUCT_MISMATCH=%zu\n", units, mismatch);
  int struct_ok = (mismatch == 0 && nans == 0);
  printf("STRUCT_OK=%d\nDIFF_OVER_TOL=%d\nTOLERANCE=%.0e\n", struct_ok, maxd > TOL ? 1 : 0, TOL);
  return struct_ok ? 0 : 2;
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  g = OrtGetApiBase()->GetApi(ORT_API_VERSION);
  if (!g) { printf("ERROR=API version %d not available\n", ORT_API_VERSION); return 1; }
  printf("ORT_VERSION=%s\n", OrtGetApiBase()->GetVersionString());
  if (argc == 2 && !strcmp(argv[1], "version")) return 0;
  if (argc == 3 && !strcmp(argv[1], "reject")) return do_reject(argv[2]);
  if (argc == 5 && !strcmp(argv[1], "loadall")) return do_loadall(argv + 2);
  if (argc == 11 && !strcmp(argv[1], "run")) return do_run(argv + 2);
  printf("ERROR=usage\n"); return 1;
}
#endif
