/* Probni program za zajednicko OCR jezgro (nije deo aplikacije). Cita samo fajlove sa diska; bez mreze.
 *   ocrcli version
 *   ocrcli run <det.ort> <latin.ort> <cyrillic.ort> <slika.madg> <izlaz.txt> [max_side] [niti] [pisma 0|1|2] [ime=vrednost ...]
 *        okreni=1|2|3 (probna slika se pre citanja okrene za 90/180/270 stepeni), traka=<visina>, orijentacija=1 (iskljucena),
 *        kalibracija=0, ponovno=0, vreme=<ms>
 *   ocrcli selftest <det.ort> <latin.ort> <cyrillic.ort> <slika.madg>
 *   ocrcli faulttest <det.ort> <latin.ort> <cyrillic.ort> <slika.madg>   (samo u probnoj gradnji -DMADOCR_FAULT_TEST)
 * Slika: "MADG" + sirina (u32 LE) + visina (u32 LE) + sivi bajtovi; "MADC" isto sa RGB bajtovima.
 * Izlaz.txt: jedan red po procitanom mestu "red<TAB>pismo<TAB>tekst" (za poredjenje izmedju platformi).
 * Izlazni kodovi: 0 uspeh, 1 greska. */
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "madocr.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

static double cpu_ms(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static void sleep_ms(int ms) { struct timespec t; t.tv_sec = ms / 1000; t.tv_nsec = (long)(ms % 1000) * 1000000L; nanosleep(&t, NULL); }
static double peak_mb(void) {
  struct rusage u; getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
  return (double)u.ru_maxrss / 1048576.0;
#else
  return (double)u.ru_maxrss / 1024.0;
#endif
}
static double current_mb(void) {
#ifdef __APPLE__
  task_vm_info_data_t info; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) == KERN_SUCCESS) return (double)info.phys_footprint / 1048576.0;
  return 0;
#else
  FILE* f = fopen("/proc/self/statm", "r"); long a = 0, b = 0; if (!f) return 0;
  if (fscanf(f, "%ld %ld", &a, &b) != 2) b = 0;
  fclose(f); return (double)b * 4096.0 / 1048576.0;
#endif
}
static void* read_file(const char* path, size_t* len) {
  FILE* f = fopen(path, "rb"); long sz; void* p;
  if (!f) { printf("ERROR=ne mogu da otvorim %s\n", path); return NULL; }
  fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
  p = malloc((size_t)sz + 1);
  if (!p || fread(p, 1, (size_t)sz, f) != (size_t)sz) { printf("ERROR=citanje %s\n", path); fclose(f); free(p); return NULL; }
  fclose(f); *len = (size_t)sz; return p;
}
static int load_image(const char* path, MadOcrImage* im, void** owner) {
  size_t len = 0; unsigned char* p = (unsigned char*)read_file(path, &len); unsigned w, h; int bpp;
  if (!p) return 0;
  if (len < 12 || (memcmp(p, "MADG", 4) != 0 && memcmp(p, "MADC", 4) != 0)) { printf("ERROR=nepoznat oblik slike %s\n", path); free(p); return 0; }
  bpp = p[3] == 'G' ? 1 : 3;
  w = p[4] | (p[5] << 8) | (p[6] << 16) | ((unsigned)p[7] << 24); h = p[8] | (p[9] << 8) | (p[10] << 16) | ((unsigned)p[11] << 24);
  if ((size_t)w * h * (size_t)bpp + 12 != len) { printf("ERROR=velicina slike %s se ne slaze\n", path); free(p); return 0; }
  im->data = p + 12; im->width = (int)w; im->height = (int)h; im->stride = (int)w * bpp; im->format = bpp == 1 ? MADOCR_PIXEL_GRAY : MADOCR_PIXEL_RGB;
  *owner = p; return 1;
}
/* Okretanje probne slike za k*90 stepeni u smeru kazaljke (kao da je telefon tako drzan). Vraca novi bafer. */
static int rotate_image(MadOcrImage* im, void** owner, int k) {
  int bpp = im->format == MADOCR_PIXEL_GRAY ? 1 : 3, W = im->width, H = im->height, nw = k == 2 ? W : H, nh = k == 2 ? H : W, x, y, c;
  unsigned char* out = (unsigned char*)malloc((size_t)nw * (size_t)nh * (size_t)bpp); const unsigned char* src = im->data;
  if (!out) return 0;
  for (y = 0; y < nh; y++) for (x = 0; x < nw; x++) {
    int sx = k == 1 ? y : k == 2 ? W - 1 - x : W - 1 - y, sy = k == 1 ? H - 1 - x : k == 2 ? H - 1 - y : x;
    for (c = 0; c < bpp; c++) out[((size_t)y * (size_t)nw + (size_t)x) * (size_t)bpp + (size_t)c] = src[(size_t)sy * (size_t)im->stride + (size_t)sx * (size_t)bpp + (size_t)c];
  }
  free(*owner); *owner = out; im->data = out; im->width = nw; im->height = nh; im->stride = nw * bpp;
  return 1;
}
typedef struct { void* d[3]; size_t n[3]; } Models;
static int load_models(char** a, Models* m, MadOcrModels* mm, int threads) {
  int i; for (i = 0; i < 3; i++) { m->d[i] = read_file(a[i], &m->n[i]); if (!m->d[i]) return 0; }
  mm->det = m->d[0]; mm->det_len = m->n[0]; mm->latin = m->d[1]; mm->latin_len = m->n[1]; mm->cyrillic = m->d[2]; mm->cyrillic_len = m->n[2]; mm->threads = threads;
  return 1;
}
static const char* const SRC[3] = { "latin", "cyrillic", "mixed" };

static int do_run(int argc, char** a) {
  Models m; MadOcrModels mm; MadOcr* h = NULL; MadOcrImage im; void* owner = NULL; MadOcrOptions opt; MadOcrResult* r = NULL; char err[512]; int code, i, unc = 0, turn = 0, pos = 0; double t0, t_load, c0; FILE* f; char* json;
  int threads = 0; double mem0 = current_mb();
  memset(&opt, 0, sizeof opt);
  for (i = 5; i < argc; i++) {
    const char* eq = strchr(a[i], '=');
    if (!eq) { int v = atoi(a[i]); if (pos == 0) opt.max_side = v; else if (pos == 1) threads = v; else if (pos == 2) opt.scripts = v; pos++; continue; }
    if (!strncmp(a[i], "okreni=", 7)) turn = atoi(eq + 1);
    else if (!strncmp(a[i], "traka=", 6)) opt.det_band = atoi(eq + 1);
    else if (!strncmp(a[i], "orijentacija=", 13)) opt.orientation = atoi(eq + 1);
    else if (!strncmp(a[i], "kalibracija=", 12)) opt.rare_boost_off = !atoi(eq + 1);
    else if (!strncmp(a[i], "ponovno=", 8)) opt.reread_off = !atoi(eq + 1);
    else if (!strncmp(a[i], "vreme=", 6)) opt.timeout_ms = atoi(eq + 1);
    else { printf("ERROR=nepoznato podesavanje %s\n", a[i]); return 1; }
  }
  if (!load_models(a, &m, &mm, threads) || !load_image(a[3], &im, &owner)) return 1;
  if (turn >= 1 && turn <= 3 && !rotate_image(&im, &owner, turn)) { printf("ERROR=nema memorije\n"); return 1; }
  t0 = now_ms(); code = madocr_create(&mm, &h, err, sizeof err); t_load = now_ms() - t0;
  if (code != MADOCR_OK) { printf("ERROR=%s: %s\n", madocr_error_name(code), err); return 1; }
  printf("IMAGE=%dx%d\nLOAD_MS=%.1f\nMEM_START_MB=%.1f\nMEM_LOADED_MB=%.1f\n", im.width, im.height, t_load, mem0, current_mb());
  c0 = cpu_ms(); code = madocr_run(h, &im, &opt, &r);
  if (code != MADOCR_OK) { printf("ERROR=%s: %s\n", madocr_error_name(code), madocr_last_error(h)); return 1; }
  for (i = 0; i < r->count; i++) unc += r->items[i].unc_count;
  /* CPU_MS: vreme procesora svih niti; ako je MS_TOTAL mnogo vece od CPU_MS / broj niti, proces je cekao (opterecen racunar) */
  printf("ITEMS=%d\nBOXES=%d\nDUPLICATES_REMOVED=%d\nSKEW_DEG=%.2f\nROTATION=%d\nORIENT_SCORE=%.2f/%.2f\nDET_SIZE=%dx%d\nDET_BANDS=%d\nREREADS=%d\nUNCERTAIN=%d\nMS_DET=%.1f\nMS_REC=%.1f\nMS_TOTAL=%.1f\nCPU_MS=%.1f\nMEM_AFTER_RUN_MB=%.1f\nPEAK_MB=%.1f\n",
         r->count, r->boxes, r->duplicates_removed, r->skew_deg, r->rotation, r->orient_normal, r->orient_flipped, r->det_width, r->det_height, r->det_bands, r->rereads, unc, r->ms_det, r->ms_rec, r->ms_total, cpu_ms() - c0, current_mb(), peak_mb());
  f = fopen(a[4], "wb");
  if (!f) { printf("ERROR=ne mogu da upisem %s\n", a[4]); return 1; }
  for (i = 0; i < r->count; i++) {
    fprintf(f, "%d\t%s\t%s\n", r->items[i].row, SRC[r->items[i].script], r->items[i].text);
    printf("ITEM\t%d\t%.3f\t%s\t%s\t|%s|%.3f\n", r->items[i].row, r->items[i].conf, SRC[r->items[i].script], r->items[i].text, r->items[i].alt, r->items[i].alt_conf);
  }
  fclose(f);
  json = madocr_result_json(r);
  if (!json) { printf("ERROR=JSON\n"); return 1; }
  printf("JSON=%s\n", json); madocr_free(json);
  madocr_result_free(r); madocr_destroy(h); free(owner);
  for (i = 0; i < 3; i++) free(m.d[i]);
  printf("MEM_RELEASED_MB=%.1f\nRUN=OK\n", current_mb());
  return 0;
}

typedef struct { MadOcr* h; const MadOcrImage* im; int delay_ms; int busy_code; } Bg;
static void* bg_thread(void* arg) {
  Bg* b = (Bg*)arg; MadOcrResult* r = NULL; MadOcrOptions opt = { 0 };
  sleep_ms(b->delay_ms);
  b->busy_code = madocr_run(b->h, b->im, &opt, &r); /* druga obrada dok prva traje: mora biti odbijena */
  if (r) madocr_result_free(r);
  madocr_cancel(b->h);
  return NULL;
}
static int fails = 0;
static void check(const char* name, int ok, const char* detail) { printf("SELFTEST_%s=%s%s%s\n", name, ok ? "OK" : "NEUSPEH", detail ? " " : "", detail ? detail : ""); if (!ok) fails++; }

static int do_selftest(char** a) {
  Models m; MadOcrModels mm, bad; MadOcr* h = NULL; MadOcr* h2 = NULL; MadOcrImage im, tiny, huge; void* owner = NULL; MadOcrOptions opt = { 0 }; MadOcrResult* r = NULL; char err[512], hex[65], msg[256];
  int code, i, base_items; char* base_json; unsigned char* copy; double mem_after2 = 0, mem_after6 = 0; pthread_t th; Bg bg; static unsigned char small[64];
  if (!load_models(a, &m, &mm, 0) || !load_image(a[3], &im, &owner)) return 1;

  madocr_sha256_hex("abc", 3, hex);
  check("SHA256_POZNATA_VREDNOST", strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0, NULL);
  for (i = 0; i < 3; i++) { madocr_sha256_hex(m.d[i], m.n[i], hex); snprintf(msg, sizeof msg, "%s", hex); check(i == 0 ? "MODEL_DET_SHA256" : i == 1 ? "MODEL_LATIN_SHA256" : "MODEL_CYRILLIC_SHA256", strcmp(hex, madocr_expected_sha256(i)) == 0, msg); }

  /* izmenjen model mora biti odbijen pre ucitavanja */
  copy = (unsigned char*)malloc(m.n[1]); memcpy(copy, m.d[1], m.n[1]); copy[m.n[1] / 2] ^= 1;
  bad = mm; bad.latin = copy;
  code = madocr_create(&bad, &h2, err, sizeof err);
  check("IZMENJEN_MODEL_ODBIJEN", code == MADOCR_ERR_MODEL_HASH && h2 == NULL, madocr_error_name(code)); free(copy);
  bad = mm; bad.det = NULL;
  code = madocr_create(&bad, &h2, err, sizeof err);
  check("MODEL_NEDOSTAJE", code == MADOCR_ERR_ARG && h2 == NULL, madocr_error_name(code));
  code = madocr_create(NULL, &h2, err, sizeof err);
  check("BEZ_ARGUMENATA", code == MADOCR_ERR_ARG, madocr_error_name(code));

  code = madocr_create(&mm, &h, err, sizeof err);
  check("UCITAVANJE", code == MADOCR_OK, code == MADOCR_OK ? madocr_runtime_version() : err);
  if (code != MADOCR_OK) return 1;

  tiny.data = small; tiny.width = 8; tiny.height = 8; tiny.stride = 8; tiny.format = MADOCR_PIXEL_GRAY;
  code = madocr_run(h, &tiny, &opt, &r); check("PREMALA_SLIKA", code == MADOCR_ERR_ARG && r == NULL, madocr_error_name(code));
  huge = tiny; huge.width = 9000; huge.height = 9000; huge.stride = 9000; /* odbija se pre citanja ijednog bajta */
  code = madocr_run(h, &huge, &opt, &r); check("PREVELIKA_SLIKA", code == MADOCR_ERR_MEMORY && r == NULL, madocr_error_name(code));
  huge = im; huge.stride = im.width - 1;
  code = madocr_run(h, &huge, &opt, &r); check("NEISPRAVAN_KORAK_REDA", code == MADOCR_ERR_ARG && r == NULL, madocr_error_name(code));
  code = madocr_run(h, NULL, &opt, &r); check("BEZ_SLIKE", code == MADOCR_ERR_ARG, madocr_error_name(code));

  code = madocr_run(h, &im, &opt, &r);
  check("OBRADA", code == MADOCR_OK && r && r->count > 0, code == MADOCR_OK ? NULL : madocr_last_error(h));
  if (code != MADOCR_OK) return 1;
  base_items = r->count; base_json = madocr_result_json(r); madocr_result_free(r); r = NULL;

  opt.timeout_ms = 1;
  code = madocr_run(h, &im, &opt, &r); check("ISTEK_VREMENA", code == MADOCR_ERR_TIMEOUT && r == NULL, madocr_error_name(code));
  opt.timeout_ms = 0;

  /* druga nit: pokusaj istovremene obrade (mora BUSY), zatim otkazivanje obrade koja traje */
  bg.h = h; bg.im = &im; bg.delay_ms = 15; bg.busy_code = -1;
  pthread_create(&th, NULL, bg_thread, &bg);
  code = madocr_run(h, &im, &opt, &r);
  pthread_join(th, NULL);
  check("ISTOVREMENA_OBRADA_ODBIJENA", bg.busy_code == MADOCR_ERR_BUSY, madocr_error_name(bg.busy_code));
  check("OTKAZIVANJE", code == MADOCR_ERR_CANCELLED && r == NULL, madocr_error_name(code));

  /* posle greske, isteka i otkazivanja jezgro radi dalje i daje isti rezultat */
  for (i = 0; i < 5; i++) {
    char* j;
    code = madocr_run(h, &im, &opt, &r);
    if (code != MADOCR_OK) { check("PONOVLJENA_OBRADA", 0, madocr_last_error(h)); return 1; }
    j = madocr_result_json(r);
    if (r->count != base_items || !j || strcmp(j, base_json) != 0) { check("PONOVLJENA_OBRADA_ISTI_REZULTAT", 0, NULL); return 1; }
    madocr_free(j); madocr_result_free(r); r = NULL;
    if (i == 0) mem_after2 = current_mb();
    if (i == 4) mem_after6 = current_mb();
  }
  check("PONOVLJENA_OBRADA_ISTI_REZULTAT", 1, "5 puta");
  /* okrenuta slika (90, 180, 270) mora dati isti tekst kao uspravna; bez prepoznavanja orijentacije ne sme */
  {
    char* texts[4] = { 0 }; int k, same = 1, rot_ok = 1; MadOcrOptions o2 = { 0 }; char rots[64] = "";
    for (k = 0; k < 4; k++) {
      MadOcrImage im2 = im; void* own2 = malloc((size_t)im.stride * (size_t)im.height); size_t len = 0; int q;
      if (!own2) return 1;
      memcpy(own2, im.data, (size_t)im.stride * (size_t)im.height); im2.data = own2;
      if (k && !rotate_image(&im2, &own2, k)) return 1;
      code = madocr_run(h, &im2, &o2, &r);
      if (code != MADOCR_OK) { check("OKRENUTA_SLIKA", 0, madocr_last_error(h)); return 1; }
      for (q = 0; q < r->count; q++) len += strlen(r->items[q].text) + 1;
      texts[k] = (char*)calloc(len + 1, 1);
      for (q = 0; q < r->count; q++) { strcat(texts[k], r->items[q].text); strcat(texts[k], "\n"); }
      if (r->rotation != (4 - k) % 4 * 90) rot_ok = 0;
      snprintf(rots + strlen(rots), sizeof rots - strlen(rots), "%s%d", k ? "," : "", r->rotation);
      if (k && strcmp(texts[k], texts[0]) != 0) same = 0;
      madocr_result_free(r); r = NULL; free(own2);
    }
    check("OKRENUTA_SLIKA_USPRAVLJENA", rot_ok, rots);
    check("OKRENUTA_SLIKA_ISTI_TEKST", same, "90, 180, 270");
    for (k = 0; k < 4; k++) free(texts[k]);
  }
  /* detekcija po trakama: radi i vraca tekst; neispravna visina trake se odbija */
  {
    MadOcrOptions o3 = { 0 }; o3.det_band = 480;
    code = madocr_run(h, &im, &o3, &r);
    snprintf(msg, sizeof msg, "traka 480, traka: %d, mesta: %d (cela slika: %d)", code == MADOCR_OK ? r->det_bands : 0, code == MADOCR_OK ? r->count : 0, base_items);
    check("DETEKCIJA_PO_TRAKAMA", code == MADOCR_OK && r->det_bands > 1 && r->count >= base_items - base_items / 8 - 2 && r->count <= base_items + base_items / 8 + 2, msg);
    if (r) { madocr_result_free(r); r = NULL; }
    o3.det_band = 100; code = madocr_run(h, &im, &o3, &r);
    check("NEISPRAVNA_TRAKA_ODBIJENA", code == MADOCR_ERR_ARG && r == NULL, madocr_error_name(code));
  }
  /* istek vremena u svakoj fazi: sa rastucim rokom obrada ili uspe ili vrati TIMEOUT, nikad nesto trece */
  {
    int tmo, bad = 0, n_to = 0, n_ok = 0; MadOcrOptions o4 = { 0 };
    for (tmo = 5; tmo <= 60000 && n_ok < 2; tmo += tmo / 3 + 5) {
      o4.timeout_ms = tmo; code = madocr_run(h, &im, &o4, &r);
      if (code == MADOCR_ERR_TIMEOUT && r == NULL) n_to++; else if (code == MADOCR_OK && r) n_ok++; else bad++;
      if (r) { madocr_result_free(r); r = NULL; }
    }
    snprintf(msg, sizeof msg, "isteka %d, uspeha %d", n_to, n_ok);
    check("ISTEK_VREMENA_U_SVAKOJ_FAZI", bad == 0 && n_to > 0, msg);
  }
  snprintf(msg, sizeof msg, "posle 2. obrade %.1f MB, posle 6. obrade %.1f MB", mem_after2, mem_after6);
  check("MEMORIJA_NE_RASTE", mem_after6 - mem_after2 < 16.0, msg);
  madocr_free(base_json); madocr_destroy(h); free(owner);
  for (i = 0; i < 3; i++) free(m.d[i]);
  printf("PEAK_MB=%.1f\nSELFTEST=%s\n", peak_mb(), fails ? "NEUSPEH" : "OK");
  return fails ? 1 : 0;
}

#ifdef MADOCR_FAULT_TEST
void madocr_test_fail_at(long n); long madocr_test_alloc_count(void);
/* Svako zauzimanje memorije u jezgru redom ne uspeva: obrada mora vratiti gresku (ili uspeti), bez pada i curenja. */
static int do_faulttest(char** a) {
  Models m; MadOcrModels mm; MadOcrImage im; void* owner = NULL; char err[512]; long n, total = 0; int mem = 0, okc = 0, other = 0, step = 1;
  if (!load_models(a, &m, &mm, 0) || !load_image(a[3], &im, &owner)) return 1;
  { MadOcr* h = NULL; MadOcrResult* r = NULL; MadOcrOptions o = { 0 }; madocr_test_fail_at(-1); if (madocr_create(&mm, &h, err, sizeof err) != MADOCR_OK || madocr_run(h, &im, &o, &r) != MADOCR_OK) { printf("ERROR=osnovna obrada\n"); return 1; } total = madocr_test_alloc_count(); madocr_result_free(r); madocr_destroy(h); }
  step = total > 200 ? (int)(total / 100) : 1; /* prvih 100 zauzimanja redom, dalje ravnomerno oko 100 mesta do kraja obrade */
  for (n = 0; n < total; n += (n < 100 ? 1 : step)) {
    MadOcr* h = NULL; MadOcrResult* r = NULL; MadOcrOptions o = { 0 }; int code; char* j = NULL;
    madocr_test_fail_at(n);
    code = madocr_create(&mm, &h, err, sizeof err);
    if (code == MADOCR_OK) { code = madocr_run(h, &im, &o, &r); if (code == MADOCR_OK) { j = madocr_result_json(r); if (!j) code = MADOCR_ERR_MEMORY; } }
    if (code == MADOCR_ERR_MEMORY) mem++; else if (code == MADOCR_OK) okc++; else { other++; printf("FAULT_NEOCEKIVANO n=%ld kod=%s %s\n", n, madocr_error_name(code), h ? madocr_last_error(h) : err); }
    if (code != MADOCR_OK && r) { other++; printf("FAULT_REZULTAT_UZ_GRESKU n=%ld\n", n); }
    madocr_free(j); if (r) madocr_result_free(r); if (h) madocr_destroy(h);
  }
  madocr_test_fail_at(-1);
  printf("FAULT_ZAUZIMANJA_U_OBRADI=%ld\nFAULT_GRESKA_MEMORY=%d\nFAULT_USPEH_UPRKOS=%d\nFAULT_NEOCEKIVANO=%d\nFAULTTEST=%s\n", total, mem, okc, other, other ? "NEUSPEH" : "OK");
  free(owner); { int i; for (i = 0; i < 3; i++) free(m.d[i]); }
  return other ? 1 : 0;
}
#endif

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  printf("CORE=%s\nORT_VERSION=%s\n", MADOCR_VERSION, madocr_runtime_version());
  if (argc == 2 && !strcmp(argv[1], "version")) return 0;
  if (argc >= 7 && argc <= 18 && !strcmp(argv[1], "run")) return do_run(argc - 2, argv + 2);
#ifdef MADOCR_FAULT_TEST
  if (argc == 6 && !strcmp(argv[1], "faulttest")) return do_faulttest(argv + 2);
#endif
  if (argc == 6 && !strcmp(argv[1], "selftest")) return do_selftest(argv + 2);
  printf("ERROR=upotreba\n"); return 1;
}
