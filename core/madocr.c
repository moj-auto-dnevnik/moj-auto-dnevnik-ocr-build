/* Zajednicko OCR jezgro (Android i iOS) - izdvojena implementacija, nije deo aplikacije.
 * Tok: slika -> smanjenje -> detekcija teksta (PP-OCRv5 mobile det; po potrebi po trakama) -> provera orijentacije
 * (polozena ili naopaka slika) -> okviri redova -> isecanje -> citanje svakog reda sa oba modela (latinica, cirilica)
 * -> spajanje pisama i ponovno citanje komada drugog pisma -> redosled -> rezultat sa oznakom nesigurnih znakova.
 * Nema mreze, fajlova ni globalnog stanja; sve greske se vracaju kao kod + poruka. */
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "madocr.h"
#include "madocr_dict.h"
#include "onnxruntime_c_api.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DET_THRESH 0.3f
#define BOX_THRESH 0.6f
#define UNCLIP 1.5
#define MIN_REGION 9
#define MIN_BOX_SIDE 5.0
#define MAX_BOXES 1000
#define MAX_SKEW_RAD 0.3490658503988659 /* 20 stepeni */
#define REC_H 48
#define REC_MIN_W 16
#define REC_MAX_W 1600
#define MIN_CONF 0.3f
#define MAX_PIXELS 64000000LL /* 64 MP: veca slika se odbija pre zauzimanja memorije */
#define MAX_CROP_PIXELS 8000000LL
#define DEFAULT_MAX_SIDE 1280
#define DEFAULT_THREADS 2
#define RARE_OVER_CHAR 20.0f   /* retko slovo prema izabranom znaku */
#ifndef RARE_OVER_BLANK
#define RARE_OVER_BLANK 5.0f   /* retko slovo prema praznom mestu */
#endif
#define FOREIGN_MIN 0.2f
#define REREAD_MIN_CONF 0.6f
#define MAX_REREADS 8          /* po jednom redu */
#define DET_BAND_OVERLAP 96
#define ORIENT_SAMPLES 4
#define ORIENT_MARGIN 0.08
#define UNC_RATIO 0.3f         /* drugi kandidat sa bar 30 % verovatnoce izabranog: znak je nesiguran */

#ifdef MADOCR_FAULT_TEST
/* Samo za probe: N-to zauzimanje memorije u jezgru ne uspeva (provera da se svaka greska bezbedno vraca). */
static atomic_long g_alloc_count, g_fail_at = -1;
void madocr_test_fail_at(long n) { atomic_store(&g_alloc_count, 0); atomic_store(&g_fail_at, n); }
long madocr_test_alloc_count(void) { return atomic_load(&g_alloc_count); }
static int x_fail(void) { long c = atomic_fetch_add(&g_alloc_count, 1), f = atomic_load(&g_fail_at); return f >= 0 && c == f; }
static void* x_malloc(size_t n) { return x_fail() ? NULL : malloc(n); }
static void* x_calloc(size_t a, size_t b) { return x_fail() ? NULL : calloc(a, b); }
static void* x_realloc(void* p, size_t n) { return x_fail() ? NULL : realloc(p, n); }
#define malloc x_malloc
#define calloc x_calloc
#define realloc x_realloc
#endif

typedef struct { uint32_t cp; uint8_t cls, rare; } DictInfo;
static DictInfo* dict_info(const char* const* dict, size_t K, int cyrillic_model);

struct MadOcr {
  const OrtApi* g; OrtEnv* env; OrtSession* sess[3]; OrtMemoryInfo* mi; OrtRunOptions* ro; OrtAllocator* al;
  char* in_name[3]; char* out_name[3]; DictInfo* di[3];
  atomic_flag busy; atomic_int cancel;
  char err[512];
};

/* ---------- SHA-256 ---------- */
typedef struct { uint32_t s[8]; uint64_t len; uint8_t buf[64]; size_t n; } Sha;
static const uint32_t SHA_K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
  0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
  0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
  0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(Sha* c, const uint8_t* p) {
  uint32_t w[64], a, b, d, e, f, g, h, cc, t1, t2; int i;
  for (i = 0; i < 16; i++) w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) | ((uint32_t)p[i * 4 + 2] << 8) | p[i * 4 + 3];
  for (; i < 64; i++) w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
  a = c->s[0]; b = c->s[1]; cc = c->s[2]; d = c->s[3]; e = c->s[4]; f = c->s[5]; g = c->s[6]; h = c->s[7];
  for (i = 0; i < 64; i++) {
    t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + SHA_K[i] + w[i];
    t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
    h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
  }
  c->s[0] += a; c->s[1] += b; c->s[2] += cc; c->s[3] += d; c->s[4] += e; c->s[5] += f; c->s[6] += g; c->s[7] += h;
}
void madocr_sha256_hex(const void* data, size_t len, char out[65]) {
  static const uint32_t init[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
  Sha c; const uint8_t* p = (const uint8_t*)data; size_t i; uint8_t tail[128]; size_t rem, tn; uint64_t bits = (uint64_t)len * 8;
  memcpy(c.s, init, sizeof init);
  for (i = 0; i + 64 <= len; i += 64) sha_block(&c, p + i);
  rem = len - i; memset(tail, 0, sizeof tail); if (rem) memcpy(tail, p + i, rem);
  tail[rem] = 0x80; tn = rem < 56 ? 64 : 128;
  for (i = 0; i < 8; i++) tail[tn - 1 - i] = (uint8_t)(bits >> (8 * i));
  sha_block(&c, tail); if (tn == 128) sha_block(&c, tail + 64);
  for (i = 0; i < 8; i++) snprintf(out + i * 8, 9, "%08x", c.s[i]);
  out[64] = 0;
}
const char* madocr_expected_sha256(int which) {
  return which == 0 ? MADOCR_SHA_DET : which == 1 ? MADOCR_SHA_LATIN : which == 2 ? MADOCR_SHA_CYRILLIC : "";
}

/* ---------- pomocno ---------- */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
const char* madocr_error_name(int code) {
  switch (code) {
    case MADOCR_OK: return "OK"; case MADOCR_ERR_ARG: return "ARG"; case MADOCR_ERR_MODEL_HASH: return "MODEL_HASH";
    case MADOCR_ERR_RUNTIME: return "RUNTIME"; case MADOCR_ERR_MEMORY: return "MEMORY"; case MADOCR_ERR_CANCELLED: return "CANCELLED";
    case MADOCR_ERR_TIMEOUT: return "TIMEOUT"; case MADOCR_ERR_BUSY: return "BUSY"; default: return "UNKNOWN";
  }
}
const char* madocr_runtime_version(void) { return OrtGetApiBase()->GetVersionString(); }
void madocr_free(void* p) { free(p); }
const char* madocr_last_error(MadOcr* h) { return h ? h->err : ""; }
static void ort_drop(const OrtApi* g, OrtStatus* s) { if (s) g->ReleaseStatus(s); }
static int ort_fail(MadOcr* h, OrtStatus* s) {
  if (!s) return 0;
  snprintf(h->err, sizeof h->err, "%s", h->g->GetErrorMessage(s)); h->g->ReleaseStatus(s); return 1;
}

/* ---------- ucitavanje ---------- */
void madocr_destroy(MadOcr* h) {
  int i; if (!h) return;
  if (h->g) {
    for (i = 0; i < 3; i++) {
      if (h->al && h->in_name[i]) ort_drop(h->g, h->g->AllocatorFree(h->al, h->in_name[i]));
      if (h->al && h->out_name[i]) ort_drop(h->g, h->g->AllocatorFree(h->al, h->out_name[i]));
      if (h->sess[i]) h->g->ReleaseSession(h->sess[i]);
    }
    if (h->ro) h->g->ReleaseRunOptions(h->ro);
    if (h->mi) h->g->ReleaseMemoryInfo(h->mi);
    if (h->env) h->g->ReleaseEnv(h->env);
  }
  free(h->di[1]); free(h->di[2]);
  free(h);
}
int madocr_create(const MadOcrModels* m, MadOcr** out, char* err, size_t err_len) {
  static const char* const names[3] = { "detekcija", "latinica", "cirilica" };
  const void* data[3]; size_t len[3]; char hex[65]; int i, code = MADOCR_ERR_RUNTIME; MadOcr* h; OrtSessionOptions* so = NULL;
  if (err && err_len) err[0] = 0;
  if (out) *out = NULL;
  if (!m || !out) { if (err) snprintf(err, err_len, "nedostaje argument"); return MADOCR_ERR_ARG; }
  data[0] = m->det; len[0] = m->det_len; data[1] = m->latin; len[1] = m->latin_len; data[2] = m->cyrillic; len[2] = m->cyrillic_len;
  for (i = 0; i < 3; i++) {
    if (!data[i] || !len[i]) { if (err) snprintf(err, err_len, "model nije predat: %s", names[i]); return MADOCR_ERR_ARG; }
    madocr_sha256_hex(data[i], len[i], hex);
    if (strcmp(hex, madocr_expected_sha256(i)) != 0) {
      if (err) snprintf(err, err_len, "model %s nema ocekivani SHA-256 (%s)", names[i], hex);
      return MADOCR_ERR_MODEL_HASH;
    }
  }
  h = (MadOcr*)calloc(1, sizeof *h);
  if (!h) { if (err) snprintf(err, err_len, "nema memorije"); return MADOCR_ERR_MEMORY; }
  atomic_flag_clear(&h->busy); atomic_store(&h->cancel, 0);
  h->di[1] = dict_info(MADOCR_DICT_LATIN, MADOCR_DICT_LATIN_N, 0); h->di[2] = dict_info(MADOCR_DICT_CYRILLIC, MADOCR_DICT_CYRILLIC_N, 1);
  if (!h->di[1] || !h->di[2]) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto fail; }
  h->g = OrtGetApiBase()->GetApi(ORT_API_VERSION);
  if (!h->g) { snprintf(h->err, sizeof h->err, "ONNX Runtime ne podrzava API %d", ORT_API_VERSION); goto fail; }
  if (ort_fail(h, h->g->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "madocr", &h->env))) goto fail;
  if (ort_fail(h, h->g->CreateSessionOptions(&so))) goto fail;
  if (ort_fail(h, h->g->SetIntraOpNumThreads(so, m->threads > 0 ? m->threads : DEFAULT_THREADS))) goto fail;
  if (ort_fail(h, h->g->SetInterOpNumThreads(so, 1))) goto fail;
  /* Ulazi su svaki put druge velicine: bez zadrzavanja velikih blokova izmedju obrada. */
  if (ort_fail(h, h->g->DisableCpuMemArena(so))) goto fail;
  if (ort_fail(h, h->g->DisableMemPattern(so))) goto fail;
  if (ort_fail(h, h->g->GetAllocatorWithDefaultOptions(&h->al))) goto fail;
  for (i = 0; i < 3; i++) {
    if (ort_fail(h, h->g->CreateSessionFromArray(h->env, data[i], len[i], so, &h->sess[i]))) goto fail;
    if (ort_fail(h, h->g->SessionGetInputName(h->sess[i], 0, h->al, &h->in_name[i]))) goto fail;
    if (ort_fail(h, h->g->SessionGetOutputName(h->sess[i], 0, h->al, &h->out_name[i]))) goto fail;
  }
  if (ort_fail(h, h->g->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &h->mi))) goto fail;
  if (ort_fail(h, h->g->CreateRunOptions(&h->ro))) goto fail;
  h->g->ReleaseSessionOptions(so);
  *out = h; return MADOCR_OK;
fail:
  if (strstr(h->err, "alloc")) code = MADOCR_ERR_MEMORY; /* ONNX Runtime nije dobio memoriju pri ucitavanju modela */
  if (err) snprintf(err, err_len, "%s", h->err);
  if (so) h->g->ReleaseSessionOptions(so);
  madocr_destroy(h); return code;
}
void madocr_cancel(MadOcr* h) {
  if (!h) return;
  atomic_store(&h->cancel, 1);
  if (h->ro) ort_drop(h->g, h->g->RunOptionsSetTerminate(h->ro));
}

/* ---------- slika ---------- */
/* Pogled na sliku: rot = broj okretanja za 90 stepeni u smeru kazaljke (bez kopiranja slike). w,h su mere pogleda. */
typedef struct { const uint8_t* d; int w, h, bw, bh, stride, fmt, rot; } Src;
static inline void px(const Src* s, int x, int y, float* rgb) {
  int ox = x, oy = y; const uint8_t* p;
  switch (s->rot) {
    case 1: ox = y; oy = s->bh - 1 - x; break;
    case 2: ox = s->bw - 1 - x; oy = s->bh - 1 - y; break;
    case 3: ox = s->bw - 1 - y; oy = x; break;
    default: break;
  }
  p = s->d + (size_t)oy * (size_t)s->stride;
  switch (s->fmt) {
    case MADOCR_PIXEL_GRAY: rgb[0] = rgb[1] = rgb[2] = p[ox]; break;
    case MADOCR_PIXEL_RGB: p += (size_t)ox * 3; rgb[0] = p[0]; rgb[1] = p[1]; rgb[2] = p[2]; break;
    case MADOCR_PIXEL_BGRA: p += (size_t)ox * 4; rgb[0] = p[2]; rgb[1] = p[1]; rgb[2] = p[0]; break;
    default: p += (size_t)ox * 4; rgb[0] = p[0]; rgb[1] = p[1]; rgb[2] = p[2]; break;
  }
}
static int bytes_per_pixel(int fmt) { return fmt == MADOCR_PIXEL_GRAY ? 1 : fmt == MADOCR_PIXEL_RGB ? 3 : 4; }

/* Tezine za promenu velicine (trougaoni filter; pri smanjenju siri se sa odnosom, kao kod kvalitetnog smanjenja). */
typedef struct { int* start; int* cnt; float* w; int maxk; } Taps;
static void taps_free(Taps* t) { free(t->start); free(t->cnt); free(t->w); t->start = NULL; t->cnt = NULL; t->w = NULL; }
static int taps_make(int in, int out, Taps* t) {
  double scale = (double)in / (double)out, fs = scale < 1.0 ? 1.0 : scale, support = fs; int i, k;
  t->maxk = (int)ceil(support) * 2 + 1;
  t->start = (int*)malloc(sizeof(int) * (size_t)out); t->cnt = (int*)malloc(sizeof(int) * (size_t)out);
  t->w = (float*)malloc(sizeof(float) * (size_t)out * (size_t)t->maxk);
  if (!t->start || !t->cnt || !t->w) { taps_free(t); return 0; }
  for (i = 0; i < out; i++) {
    double center = (i + 0.5) * scale, sum = 0; int xmin = (int)(center - support + 0.5), xmax = (int)(center + support + 0.5), n;
    float* w = t->w + (size_t)i * (size_t)t->maxk;
    if (xmin < 0) xmin = 0;
    if (xmax > in) xmax = in;
    n = xmax - xmin; if (n > t->maxk) n = t->maxk;
    if (n < 1) { n = 1; if (xmin >= in) xmin = in - 1; }
    for (k = 0; k < n; k++) { double x = (k + xmin - center + 0.5) / fs; double v = x < 0 ? 1.0 + x : 1.0 - x; if (v < 0) v = 0; w[k] = (float)v; sum += v; }
    if (sum <= 0) { w[0] = 1; sum = 1; }
    for (k = 0; k < n; k++) w[k] = (float)(w[k] / sum);
    t->start[i] = xmin; t->cnt[i] = n;
  }
  return 1;
}
/* Promena velicine u (rw x rh), izlaz: RGB redom, vrednosti 0..255 zaokruzene. */
static int resample(const Src* s, int rw, int rh, float* dst) {
  Taps tx = { 0 }, ty = { 0 }; int ok = 0, j, i, k, slots; float* rows = NULL; int* tag = NULL;
  if (!taps_make(s->w, rw, &tx) || !taps_make(s->h, rh, &ty)) goto done;
  slots = ty.maxk + 1;
  rows = (float*)malloc(sizeof(float) * (size_t)slots * (size_t)rw * 3); tag = (int*)malloc(sizeof(int) * (size_t)slots);
  if (!rows || !tag) goto done;
  for (i = 0; i < slots; i++) tag[i] = -1;
  for (j = 0; j < rh; j++) {
    float* o = dst + (size_t)j * (size_t)rw * 3; const float* wy = ty.w + (size_t)j * (size_t)ty.maxk;
    memset(o, 0, sizeof(float) * (size_t)rw * 3);
    for (k = 0; k < ty.cnt[j]; k++) {
      int y = ty.start[j] + k, slot = y % slots; float* r = rows + (size_t)slot * (size_t)rw * 3;
      if (tag[slot] != y) {
        for (i = 0; i < rw; i++) {
          const float* wx = tx.w + (size_t)i * (size_t)tx.maxk; float acc[3] = { 0, 0, 0 }, p[3]; int q;
          for (q = 0; q < tx.cnt[i]; q++) { px(s, tx.start[i] + q, y, p); acc[0] += wx[q] * p[0]; acc[1] += wx[q] * p[1]; acc[2] += wx[q] * p[2]; }
          r[i * 3] = acc[0]; r[i * 3 + 1] = acc[1]; r[i * 3 + 2] = acc[2];
        }
        tag[slot] = y;
      }
      for (i = 0; i < rw * 3; i++) o[i] += wy[k] * r[i];
    }
    for (i = 0; i < rw * 3; i++) { float v = floorf(o[i] + 0.5f); o[i] = v < 0 ? 0 : v > 255 ? 255 : v; }
  }
  ok = 1;
done:
  taps_free(&tx); taps_free(&ty); free(rows); free(tag); return ok;
}

/* ---------- pokretanje modela ---------- */
static int infer(MadOcr* h, int which, float* data, int64_t H, int64_t W, OrtValue** out, float** o, int64_t* dims, size_t* nd) {
  int64_t shp[4]; OrtValue* iv = NULL; OrtTensorTypeAndShapeInfo* ti = NULL; const char* ins[1]; const char* outs[1]; OrtStatus* s;
  shp[0] = 1; shp[1] = 3; shp[2] = H; shp[3] = W; *out = NULL;
  if (atomic_load(&h->cancel)) return MADOCR_ERR_CANCELLED;
  if (ort_fail(h, h->g->CreateTensorWithDataAsOrtValue(h->mi, data, (size_t)(3 * H * W) * sizeof(float), shp, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &iv))) return MADOCR_ERR_RUNTIME;
  ins[0] = h->in_name[which]; outs[0] = h->out_name[which];
  s = h->g->Run(h->sess[which], h->ro, ins, (const OrtValue* const*)&iv, 1, outs, 1, out);
  h->g->ReleaseValue(iv);
  if (s) {
    ort_fail(h, s); if (*out) { h->g->ReleaseValue(*out); *out = NULL; }
    if (atomic_load(&h->cancel)) return MADOCR_ERR_CANCELLED;
    return strstr(h->err, "alloc") || strstr(h->err, "memory") ? MADOCR_ERR_MEMORY : MADOCR_ERR_RUNTIME;
  }
  if (ort_fail(h, h->g->GetTensorTypeAndShape(*out, &ti))) goto bad;
  if (ort_fail(h, h->g->GetDimensionsCount(ti, nd))) goto bad;
  if (*nd > 4) { snprintf(h->err, sizeof h->err, "neocekivan oblik izlaza modela"); goto bad; }
  if (ort_fail(h, h->g->GetDimensions(ti, dims, *nd))) goto bad;
  h->g->ReleaseTensorTypeAndShapeInfo(ti); ti = NULL;
  if (ort_fail(h, h->g->GetTensorMutableData(*out, (void**)o))) goto bad;
  return MADOCR_OK;
bad:
  if (ti) h->g->ReleaseTensorTypeAndShapeInfo(ti);
  h->g->ReleaseValue(*out); *out = NULL; return MADOCR_ERR_RUNTIME;
}

/* ---------- okviri teksta iz mape verovatnoce ---------- */
typedef struct { double cx, cy, ang, u0, u1, v0, v1; } Box;
static int find_boxes(const float* prob, int rw, int rh, double sx, double sy, Box** out_boxes, int* out_n) {
  size_t n = (size_t)rw * (size_t)rh, i; int32_t* lab = (int32_t*)calloc(n, sizeof(int32_t)); int32_t* stack = (int32_t*)malloc(n * sizeof(int32_t));
  Box* boxes = (Box*)malloc(sizeof(Box) * MAX_BOXES); int nb = 0, label = 0;
  if (!lab || !stack || !boxes) { free(lab); free(stack); free(boxes); return 0; }
  for (i = 0; i < n && nb < MAX_BOXES; i++) {
    size_t sp = 0, cnt = 0; double sum_p = 0, sum_x = 0, sum_y = 0; int x0, x1, y0, y1, x, y;
    if (!(prob[i] > DET_THRESH) || lab[i]) continue;
    label++; lab[i] = label; stack[sp++] = (int32_t)i;
    x0 = x1 = (int)(i % (size_t)rw); y0 = y1 = (int)(i / (size_t)rw);
    while (sp) {
      size_t p = (size_t)stack[--sp]; int pxx = (int)(p % (size_t)rw), pyy = (int)(p / (size_t)rw);
      cnt++; sum_p += prob[p]; sum_x += pxx; sum_y += pyy;
      if (pxx < x0) x0 = pxx;
      if (pxx > x1) x1 = pxx;
      if (pyy < y0) y0 = pyy;
      if (pyy > y1) y1 = pyy;
      if (pxx > 0 && prob[p - 1] > DET_THRESH && !lab[p - 1]) { lab[p - 1] = label; stack[sp++] = (int32_t)(p - 1); }
      if (pxx + 1 < rw && prob[p + 1] > DET_THRESH && !lab[p + 1]) { lab[p + 1] = label; stack[sp++] = (int32_t)(p + 1); }
      if (pyy > 0 && prob[p - (size_t)rw] > DET_THRESH && !lab[p - (size_t)rw]) { lab[p - (size_t)rw] = label; stack[sp++] = (int32_t)(p - (size_t)rw); }
      if (pyy + 1 < rh && prob[p + (size_t)rw] > DET_THRESH && !lab[p + (size_t)rw]) { lab[p + (size_t)rw] = label; stack[sp++] = (int32_t)(p + (size_t)rw); }
    }
    if (cnt < MIN_REGION) continue;
    if ((float)(sum_p / (double)cnt) < BOX_THRESH) continue;
    {
      double cx = sum_x / (double)cnt, cy = sum_y / (double)cnt, ang = 0, c, s, umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30, bw, bh, d; Box b;
      if (cnt > 30 && (x1 - x0) > 3 * (y1 - y0)) {
        double sxx = 0, syy = 0, sxy = 0;
        for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) if (lab[(size_t)y * (size_t)rw + (size_t)x] == label) { double dx = x - cx, dy = y - cy; sxx += dx * dx; syy += dy * dy; sxy += dx * dy; }
        ang = 0.5 * atan2(2 * sxy, sxx - syy);
        if (fabs(ang) > MAX_SKEW_RAD) ang = 0;
      }
      c = cos(ang); s = sin(ang);
      for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) if (lab[(size_t)y * (size_t)rw + (size_t)x] == label) {
        double u = (x - cx) * c + (y - cy) * s, v = -(x - cx) * s + (y - cy) * c;
        if (u < umin) umin = u;
        if (u > umax) umax = u;
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
      }
      bw = umax - umin + 1; bh = vmax - vmin + 1; d = bw * bh * UNCLIP / (2 * (bw + bh));
      b.u0 = umin - d; b.u1 = umax + 1 + d; b.v0 = vmin - d; b.v1 = vmax + 1 + d;
      if ((b.u1 - b.u0 < b.v1 - b.v0 ? b.u1 - b.u0 : b.v1 - b.v0) < MIN_BOX_SIDE) continue;
      b.cx = cx * sx; b.cy = cy * sy; b.ang = ang; b.u0 *= sx; b.u1 *= sx; b.v0 *= sy; b.v1 *= sy;
      boxes[nb++] = b;
    }
  }
  free(lab); free(stack); *out_boxes = boxes; *out_n = nb; return 1;
}

/* Isecanje okvira iz izvorne slike (pune velicine), ispravljeno za ugao; van slike belo. Izlaz RGB bajtovi. */
static void crop_box(const Src* s, const Box* b, int W, int H, uint8_t* dst) {
  double c = cos(b->ang), sn = sin(b->ang), m2 = b->cx + b->u0 * c - b->v0 * sn, m5 = b->cy + b->u0 * sn + b->v0 * c; int x, y, k;
  for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
    double xin = c * (x + 0.5) - sn * (y + 0.5) + m2, yin = sn * (x + 0.5) + c * (y + 0.5) + m5; uint8_t* o = dst + ((size_t)y * (size_t)W + (size_t)x) * 3;
    if (xin < 0 || xin >= s->w || yin < 0 || yin >= s->h) { o[0] = o[1] = o[2] = 255; continue; }
    {
      double fx = xin - 0.5, fy = yin - 0.5; int ix = (int)floor(fx), iy = (int)floor(fy); double dx = fx - ix, dy = fy - iy;
      int xa = ix < 0 ? 0 : ix, xb = ix + 1 >= s->w ? s->w - 1 : ix + 1, ya = iy < 0 ? 0 : iy, yb = iy + 1 >= s->h ? s->h - 1 : iy + 1; float p00[3], p01[3], p10[3], p11[3];
      if (xa >= s->w) xa = s->w - 1;
      if (ya >= s->h) ya = s->h - 1;
      px(s, xa, ya, p00); px(s, xb, ya, p01); px(s, xa, yb, p10); px(s, xb, yb, p11);
      for (k = 0; k < 3; k++) {
        double v = (p00[k] * (1 - dx) + p01[k] * dx) * (1 - dy) + (p10[k] * (1 - dx) + p11[k] * dx) * dy + 0.5;
        o[k] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
      }
    }
  }
}

/* ---------- tekst ---------- */
static uint32_t utf8_next(const char** p) {
  const unsigned char* s = (const unsigned char*)*p; uint32_t c = *s;
  if (c < 0x80) { *p += 1; return c; }
  if ((c & 0xE0) == 0xC0 && s[1]) { *p += 2; return ((c & 0x1F) << 6) | (s[1] & 0x3F); }
  if ((c & 0xF0) == 0xE0 && s[1] && s[2]) { *p += 3; return ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F); }
  if ((c & 0xF8) == 0xF0 && s[1] && s[2] && s[3]) { *p += 4; return ((c & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F); }
  *p += 1; return 0xFFFD;
}
static int is_cyr(uint32_t c) { return c >= 0x400 && c <= 0x4FF; }
static int is_letter(uint32_t c) {
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
  if (c == 0xAA || c == 0xB5 || c == 0xBA) return 1;
  if (c >= 0xC0 && c <= 0x24F) return c != 0xD7 && c != 0xF7;
  if (c >= 0x370 && c <= 0x3FF) return c != 0x37E && c != 0x387;
  if (is_cyr(c)) return c != 0x482;
  return 0;
}
/* ---------- spisak znakova: pismo i retka slova ---------- */
enum { CL_OTHER = 0, CL_LAT = 1, CL_CYR = 2, CL_FOREIGN = 3 };
/* Slova koja modeli retko vide u obuci pa ih potcenjuju (vidi core/README.md, "Retka slova"). */
static const uint32_t RARE_LAT[] = { 0x10C,0x10D,0x106,0x107,0x160,0x161,0x17D,0x17E,0x110,0x111, 0 };
static const uint32_t RARE_CYR[] = { 0x403,0x453,0x40C,0x45C,0x405,0x455,0x402,0x452,0x40B,0x45B,0x409,0x459,0x40A,0x45A,0x40F,0x45F, 0 };
static int in_list(const uint32_t* l, uint32_t c) { for (; *l; l++) if (*l == c) return 1; return 0; }
static DictInfo* dict_info(const char* const* dict, size_t K, int cyrillic_model) {
  DictInfo* d = (DictInfo*)calloc(K, sizeof(DictInfo)); size_t i;
  if (!d) return NULL;
  for (i = 1; i < K; i++) {
    const char* s = dict[i]; uint32_t c = utf8_next(&s);
    if (*s) { d[i].cp = 0; d[i].cls = CL_OTHER; continue; } /* vise znakova u jednom unosu: bez posebnih pravila */
    d[i].cp = c;
    d[i].cls = (uint8_t)(is_cyr(c) && is_letter(c) ? CL_CYR : (c >= 0x370 && c <= 0x3FF && is_letter(c)) ? CL_FOREIGN : (c < 0x250 && is_letter(c)) ? CL_LAT : CL_OTHER);
    d[i].rare = (uint8_t)in_list(cyrillic_model ? RARE_CYR : RARE_LAT, c);
  }
  return d;
}

/* ---------- citanje jednog reda ---------- */
#define FL_BOOST 1   /* retko slovo izabrano kalibracijom */
#define FL_SCRIPT 2  /* znak treceg pisma zamenjen kandidatom pisma reci */
typedef struct {
  char* text; float conf; int n, T;
  int* step; float* cc;          /* korak modela i pouzdanost i-tog znaka */
  uint32_t* cp;                  /* znak (kodna tacka) */
  uint32_t* acp; float* aq;      /* drugi kandidat na istom mestu i njegova verovatnoca (0 = nema) */
  uint8_t* fl;
} Reading;
static void reading_free(Reading* r) {
  free(r->text); free(r->step); free(r->cc); free(r->cp); free(r->acp); free(r->aq); free(r->fl);
  memset(r, 0, sizeof *r);
}
static size_t put_utf8(char* o, uint32_t c) {
  if (c < 0x80) { o[0] = (char)c; return 1; }
  if (c < 0x800) { o[0] = (char)(0xC0 | (c >> 6)); o[1] = (char)(0x80 | (c & 0x3F)); return 2; }
  if (c < 0x10000) { o[0] = (char)(0xE0 | (c >> 12)); o[1] = (char)(0x80 | ((c >> 6) & 0x3F)); o[2] = (char)(0x80 | (c & 0x3F)); return 3; }
  o[0] = (char)(0xF0 | (c >> 18)); o[1] = (char)(0x80 | ((c >> 12) & 0x3F)); o[2] = (char)(0x80 | ((c >> 6) & 0x3F)); o[3] = (char)(0x80 | (c & 0x3F)); return 4;
}
/* Slova koja izgledaju isto u oba pisma (A/А, e/е, P/Р ...). */
static const uint32_t TWIN_LAT[] = { 'A','B','C','E','H','K','M','O','P','T','X','a','c','e','o','p','x','y','J','j', 0 };
static const uint32_t TWIN_CYR[] = { 0x410,0x412,0x421,0x415,0x41D,0x41A,0x41C,0x41E,0x420,0x422,0x425,0x430,0x441,0x435,0x43E,0x440,0x445,0x443,0x408,0x458, 0 };
static uint32_t twin_to_cyr(uint32_t c) { int i; for (i = 0; TWIN_LAT[i]; i++) if (TWIN_LAT[i] == c) return TWIN_CYR[i]; return 0; }
static uint32_t twin_to_lat(uint32_t c) { int i; for (i = 0; TWIN_CYR[i]; i++) if (TWIN_CYR[i] == c) return TWIN_LAT[i]; return 0; }

/* CTC: najverovatniji znak po koraku, bez ponavljanja i praznog znaka; pouzdanost = prosek.
 * boost: kalibracija retkih slova - retko slovo pobedjuje ako mu je verovatnoca bar 1/RARE_OVER_CHAR verovatnoce
 * izabranog znaka (odnosno 1/RARE_OVER_BLANK praznog mesta). Izbor je uvek izmedju kandidata samog modela. */
static int decode(const float* p, size_t T, size_t K, const char* const* dict, const DictInfo* di, int boost, Reading* r) {
  size_t t, cap = T + 1, len = 0, tcap; int prev = 0, n = 0, i, a, b, w0; double sum = 0; int sum_n;
  int* idx = (int*)malloc(sizeof(int) * cap); uint32_t* fix_lat = (uint32_t*)calloc(cap, sizeof(uint32_t)); uint32_t* fix_cyr = (uint32_t*)calloc(cap, sizeof(uint32_t));
  float* fix_lat_q = (float*)calloc(cap, sizeof(float)); float* fix_cyr_q = (float*)calloc(cap, sizeof(float)); char* text = NULL;
  memset(r, 0, sizeof *r);
  r->step = (int*)malloc(sizeof(int) * cap); r->cc = (float*)malloc(sizeof(float) * cap); r->cp = (uint32_t*)malloc(sizeof(uint32_t) * cap);
  r->acp = (uint32_t*)calloc(cap, sizeof(uint32_t)); r->aq = (float*)calloc(cap, sizeof(float)); r->fl = (uint8_t*)calloc(cap, 1);
  if (!idx || !fix_lat || !fix_cyr || !fix_lat_q || !fix_cyr_q || !r->step || !r->cc || !r->cp || !r->acp || !r->aq || !r->fl) goto fail;
  for (t = 0; t < T; t++) {
    const float* q = p + t * K; size_t k, best = 0, first; int boosted = 0;
    for (k = 1; k < K; k++) if (q[k] > q[best]) best = k;
    first = best;
    if (boost) {
      size_t rb = 0;
      for (k = 1; k < K; k++) if (di[k].rare && (!rb || q[k] > q[rb])) rb = k;
      if (rb && rb != best && q[rb] * (best == 0 ? RARE_OVER_BLANK : RARE_OVER_CHAR) > q[best]) { best = rb; boosted = 1; }
    }
    if (best != 0 && (int)best != prev) {
      size_t second = 0;
      idx[n] = (int)best; r->step[n] = (int)t; r->cc[n] = q[best]; r->cp[n] = di[best].cp ? di[best].cp : 0xFFFD; sum += q[best];
      if (boosted) { r->fl[n] = FL_BOOST; if (first != 0) second = first; }
      if (!second) for (k = 1; k < K; k++) if (k != best && (!second || q[k] > q[second])) second = k;
      if (second && di[second].cp) { r->acp[n] = di[second].cp; r->aq[n] = q[second]; }
      if (di[best].cls == CL_FOREIGN) { /* najbolji latinicni i cirilicni kandidat na istom mestu */
        size_t bl = 0, bc = 0;
        for (k = 1; k < K; k++) { if (di[k].cls == CL_LAT && (!bl || q[k] > q[bl])) bl = k; if (di[k].cls == CL_CYR && (!bc || q[k] > q[bc])) bc = k; }
        if (bl) { fix_lat[n] = di[bl].cp; fix_lat_q[n] = q[bl]; }
        if (bc) { fix_cyr[n] = di[bc].cp; fix_cyr_q[n] = q[bc]; }
      }
      n++;
    }
    prev = (int)best;
  }
  sum_n = n;
  /* znak treceg pisma (npr. grcko omikron) usred reci nasih pisama: uzima se kandidat pisma te reci sa istog mesta,
     ako ga model vidi sa bar FOREIGN_MIN udela; inace znak ostaje kako je procitan */
  for (w0 = 0; w0 < n; ) {
    int w1 = w0, nl = 0, nc = 0, nf = 0;
    while (w1 < n && r->cp[w1] != ' ') { uint8_t c = di[idx[w1]].cls; if (c == CL_LAT) nl++; else if (c == CL_CYR) nc++; else if (c == CL_FOREIGN) nf++; w1++; }
    if (nf > 0 && nl + nc >= 2 * nf) {
      int want_cyr = nc > nl;
      for (i = w0; i < w1; i++) {
        uint32_t cand = 0; float cq = 0;
        if (di[idx[i]].cls != CL_FOREIGN) continue;
        if (want_cyr) { cand = fix_cyr[i]; cq = fix_cyr_q[i]; if (fix_lat[i] && twin_to_cyr(fix_lat[i]) && fix_lat_q[i] > cq) { cand = twin_to_cyr(fix_lat[i]); cq = fix_lat_q[i]; } }
        else { cand = fix_lat[i]; cq = fix_lat_q[i]; if (fix_cyr[i] && twin_to_lat(fix_cyr[i]) && fix_cyr_q[i] > cq) { cand = twin_to_lat(fix_cyr[i]); cq = fix_cyr_q[i]; } }
        if (cand && cq >= FOREIGN_MIN * r->cc[i]) { r->acp[i] = r->cp[i]; r->aq[i] = r->cc[i]; r->cp[i] = cand; r->cc[i] = cq; r->fl[i] |= FL_SCRIPT; idx[i] = -1; }
      }
    }
    w0 = w1 + 1;
  }
  /* bez razmaka na krajevima (nizovi ostaju poravnati sa znakovima) */
  a = 0; b = n;
  while (a < b && r->cp[a] == ' ') a++;
  while (b > a && r->cp[b - 1] == ' ') b--;
  tcap = (size_t)(b - a) * 8 + 1;
  for (i = a; i < b; i++) if (idx[i] >= 0) tcap += strlen(dict[idx[i]]);
  text = (char*)malloc(tcap);
  if (!text) goto fail;
  for (i = a; i < b; i++) {
    if (idx[i] >= 0) { size_t l = strlen(dict[idx[i]]); memcpy(text + len, dict[idx[i]], l); len += l; }
    else len += put_utf8(text + len, r->cp[i]);
  }
  text[len] = 0;
  if (a) {
    size_t keep = (size_t)(b - a);
    memmove(r->step, r->step + a, sizeof(int) * keep); memmove(r->cc, r->cc + a, sizeof(float) * keep); memmove(r->cp, r->cp + a, sizeof(uint32_t) * keep);
    memmove(r->acp, r->acp + a, sizeof(uint32_t) * keep); memmove(r->aq, r->aq + a, sizeof(float) * keep); memmove(r->fl, r->fl + a, keep);
  }
  r->text = text; r->n = b - a; r->T = (int)T; r->conf = sum_n ? (float)(sum / sum_n) : 0;
  free(idx); free(fix_lat); free(fix_cyr); free(fix_lat_q); free(fix_cyr_q);
  return 1;
fail:
  free(idx); free(fix_lat); free(fix_cyr); free(fix_lat_q); free(fix_cyr_q); free(text); reading_free(r); return 0;
}
static void count_cps(const uint32_t* cp, int n, int* letters, int* cyr) {
  int i; *letters = 0; *cyr = 0;
  for (i = 0; i < n; i++) { if (is_letter(cp[i])) (*letters)++; if (is_cyr(cp[i])) (*cyr)++; }
}

/* ---------- izlazni znakovi jednog mesta ---------- */
typedef struct { uint32_t cp; float q; uint32_t acp; float aq; uint8_t fl; } OC;
typedef struct { OC* v; int n, cap; } OCL;
static int ocl_push(OCL* l, uint32_t cp, float q, uint32_t acp, float aq, uint8_t fl) {
  if (l->n == l->cap) { int nc = l->cap ? l->cap * 2 : 64; OC* nv = (OC*)realloc(l->v, sizeof(OC) * (size_t)nc); if (!nv) return 0; l->v = nv; l->cap = nc; }
  l->v[l->n].cp = cp; l->v[l->n].q = q; l->v[l->n].acp = acp; l->v[l->n].aq = aq; l->v[l->n].fl = fl; l->n++; return 1;
}
static int ocl_from_reading(OCL* l, const Reading* r) {
  int i; for (i = 0; i < r->n; i++) if (!ocl_push(l, r->cp[i], r->cc[i], r->acp[i], r->aq[i], r->fl[i])) return 0;
  return 1;
}

/* ---------- mesovit red: spajanje dva citanja znak po znak ----------
 * Zapazanje iz proba: model ne zamenjuje slovo koje ne poznaje, nego ga izostavi. Latinicni model izostavlja
 * cirilicu, cirilicni izostavlja c, c, s, z, dj sa dijakritikom. Oba modela citaju isti red u istim koracima,
 * pa se znaci dva citanja mogu poravnati po koraku:
 *  - znak koji vide oba modela ostaje; znak koji vidi samo jedan uzima se ako je pouzdan;
 *  - gde vide razlicito (slicna slova dva pisma), odlucuje pismo cele reci: zbir pouzdanosti cirilicnih slova
 *    prema zbiru latinicnih; kod izjednacenog ishoda vazi pismo pouzdanijeg citanja celog reda.
 * Deo reda izmedju dva razmaka je "komad"; za svaki se pamti pismo i polozaj (koraci), da bi komadi drugog pisma
 * mogli da se procitaju ponovo, sami (vidi reread_segments). */
typedef struct { uint32_t cp; int t; float q; uint32_t acp; float aq; uint8_t fl; } Ch;
enum { TK_NONE = 0, TK_LAT = 1, TK_CYR = 2, TK_MIXED = 3 };
typedef struct { int o0, o1, t0, t1, kind, letters; } Tok;
#define ONLY_ONE_MIN 0.5f   /* znak koji vidi samo jedan model */
static int chars_of(const Reading* r, Ch* out, int max) {
  int i; if (r->n > max) return -1;
  for (i = 0; i < r->n; i++) { out[i].cp = r->cp[i]; out[i].t = r->step[i]; out[i].q = r->cc[i]; out[i].acp = r->acp[i]; out[i].aq = r->aq[i]; out[i].fl = r->fl[i]; }
  return r->n;
}
/* Dokazi pisma jedne reci [w0,w1): cirilicna slova bez latinicnog dvojnika prema latinicnim bez cirilicnog. */
static void word_evidence(const Ch** sl, const Ch** sc, const char* kind, int w0, int w1, double* ev_cyr, double* ev_lat, int* letters) {
  int k; *ev_cyr = *ev_lat = 0; *letters = 0;
  for (k = w0; k < w1; k++) {
    const Ch* l = sl[k]; const Ch* c = sc[k];
    if (kind[k]) continue;
    if ((l && is_letter(l->cp)) || (c && is_letter(c->cp))) (*letters)++;
    if (c && is_cyr(c->cp) && !twin_to_lat(c->cp)) *ev_cyr += c->q;
    if (l && is_letter(l->cp) && !twin_to_cyr(l->cp)) { *ev_lat += l->q; if (c && c->cp == l->cp) *ev_lat += c->q; }
    else if (!l && c && is_letter(c->cp) && !is_cyr(c->cp) && !twin_to_cyr(c->cp)) *ev_lat += c->q;
  }
}
/* Vraca 1 uspeh, 0 nema memorije, -1 citanja se ne mogu spojiti. out: znakovi; toks: komadi; line_cyr: pismo reda. */
static int merge_chars(const Reading* cyr, const Reading* lat, OCL* out, Tok** toks, int* n_toks, int* line_cyr_out) {
  enum { MAXC = 400 }; Ch* lc; Ch* cc; int nl, nc, i = 0, j = 0, ns = 0, k, w0, ret = 0; const Ch** sl; const Ch** sc; char* kind; double line_c = 0, line_l = 0;
  int line_cyr; Tok* tk = NULL; int nt = 0; Tok cur;
  *toks = NULL; *n_toks = 0;
  if (cyr->T != lat->T) return -1;
  lc = (Ch*)malloc(sizeof(Ch) * MAXC); cc = (Ch*)malloc(sizeof(Ch) * MAXC);
  sl = (const Ch**)calloc(MAXC * 2, sizeof(Ch*)); sc = (const Ch**)calloc(MAXC * 2, sizeof(Ch*)); kind = (char*)calloc(MAXC * 2 + 1, 1);
  tk = (Tok*)malloc(sizeof(Tok) * (MAXC * 2 + 1));
  if (!lc || !cc || !sl || !sc || !kind || !tk) goto done;
  nl = chars_of(lat, lc, MAXC); nc = chars_of(cyr, cc, MAXC);
  if (nl < 0 || nc < 0) { ret = -1; goto done; }
  /* poravnanje po koraku (isti znak u dva citanja je najvise jedan korak razmaknut) */
  while (i < nl || j < nc) {
    if (i < nl && j < nc && abs(lc[i].t - cc[j].t) <= 1) {
      /* razliciti znaci na istom mestu, a sledeci znak jednog citanja jednak je ovom drugog: prvi je visak */
      if (lc[i].cp != cc[j].cp && i + 1 < nl && lc[i + 1].cp == cc[j].cp && abs(lc[i + 1].t - cc[j].t) <= 1) sl[ns] = &lc[i++];
      else if (lc[i].cp != cc[j].cp && j + 1 < nc && cc[j + 1].cp == lc[i].cp && abs(cc[j + 1].t - lc[i].t) <= 1) sc[ns] = &cc[j++];
      else { sl[ns] = &lc[i++]; sc[ns] = &cc[j++]; }
    }
    else if (j >= nc || (i < nl && lc[i].t < cc[j].t)) sl[ns] = &lc[i++];
    else sc[ns] = &cc[j++];
    ns++;
  }
  /* razmaci: granice reci. kind: 's' razmak, 'x' izostavljen razmak, 0 znak */
  for (k = 0; k < ns; k++) {
    const Ch* l = sl[k]; const Ch* c = sc[k]; int ls = l && l->cp == ' ', cs = c && c->cp == ' ';
    if (!ls && !cs) continue;
    if (ls && cs) kind[k] = 's';
    else if (ls && !c) kind[k] = l->q >= ONLY_ONE_MIN ? 's' : 'x';
    else if (cs && !l) kind[k] = c->q >= ONLY_ONE_MIN ? 's' : 'x';
    else if (ls) kind[k] = l->q > c->q ? 's' : 0;
    else kind[k] = c->q > l->q ? 's' : 0;
  }
  /* brojevi i znaci su granice reci isto kao razmaci ('p'): "ДЕН/L" su dve reci razlicitog pisma */
  for (k = 0; k < ns; k++) if (!kind[k] && !((sl[k] && is_letter(sl[k]->cp)) || (sc[k] && is_letter(sc[k]->cp)))) kind[k] = 'p';
  /* pismo reda: zbir dokaza svih reci; bez dokaza vazi pouzdanije citanje celog reda */
  for (w0 = 0; w0 <= ns; ) {
    int w1 = w0, letters; double ec, el;
    while (w1 < ns && !kind[w1]) w1++;
    word_evidence(sl, sc, kind, w0, w1, &ec, &el, &letters); line_c += ec; line_l += el; w0 = w1 + 1;
  }
  line_cyr = (line_c > 0 || line_l > 0) ? line_c > line_l : cyr->conf > lat->conf;
  *line_cyr_out = line_cyr;
  cur.o0 = out->n; cur.o1 = out->n; cur.t0 = -1; cur.t1 = -1; cur.kind = TK_NONE; cur.letters = 0;
  for (w0 = 0; w0 <= ns; ) {
    int w1 = w0, word_cyr, letters, emitted_letters = 0; double ec, el;
    while (w1 < ns && !kind[w1]) w1++;
    word_evidence(sl, sc, kind, w0, w1, &ec, &el, &letters);
    word_cyr = (ec > 0 || el > 0) ? ec > el : line_cyr; /* rec samo od slova-dvojnika prati pismo reda */
    for (k = w0; k <= w1 && k < ns; k++) {
      const Ch* l = sl[k]; const Ch* c = sc[k]; const Ch* src = NULL; uint32_t cp = 0; float q = 0; int t = l ? l->t : c ? c->t : -1;
      if (kind[k] == 'x') continue;
      if (kind[k] == 's') {
        if (cur.o1 > cur.o0) { tk[nt++] = cur; }
        if (!ocl_push(out, ' ', 1.0f, 0, 0, 0)) goto done;
        cur.o0 = out->n; cur.o1 = out->n; cur.t0 = -1; cur.t1 = -1; cur.kind = TK_NONE; cur.letters = 0;
        continue;
      }
      if (kind[k] == 'p') { /* brojevi i znaci: isti u oba pisma */
        const Ch* pick = l && c ? (l->q >= c->q ? l : c) : l ? l : c;
        if (pick && ((l && c) || pick->q >= ONLY_ONE_MIN)) { cp = pick->cp; q = pick->q; src = pick; }
      } else if (word_cyr) {
        /* cirilicno slovo bez latinicnog dvojnika latinicni model i ne moze da vidi: ne trazi se njegova potvrda */
        if (c) { if (l || c->q >= ONLY_ONE_MIN || (is_cyr(c->cp) && !twin_to_lat(c->cp))) { cp = c->cp; q = c->q; src = c; } }
        if (cp && twin_to_cyr(cp)) cp = twin_to_cyr(cp); /* rec ne ostaje mesana: dvojnik postaje cirilicno slovo */
      } else {
        if (l && c) {
          /* slovo sa dijakritikom poznaje samo latinicni model */
          if (is_cyr(c->cp) || l->cp >= 0x80 || l->q >= c->q) { cp = l->cp; q = l->q; src = l; } else { cp = c->cp; q = c->q; src = c; }
        }
        else if (l) { if (l->q >= ONLY_ONE_MIN || (l->cp >= 0x80 && is_letter(l->cp))) { cp = l->cp; q = l->q; src = l; } }
        else if (c) { if (is_cyr(c->cp)) { if (twin_to_lat(c->cp) && c->q >= ONLY_ONE_MIN) { cp = twin_to_lat(c->cp); q = c->q; src = c; } } else if (c->q >= ONLY_ONE_MIN) { cp = c->cp; q = c->q; src = c; } }
      }
      if (!cp) continue;
      /* drugi kandidat se prenosi samo ako je znak ostao onakav kakvim ga je model procitao */
      if (!ocl_push(out, cp, q, src && src->cp == cp ? src->acp : 0, src && src->cp == cp ? src->aq : 0, src && src->cp == cp ? src->fl : 0)) goto done;
      cur.o1 = out->n; if (cur.t0 < 0 || t < cur.t0) cur.t0 = t; if (t > cur.t1) cur.t1 = t;
      if (is_letter(cp)) { emitted_letters++; cur.letters++; }
    }
    if (letters > 0 || emitted_letters > 0) {
      int wk = (ec > 0 && el > 0) ? TK_MIXED : (ec > 0 || el > 0) ? (word_cyr ? TK_CYR : TK_LAT) : TK_NONE; /* rec od samih dvojnika ne odredjuje pismo komada */
      if (wk != TK_NONE) cur.kind = cur.kind == TK_NONE || cur.kind == wk ? wk : TK_MIXED;
    }
    w0 = w1 + 1;
  }
  if (cur.o1 > cur.o0) tk[nt++] = cur;
  *toks = tk; *n_toks = nt; tk = NULL; ret = 1;
done:
  free(lc); free(cc); free((void*)sl); free((void*)sc); free(kind); free(tk);
  return ret;
}

/* Slova-dvojnici u reci prate pismo te reci: rec sa cirilicnim slovima (bez latinicnih koja nemaju dvojnika) dobija
 * cirilicne dvojnike i obrnuto; rec od samih dvojnika prati `prefer_cyr`. Menja se samo pismo vizuelno istog slova. */
static void normalize_twins(OC* v, int n, int prefer_cyr) {
  int w0 = 0, i;
  while (w0 < n) {
    int w1 = w0, ec = 0, el = 0, to_cyr;
    while (w1 < n && is_letter(v[w1].cp)) { uint32_t c = v[w1].cp; if (is_cyr(c)) { if (!twin_to_lat(c)) ec++; } else if (!twin_to_cyr(c)) el++; w1++; }
    if (w1 > w0 && !(ec > 0 && el > 0)) {
      to_cyr = ec > 0 ? 1 : el > 0 ? 0 : prefer_cyr;
      for (i = w0; i < w1; i++) { uint32_t t = to_cyr ? twin_to_cyr(v[i].cp) : twin_to_lat(v[i].cp); if (t) v[i].cp = t; }
    }
    w0 = w1 > w0 ? w1 : w0 + 1;
  }
}

/* Ulaz modela za citanje iz dela reda [x0,x1) (rec_buf: RGB 0..255, visina REC_H, sirina rwid). Preuzak deo se dopunjava
 * ponavljanjem poslednje kolone. Za ceo red daje isto sto i ranija priprema. */
static void rec_prepare(const float* rec_buf, int rwid, int x0, int x1, float* rec_in, int* out_w) {
  int w = x1 - x0, W = w < REC_MIN_W ? REC_MIN_W : w, c, y, x; size_t n = (size_t)W * REC_H;
  for (c = 0; c < 3; c++) for (y = 0; y < REC_H; y++) for (x = 0; x < W; x++) {
    int sx = x0 + (x < w ? x : w - 1);
    rec_in[(size_t)c * n + (size_t)y * (size_t)W + (size_t)x] = (rec_buf[((size_t)y * (size_t)rwid + (size_t)sx) * 3 + (size_t)(2 - c)] / 255.0f - 0.5f) / 0.5f;
  }
  *out_w = W;
}
static int read_line(MadOcr* h, int which, float* in, int rw, int boost, Reading* r) {
  OrtValue* ov = NULL; float* o = NULL; int64_t d[4] = { 0 }; size_t nd = 0; int code, ok;
  size_t K = which == 1 ? MADOCR_DICT_LATIN_N : MADOCR_DICT_CYRILLIC_N;
  memset(r, 0, sizeof *r);
  code = infer(h, which, in, REC_H, rw, &ov, &o, d, &nd);
  if (code != MADOCR_OK) return code;
  if (nd != 3 || d[1] <= 0 || (size_t)d[2] != K) { h->g->ReleaseValue(ov); snprintf(h->err, sizeof h->err, "model za citanje i spisak znakova se ne slazu"); return MADOCR_ERR_RUNTIME; }
  ok = decode(o, (size_t)d[1], K, which == 1 ? MADOCR_DICT_LATIN : MADOCR_DICT_CYRILLIC, h->di[which], boost, r);
  h->g->ReleaseValue(ov);
  if (!ok) { snprintf(h->err, sizeof h->err, "nema memorije"); return MADOCR_ERR_MEMORY; }
  return MADOCR_OK;
}
static int check_stop(MadOcr* h, double deadline) {
  if (atomic_load(&h->cancel)) return MADOCR_ERR_CANCELLED;
  if (deadline > 0 && now_ms() > deadline) { snprintf(h->err, sizeof h->err, "isteklo vreme obrade"); return MADOCR_ERR_TIMEOUT; }
  return MADOCR_OK;
}

/* ---------- ponovno citanje komada drugog pisma ----------
 * Model koji cita red pretezno drugog pisma gubi slova (npr. latinicno "Nenad Ć." usred cirilicnog reda). Komadi reda
 * koji nisu pisma reda citaju se zato jos jednom, iseceni i sami, modelom svog pisma; komad sa dokazima oba pisma cita
 * se sa oba modela. Novo citanje se prihvata samo ako je pouzdano i nema manje slova od spojenog; inace ostaje spojeno. */
typedef struct { MadOcr* h; const float* rec_buf; float* seg_in; int rwid, T, boost; double deadline; int rereads; } Rr;
static int reread_one(Rr* x, int which, int x0, int x1, Reading* r) {
  int w; rec_prepare(x->rec_buf, x->rwid, x0, x1, x->seg_in, &w); x->rereads++;
  return read_line(x->h, which, x->seg_in, w, x->boost, r);
}
static int reread_segments(Rr* x, int line_cyr, const Tok* tk, int nt, const OCL* in, OCL* out) {
  int i = 0, pos = 0, k, other = line_cyr ? TK_LAT : TK_CYR, code;
  while (i < nt) {
    int a = i, b = i, both = 0, has = 0, x0, x1, merged_letters = 0, accepted = 0; double qs = 0; int qn = 0;
    if (tk[i].kind == TK_MIXED) both = 1;
    else if (tk[i].kind == other || tk[i].kind == TK_NONE) {
      while (b < nt && (tk[b].kind == other || tk[b].kind == TK_NONE)) { if (tk[b].kind == other) has = 1; b++; }
      b--;
      if (!has) { i = b + 1; continue; }
    } else { i++; continue; }
    i = b + 1;
    if (!both && a == 0 && b == nt - 1) continue;   /* ceo red: to citanje vec postoji */
    if (x->rereads >= MAX_REREADS) continue;
    /* granice komada: sredina razmaka prema susednim komadima */
    x0 = a == 0 ? 0 : (int)(((tk[a - 1].t1 + tk[a].t0) / 2.0 + 0.5) * x->rwid / x->T);
    x1 = b == nt - 1 ? x->rwid : (int)(((tk[b].t1 + tk[b + 1].t0) / 2.0 + 0.5) * x->rwid / x->T + 0.5);
    if (x0 < 0) x0 = 0;
    if (x1 > x->rwid) x1 = x->rwid;
    if (x1 - x0 < 12) continue;
    for (k = a; k <= b; k++) merged_letters += tk[k].letters;
    for (k = tk[a].o0; k < tk[b].o1; k++) if (in->v[k].cp != ' ') { qs += in->v[k].q; qn++; }
    if ((code = check_stop(x->h, x->deadline)) != MADOCR_OK) return code;
    {
      Reading r1, r2; const Reading* pick = NULL; int pick_cyr = 0, l1 = 0, c1 = 0, l2 = 0, c2 = 0;
      memset(&r1, 0, sizeof r1); memset(&r2, 0, sizeof r2);
      if (both) {
        if ((code = reread_one(x, 1, x0, x1, &r1)) != MADOCR_OK) return code;
        if ((code = reread_one(x, 2, x0, x1, &r2)) != MADOCR_OK) { reading_free(&r1); return code; }
        count_cps(r1.cp, r1.n, &l1, &c1); count_cps(r2.cp, r2.n, &l2, &c2);
        if (c2 > 0 && (l1 == 0 || r2.conf > r1.conf)) { pick = &r2; pick_cyr = 1; } else pick = &r1;
        if (!(pick->n > 0 && pick->conf >= REREAD_MIN_CONF && (qn == 0 || pick->conf > (float)(qs / qn)) && (pick_cyr ? l2 : l1) >= merged_letters)) pick = NULL;
      } else {
        if ((code = reread_one(x, other == TK_LAT ? 1 : 2, x0, x1, &r1)) != MADOCR_OK) return code;
        count_cps(r1.cp, r1.n, &l1, &c1); pick_cyr = other == TK_CYR;
        if (r1.n > 0 && r1.conf >= REREAD_MIN_CONF && l1 >= merged_letters && (pick_cyr ? c1 > 0 : c1 == 0)) pick = &r1;
      }
      if (pick) {
        int start;
        for (k = pos; k < tk[a].o0; k++) if (!ocl_push(out, in->v[k].cp, in->v[k].q, in->v[k].acp, in->v[k].aq, in->v[k].fl)) { reading_free(&r1); reading_free(&r2); return MADOCR_ERR_MEMORY; }
        start = out->n;
        if (!ocl_from_reading(out, pick)) { reading_free(&r1); reading_free(&r2); return MADOCR_ERR_MEMORY; }
        normalize_twins(out->v + start, out->n - start, pick_cyr);
        pos = tk[b].o1; accepted = 1;
      }
      reading_free(&r1); reading_free(&r2);
    }
    (void)accepted;
  }
  for (k = pos; k < in->n; k++) if (!ocl_push(out, in->v[k].cp, in->v[k].q, in->v[k].acp, in->v[k].aq, in->v[k].fl)) return MADOCR_ERR_MEMORY;
  return MADOCR_OK;
}

/* ---------- rezultat ---------- */
void madocr_result_free(MadOcrResult* r) {
  int i; if (!r) return;
  for (i = 0; i < r->count; i++) { free(r->items[i].text); free(r->items[i].alt); free(r->items[i].unc); }
  free(r->items); free(r);
}
static int cmp_float(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
static int cmp_item_y(const void* a, const void* b) {
  const MadOcrItem* x = (const MadOcrItem*)a; const MadOcrItem* y = (const MadOcrItem*)b; float cx = x->y + x->h / 2, cy = y->y + y->h / 2;
  if (cx != cy) return cx < cy ? -1 : 1;
  return x->x < y->x ? -1 : x->x > y->x;
}
static int cmp_item_row(const void* a, const void* b) {
  const MadOcrItem* x = (const MadOcrItem*)a; const MadOcrItem* y = (const MadOcrItem*)b;
  if (x->row != y->row) return x->row < y->row ? -1 : 1;
  if (x->x != y->x) return x->x < y->x ? -1 : 1;
  return x->y < y->y ? -1 : x->y > y->y;
}
static void item_clear(MadOcrItem* it) { free(it->text); free(it->alt); free(it->unc); it->text = NULL; it->alt = NULL; it->unc = NULL; it->unc_count = 0; }
/* Isto mesto procitano dva puta: ostaje pouzdanije citanje. */
static int dedupe(MadOcrItem* it, int n) {
  int i, j, removed = 0;
  for (i = 0; i < n; i++) for (j = 0; j < n; j++) {
    float ix, iy, inter, small;
    if (i == j || !it[i].text || !it[j].text) continue;
    ix = fminf(it[i].x + it[i].w, it[j].x + it[j].w) - fmaxf(it[i].x, it[j].x);
    iy = fminf(it[i].y + it[i].h, it[j].y + it[j].h) - fmaxf(it[i].y, it[j].y);
    if (ix <= 0 || iy <= 0) continue;
    inter = ix * iy; small = fminf(it[i].w * it[i].h, it[j].w * it[j].h);
    if (small <= 0 || inter < 0.8f * small) continue;
    if (it[i].conf < it[j].conf || (it[i].conf == it[j].conf && i > j)) { item_clear(&it[i]); removed++; break; }
  }
  if (removed) { for (i = 0, j = 0; i < n; i++) if (it[i].text) it[j++] = it[i]; }
  return removed;
}
/* Redosled citanja: redovi odozgo nadole (po sredini visine), u redu sleva nadesno. */
static void order_items(MadOcrItem* it, int n) {
  float* hs; float med, row_y = 0; int i, row = -1;
  if (n <= 0) return;
  hs = (float*)malloc(sizeof(float) * (size_t)n);
  if (!hs) { for (i = 0; i < n; i++) it[i].row = i; return; }
  for (i = 0; i < n; i++) hs[i] = it[i].h;
  qsort(hs, (size_t)n, sizeof(float), cmp_float); med = hs[n / 2]; free(hs);
  qsort(it, (size_t)n, sizeof(MadOcrItem), cmp_item_y);
  for (i = 0; i < n; i++) {
    float cy = it[i].y + it[i].h / 2;
    if (row < 0 || cy - row_y > 0.6f * med) { row++; row_y = cy; }
    it[i].row = row;
  }
  qsort(it, (size_t)n, sizeof(MadOcrItem), cmp_item_row);
}

/* ---------- detekcija ---------- */
/* Slika (pogled) -> smanjenje -> model detekcije -> okviri. band > 0: model se pokrece po vodoravnim trakama te visine
 * (sa preklapanjem), pa najveca potrosnja memorije zavisi od visine trake, a ne od cele slike. */
static int detect(MadOcr* h, const Src* v, int max_side, int band, Box** boxes, int* nb, int* prw, int* prh, int* bands) {
  static const float mean[3] = { 0.485f, 0.456f, 0.406f }, sd[3] = { 0.229f, 0.224f, 0.225f };
  double k; int rw, rh, code = MADOCR_OK, c, ok; float* buf = NULL; float* det_in = NULL; float* prob = NULL; float* bandbuf = NULL; size_t n, p;
  *boxes = NULL; *nb = 0; *bands = 1;
  k = (double)max_side / (double)(v->w > v->h ? v->w : v->h); if (k > 1.0) k = 1.0;
  rw = (int)lrint(v->w * k / 32.0) * 32; if (rw < 32) rw = 32;
  rh = (int)lrint(v->h * k / 32.0) * 32; if (rh < 32) rh = 32;
  *prw = rw; *prh = rh; n = (size_t)rw * (size_t)rh;
  buf = (float*)malloc(sizeof(float) * n * 3); det_in = (float*)malloc(sizeof(float) * n * 3);
  if (!buf || !det_in || !resample(v, rw, rh, buf)) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
  for (c = 0; c < 3; c++) for (p = 0; p < n; p++) det_in[(size_t)c * n + p] = (buf[p * 3 + (size_t)(2 - c)] / 255.0f - mean[c]) / sd[c]; /* redosled B,G,R */
  free(buf); buf = NULL;
  if (band > 0 && rh > band + DET_BAND_OVERLAP) {
    int y0 = 0, filled = 0, nbands = 0; size_t bn = (size_t)rw * (size_t)band;
    prob = (float*)malloc(sizeof(float) * n); bandbuf = (float*)malloc(sizeof(float) * bn * 3);
    if (!prob || !bandbuf) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
    for (;;) {
      OrtValue* ov = NULL; float* o = NULL; int64_t d[4] = { 0 }; size_t nd = 0; int last, keep_end;
      if (y0 + band > rh) y0 = rh - band;
      last = y0 + band >= rh; keep_end = last ? rh : y0 + band - DET_BAND_OVERLAP / 2;
      for (c = 0; c < 3; c++) memcpy(bandbuf + (size_t)c * bn, det_in + (size_t)c * n + (size_t)y0 * (size_t)rw, sizeof(float) * bn);
      code = infer(h, 0, bandbuf, band, rw, &ov, &o, d, &nd);
      if (code != MADOCR_OK) goto done;
      if (nd != 4 || d[2] != band || d[3] != rw) { h->g->ReleaseValue(ov); snprintf(h->err, sizeof h->err, "neocekivan izlaz detekcije"); code = MADOCR_ERR_RUNTIME; goto done; }
      memcpy(prob + (size_t)filled * (size_t)rw, o + (size_t)(filled - y0) * (size_t)rw, sizeof(float) * (size_t)(keep_end - filled) * (size_t)rw);
      h->g->ReleaseValue(ov); filled = keep_end; nbands++;
      if (last) break;
      y0 += band - DET_BAND_OVERLAP;
    }
    free(det_in); det_in = NULL; free(bandbuf); bandbuf = NULL; *bands = nbands;
    ok = find_boxes(prob, rw, rh, (double)v->w / rw, (double)v->h / rh, boxes, nb);
  } else {
    OrtValue* ov = NULL; float* o = NULL; int64_t d[4] = { 0 }; size_t nd = 0;
    code = infer(h, 0, det_in, rh, rw, &ov, &o, d, &nd);
    free(det_in); det_in = NULL;
    if (code != MADOCR_OK) goto done;
    if (nd != 4 || d[2] != rh || d[3] != rw) { h->g->ReleaseValue(ov); snprintf(h->err, sizeof h->err, "neocekivan izlaz detekcije"); code = MADOCR_ERR_RUNTIME; goto done; }
    ok = find_boxes(o, rw, rh, (double)v->w / rw, (double)v->h / rh, boxes, nb);
    h->g->ReleaseValue(ov);
  }
  if (!ok) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; }
done:
  free(buf); free(det_in); free(prob); free(bandbuf);
  return code;
}

/* Isecanje okvira i svodjenje na visinu modela za citanje. Vraca 1 spremno, 0 okvir se preskace, -1 nema memorije. */
static int prep_box(const Src* v, const Box* b, uint8_t** crop, size_t* crop_cap, float* rec_buf, int* rwid) {
  int W = (int)lrint(b->u1 - b->u0), H = (int)lrint(b->v1 - b->v0); Src cs; size_t need;
  if (W < 2) W = 2;
  if (H < 2) H = 2;
  if ((double)H > 1.5 * (double)W) return 0;
  if ((long long)W * (long long)H > MAX_CROP_PIXELS) return 0;
  need = (size_t)W * (size_t)H * 3;
  if (need > *crop_cap) { uint8_t* nc = (uint8_t*)realloc(*crop, need); if (!nc) return -1; *crop = nc; *crop_cap = need; }
  crop_box(v, b, W, H, *crop);
  *rwid = (int)ceil(48.0 * (double)W / (double)H); if (*rwid < REC_MIN_W) *rwid = REC_MIN_W; if (*rwid > REC_MAX_W) *rwid = REC_MAX_W;
  memset(&cs, 0, sizeof cs); cs.d = *crop; cs.w = W; cs.h = H; cs.bw = W; cs.bh = H; cs.stride = W * 3; cs.fmt = MADOCR_PIXEL_RGB;
  return resample(&cs, *rwid, REC_H, rec_buf) ? 1 : -1;
}

/* ---------- orijentacija ----------
 * Polozen racun (90/270): vecina nadjenih mesta je uspravna. Naopak racun (180): nekoliko redova se procita i u
 * obrnutom polozaju; ako je obrnuto citanje jasno pouzdanije, slika je naopako. Koriste se isti modeli. */
static float read_score(const Reading* r) { int i, k = 0; for (i = 0; i < r->n; i++) if (r->cp[i] != ' ') k++; return k >= 2 ? r->conf : 0; }
static int upside_down(MadOcr* h, const Src* v, const Box* boxes, int nb, uint8_t** crop, size_t* crop_cap, float* rec_buf, float* rec_in, double deadline, int boost, int* flip, float* s_norm, float* s_flip) {
  int cand[64], nc = 0, i, used = 0, code; double sn = 0, sf = 0;
  *flip = 0; *s_norm = 0; *s_flip = 0;
  for (i = 0; i < nb && nc < 64; i++) { double W = boxes[i].u1 - boxes[i].u0, H = boxes[i].v1 - boxes[i].v0; if (H > 0 && W / H >= 3.0 && W / H <= 20.0) cand[nc++] = i; }
  if (nc < 2) return MADOCR_OK;
  for (i = 0; i < ORIENT_SAMPLES; i++) {
    int bi = cand[(int)((i + 0.5) * nc / ORIENT_SAMPLES)], rwid, w, pass, r; float best[2] = { 0, 0 }; size_t n, p;
    if (i > 0 && bi == cand[(int)((i - 0.5) * nc / ORIENT_SAMPLES)]) continue;
    if ((code = check_stop(h, deadline)) != MADOCR_OK) return code;
    r = prep_box(v, &boxes[bi], crop, crop_cap, rec_buf, &rwid);
    if (r < 0) { snprintf(h->err, sizeof h->err, "nema memorije"); return MADOCR_ERR_MEMORY; }
    if (r == 0) continue;
    rec_prepare(rec_buf, rwid, 0, rwid, rec_in, &w); n = (size_t)w * REC_H;
    for (pass = 0; pass < 2; pass++) {
      int which;
      if (pass == 1) { int c; for (c = 0; c < 3; c++) { float* pl = rec_in + (size_t)c * n; for (p = 0; p < n / 2; p++) { float t = pl[p]; pl[p] = pl[n - 1 - p]; pl[n - 1 - p] = t; } } }
      for (which = 1; which <= 2; which++) {
        Reading rd; float s;
        if ((code = read_line(h, which, rec_in, w, boost, &rd)) != MADOCR_OK) return code;
        s = read_score(&rd); if (s > best[pass]) best[pass] = s;
        reading_free(&rd);
      }
    }
    sn += best[0]; sf += best[1]; used++;
  }
  *s_norm = (float)sn; *s_flip = (float)sf;
  if (used >= 2 && sf > sn + ORIENT_MARGIN * used) *flip = 1;
  return MADOCR_OK;
}

static char* dup_str(const char* s) { size_t n = strlen(s) + 1; char* d = (char*)malloc(n); if (d) memcpy(d, s, n); return d; }
/* Znakovi -> tekst (bez razmaka na krajevima i dvostrukih), pouzdanost i spisak nesigurnih znakova. */
static int finish_text(const OCL* l, char** text, float* conf, MadOcrUnc** unc, int* n_unc, int* n_cyr, int* n_letters) {
  char* t = (char*)malloc((size_t)l->n * 4 + 1); MadOcrUnc* u = (MadOcrUnc*)malloc(sizeof(MadOcrUnc) * MADOCR_MAX_UNC); size_t len = 0; int i, idx = 0, nu = 0, prev_space = 1, emitted = 0; double sum = 0;
  *text = NULL; *unc = NULL; *n_unc = 0; *n_cyr = 0; *n_letters = 0; *conf = 0;
  if (!t || !u) { free(t); free(u); return 0; }
  for (i = 0; i < l->n; i++) {
    const OC* c = &l->v[i];
    if (c->cp == ' ') { if (prev_space) continue; prev_space = 1; t[len++] = ' '; idx++; continue; }
    prev_space = 0; len += put_utf8(t + len, c->cp); sum += c->q; emitted++;
    if (is_cyr(c->cp)) (*n_cyr)++;
    if (is_letter(c->cp)) (*n_letters)++;
    if (nu < MADOCR_MAX_UNC && (c->fl || (c->acp && c->acp != ' ' && c->aq >= UNC_RATIO * c->q))) { u[nu].index = idx; u[nu].alt = c->acp; u[nu].p = c->q; u[nu].alt_p = c->aq; u[nu].flags = c->fl; nu++; }
    idx++;
  }
  while (len && t[len - 1] == ' ') len--;
  t[len] = 0; *text = t; *conf = emitted ? (float)(sum / emitted) : 0;
  if (nu) { *unc = u; *n_unc = nu; } else free(u);
  return 1;
}

int madocr_run(MadOcr* h, const MadOcrImage* image, const MadOcrOptions* options, MadOcrResult** out) {
  Src v; int max_side, timeout, scripts, band, orient, boost, reread, rw = 0, rh = 0, code = MADOCR_OK, nb = 0, i, n_items = 0, n_wide = 0, pass, tried90 = 0, tried180 = 0, bands = 1, rereads = 0;
  double t0, t1, deadline, skew = 0, cs, sn; float s_norm = 0, s_flip = 0;
  Box* boxes = NULL; MadOcrResult* res = NULL; MadOcrItem* items = NULL; uint8_t* crop = NULL; float* rec_buf = NULL; float* rec_in = NULL; float* seg_in = NULL; float* angs = NULL; size_t crop_cap = 0;
  if (out) *out = NULL;
  if (!h || !image || !out) return MADOCR_ERR_ARG;
  if (atomic_flag_test_and_set(&h->busy)) return MADOCR_ERR_BUSY;
  h->err[0] = 0; atomic_store(&h->cancel, 0); ort_drop(h->g, h->g->RunOptionsUnsetTerminate(h->ro));
  t0 = now_ms();
  max_side = options && options->max_side > 0 ? options->max_side : DEFAULT_MAX_SIDE;
  timeout = options ? options->timeout_ms : 0; scripts = options ? options->scripts : 0; deadline = timeout > 0 ? t0 + timeout : 0;
  band = options ? options->det_band : 0; orient = options ? options->orientation : 0; boost = !(options && options->rare_boost_off); reread = !(options && options->reread_off);
  if (!image->data || image->width < 16 || image->height < 16 || image->format < 0 || image->format > 3 || image->stride < image->width * bytes_per_pixel(image->format) || max_side < 32 || max_side > 4096 || scripts < 0 || scripts > 2 || orient < 0 || orient > 1 || band < 0 || (band > 0 && (band < 320 || band > 4096 || band % 32 != 0))) {
    snprintf(h->err, sizeof h->err, "neispravna slika ili podesavanje"); code = MADOCR_ERR_ARG; goto done;
  }
  if ((long long)image->width * (long long)image->height > MAX_PIXELS) { snprintf(h->err, sizeof h->err, "slika je prevelika"); code = MADOCR_ERR_MEMORY; goto done;
  }
  memset(&v, 0, sizeof v); v.d = image->data; v.bw = image->width; v.bh = image->height; v.w = v.bw; v.h = v.bh; v.stride = image->stride; v.fmt = image->format; v.rot = 0;
  rec_buf = (float*)malloc(sizeof(float) * REC_H * REC_MAX_W * 3); rec_in = (float*)malloc(sizeof(float) * REC_H * REC_MAX_W * 3); seg_in = (float*)malloc(sizeof(float) * REC_H * REC_MAX_W * 3);
  if (!rec_buf || !rec_in || !seg_in) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }

  /* 1) detekcija, uz proveru orijentacije (najvise tri prolaza: polozena slika, pa naopaka) */
  for (pass = 0; pass < 3; pass++) {
    free(boxes); boxes = NULL; nb = 0;
    if ((code = check_stop(h, deadline)) != MADOCR_OK) goto done;
    if ((code = detect(h, &v, max_side, band, &boxes, &nb, &rw, &rh, &bands)) != MADOCR_OK) goto done;
    if (orient == 0) {
      if (!tried90) {
        int nv = 0, nh = 0;
        tried90 = 1;
        for (i = 0; i < nb; i++) { double W = boxes[i].u1 - boxes[i].u0, H = boxes[i].v1 - boxes[i].v0; if (H > 1.5 * W) nv++; else if (W > 1.5 * H) nh++; }
        if (nv >= 3 && nv > 2 * nh) { v.rot = 1; v.w = v.bh; v.h = v.bw; continue; }
      }
      if (!tried180) {
        int flip = 0;
        tried180 = 1;
        if ((code = upside_down(h, &v, boxes, nb, &crop, &crop_cap, rec_buf, rec_in, deadline, boost, &flip, &s_norm, &s_flip)) != MADOCR_OK) goto done;
        if (flip) { v.rot = (v.rot + 2) & 3; continue; }
      }
    }
    break;
  }
  t1 = now_ms();
  res = (MadOcrResult*)calloc(1, sizeof *res); items = (MadOcrItem*)calloc((size_t)(nb > 0 ? nb : 1), sizeof(MadOcrItem)); angs = (float*)malloc(sizeof(float) * (size_t)(nb > 0 ? nb : 1));
  if (!res || !items || !angs) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
  res->boxes = nb; res->det_width = rw; res->det_height = rh; res->ms_det = t1 - t0; res->rotation = v.rot * 90; res->det_bands = bands; res->orient_normal = s_norm; res->orient_flipped = s_flip;

  /* nagib fotografije: tipican ugao sirokih redova */
  for (i = 0; i < nb; i++) if (boxes[i].u1 - boxes[i].u0 > 4 * (boxes[i].v1 - boxes[i].v0)) angs[n_wide++] = (float)boxes[i].ang;
  if (n_wide >= 5) { qsort(angs, (size_t)n_wide, sizeof(float), cmp_float); skew = angs[n_wide / 2]; }
  cs = cos(-skew); sn = sin(-skew); res->skew_deg = (float)(skew * 180.0 / 3.14159265358979323846);

  /* 2) citanje svakog okvira */
  for (i = 0; i < nb; i++) {
    const Box* b = &boxes[i]; int rwid = 0, w = 0, r, merged = 0, script, lat_letters = 0, lat_cyr = 0, cyr_letters = 0, cyr_cyr = 0, n_cyr = 0, n_letters = 0, n_unc = 0;
    Reading lat, cyr; const Reading* win; const Reading* other; char* text = NULL; char* alt = NULL; float conf = 0, alt_conf = 0; OCL ol = { 0 }; MadOcrUnc* unc = NULL;
    memset(&lat, 0, sizeof lat); memset(&cyr, 0, sizeof cyr);
    if ((code = check_stop(h, deadline)) != MADOCR_OK) goto done;
    r = prep_box(&v, b, &crop, &crop_cap, rec_buf, &rwid);
    if (r < 0) { snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
    if (r == 0) continue;
    rec_prepare(rec_buf, rwid, 0, rwid, rec_in, &w);
    if (scripts != 2) { code = read_line(h, 1, rec_in, w, boost, &lat); if (code != MADOCR_OK) goto done; }
    if (scripts != 1) {
      if ((code = check_stop(h, deadline)) != MADOCR_OK) { reading_free(&lat); goto done; }
      code = read_line(h, 2, rec_in, w, boost, &cyr); if (code != MADOCR_OK) { reading_free(&lat); goto done; }
    }
    /* izbor citanja: red bez cirilicnih slova ostaje latinicno citanje; red u kome cirilicni model vidi cirilicu
       spaja se znak po znak sa latinicnim citanjem, a komadi drugog pisma citaju se ponovo */
    if (scripts == 1) { win = &lat; other = NULL; script = MADOCR_SCRIPT_LATIN; }
    else if (scripts == 2) { win = &cyr; other = NULL; script = MADOCR_SCRIPT_CYRILLIC; }
    else {
      count_cps(lat.cp, lat.n, &lat_letters, &lat_cyr); count_cps(cyr.cp, cyr.n, &cyr_letters, &cyr_cyr);
      if (cyr_letters == 0 || cyr_cyr == 0) { win = &lat; other = &cyr; script = MADOCR_SCRIPT_LATIN; }
      else if (lat_letters == 0) { win = &cyr; other = &lat; script = MADOCR_SCRIPT_CYRILLIC; }
      else if (cyr.conf > lat.conf) { win = &cyr; other = &lat; script = MADOCR_SCRIPT_CYRILLIC; }
      else { win = &lat; other = &cyr; script = MADOCR_SCRIPT_LATIN; }
      if (cyr.n > 0 && cyr_cyr > 0 && lat.n > 0 && lat_letters > 0) {
        Tok* tk = NULL; int nt = 0, line_cyr = 1, mr; OCL m = { 0 };
        mr = merge_chars(&cyr, &lat, &m, &tk, &nt, &line_cyr);
        if (mr == 0) { free(m.v); reading_free(&lat); reading_free(&cyr); snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
        if (mr == 1 && m.n > 0) {
          if (reread && nt > 1) {
            Rr x; x.h = h; x.rec_buf = rec_buf; x.seg_in = seg_in; x.rwid = rwid; x.T = cyr.T; x.boost = boost; x.deadline = deadline; x.rereads = 0;
            code = reread_segments(&x, line_cyr, tk, nt, &m, &ol); rereads += x.rereads;
            if (code != MADOCR_OK) { free(tk); free(m.v); free(ol.v); reading_free(&lat); reading_free(&cyr); if (code == MADOCR_ERR_MEMORY) snprintf(h->err, sizeof h->err, "nema memorije"); goto done; }
            free(m.v);
          } else ol = m;
          merged = 1;
        } else free(m.v);
        free(tk);
      }
    }
    if (!merged) {
      if (!ocl_from_reading(&ol, win)) { free(ol.v); reading_free(&lat); reading_free(&cyr); snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
      if (scripts == 0) normalize_twins(ol.v, ol.n, win == &cyr);
    }
    if (!finish_text(&ol, &text, &conf, &unc, &n_unc, &n_cyr, &n_letters)) { free(ol.v); reading_free(&lat); reading_free(&cyr); snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
    free(ol.v);
    if (!merged) conf = win->conf;
    else { if (n_cyr == 0) { script = MADOCR_SCRIPT_LATIN; other = &cyr; } else { script = MADOCR_SCRIPT_CYRILLIC; other = &lat; } }
    if (!text[0] || conf < MIN_CONF) { free(text); free(unc); reading_free(&lat); reading_free(&cyr); continue; }
    if (other && other->text) { alt = dup_str(other->text); alt_conf = other->conf; } else alt = dup_str("");
    reading_free(&lat); reading_free(&cyr);
    if (!alt) { free(text); free(unc); snprintf(h->err, sizeof h->err, "nema memorije"); code = MADOCR_ERR_MEMORY; goto done; }
    if (script == MADOCR_SCRIPT_CYRILLIC) { if (n_cyr == 0) script = MADOCR_SCRIPT_LATIN; else if (n_cyr < n_letters) script = MADOCR_SCRIPT_MIXED; }
    {
      double hw = (b->u1 - b->u0) / 2, hh = (b->v1 - b->v0) / 2, mu = (b->u0 + b->u1) / 2, mv = (b->v0 + b->v1) / 2;
      double mx = b->cx + mu * cos(b->ang) - mv * sin(b->ang) - v.w / 2.0, my = b->cy + mu * sin(b->ang) + mv * cos(b->ang) - v.h / 2.0;
      double rx = mx * cs - my * sn + v.w / 2.0, ry = mx * sn + my * cs + v.h / 2.0; MadOcrItem* it = &items[n_items++];
      it->text = text; it->alt = alt; it->conf = conf; it->alt_conf = alt_conf; it->script = script; it->unc = unc; it->unc_count = n_unc;
      it->x = (float)((rx - hw) / v.w); it->y = (float)((ry - hh) / v.h); it->w = (float)(2 * hw / v.w); it->h = (float)(2 * hh / v.h);
    }
  }
  res->duplicates_removed = dedupe(items, n_items); n_items -= res->duplicates_removed;
  order_items(items, n_items);
  res->items = items; res->count = n_items; items = NULL; res->rereads = rereads;
  res->ms_rec = now_ms() - t1; res->ms_total = now_ms() - t0;
  *out = res; res = NULL;
done:
  if (items) { for (i = 0; i < n_items; i++) item_clear(&items[i]); free(items); }
  free(res); free(boxes); free(crop); free(rec_buf); free(rec_in); free(seg_in); free(angs);
  if (code == MADOCR_ERR_CANCELLED) snprintf(h->err, sizeof h->err, "obrada je otkazana");
  atomic_flag_clear(&h->busy);
  return code;
}

/* ---------- JSON ---------- */
typedef struct { char* p; size_t len, cap; int fail; } Str;
static void str_add(Str* s, const char* a, size_t n) {
  if (s->fail) return;
  if (s->len + n + 1 > s->cap) { size_t nc = (s->cap + n + 64) * 2; char* np = (char*)realloc(s->p, nc); if (!np) { s->fail = 1; return; } s->p = np; s->cap = nc; }
  memcpy(s->p + s->len, a, n); s->len += n; s->p[s->len] = 0;
}
static void str_z(Str* s, const char* a) { str_add(s, a, strlen(a)); }
static void str_json(Str* s, const char* t) {
  char tmp[8]; str_z(s, "\"");
  for (; *t; t++) {
    unsigned char c = (unsigned char)*t;
    if (c == '"' || c == '\\') { tmp[0] = '\\'; tmp[1] = (char)c; str_add(s, tmp, 2); }
    else if (c < 0x20) { snprintf(tmp, sizeof tmp, "\\u%04x", c); str_z(s, tmp); }
    else str_add(s, (const char*)&c, 1);
  }
  str_z(s, "\"");
}
char* madocr_result_json(const MadOcrResult* r) {
  static const char* const src[3] = { "latin", "cyrillic", "mixed" }; Str s = { 0 }; char num[200]; int i, k;
  if (!r) return NULL;
  str_z(&s, "{\"items\":[");
  for (i = 0; i < r->count; i++) {
    const MadOcrItem* it = &r->items[i];
    str_z(&s, i ? ",{\"text\":" : "{\"text\":"); str_json(&s, it->text);
    snprintf(num, sizeof num, ",\"x\":%.5f,\"y\":%.5f,\"w\":%.5f,\"h\":%.5f,\"c\":%.4f,\"src\":\"%s\",\"row\":%d,\"alt\":", it->x, it->y, it->w, it->h, it->conf, src[it->script], it->row);
    str_z(&s, num); str_json(&s, it->alt);
    snprintf(num, sizeof num, ",\"altc\":%.4f,\"u\":[", it->alt_conf); str_z(&s, num);
    for (k = 0; k < it->unc_count; k++) {
      char a[8]; const MadOcrUnc* u = &it->unc[k]; a[it->unc[k].alt ? put_utf8(a, u->alt) : 0] = 0;
      snprintf(num, sizeof num, "%s[%d,", k ? "," : "", u->index); str_z(&s, num); str_json(&s, a);
      snprintf(num, sizeof num, ",%.3f,%.3f,%d]", u->p, u->alt_p, u->flags); str_z(&s, num);
    }
    str_z(&s, "]}");
  }
  snprintf(num, sizeof num, "],\"boxes\":%d,\"duplicates\":%d,\"skew\":%.2f,\"rot\":%d,\"detWidth\":%d,\"detHeight\":%d,\"core\":\"%s\"}", r->boxes, r->duplicates_removed, r->skew_deg, r->rotation, r->det_width, r->det_height, MADOCR_VERSION);
  str_z(&s, num);
  if (s.fail) { free(s.p); return NULL; }
  return s.p;
}
