/* Zajednicko OCR jezgro (Android i iOS) - izdvojena implementacija, nije deo aplikacije.
 * Slika -> redovi teksta sa polozajem i pouzdanoscu. Obrada je lokalna: jezgro ne otvara mrezu ni fajlove;
 * modele dobija kao bajtove u memoriji i proverava ih po SHA-256 pre ucitavanja.
 * Jezgro ne odlucuje o poljima racuna i nista ne cuva: rezultat ide na ekran rucne potvrde u aplikaciji. */
#ifndef MADOCR_H
#define MADOCR_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MADOCR_VERSION "0.2.0-proba"
#define MADOCR_MAX_UNC 16

enum {
  MADOCR_OK = 0,
  MADOCR_ERR_ARG = 1,        /* neispravan argument ili slika */
  MADOCR_ERR_MODEL_HASH = 2, /* model nema ocekivani SHA-256 */
  MADOCR_ERR_RUNTIME = 3,    /* greska ONNX Runtime-a (poruka u madocr_last_error) */
  MADOCR_ERR_MEMORY = 4,     /* nema memorije ili je slika prevelika */
  MADOCR_ERR_CANCELLED = 5,  /* obrada otkazana */
  MADOCR_ERR_TIMEOUT = 6,    /* isteklo zadato vreme */
  MADOCR_ERR_BUSY = 7        /* druga obrada je u toku (jedna obrada u isto vreme) */
};

enum { MADOCR_PIXEL_RGBA = 0, MADOCR_PIXEL_BGRA = 1, MADOCR_PIXEL_GRAY = 2, MADOCR_PIXEL_RGB = 3 };
enum { MADOCR_SCRIPT_LATIN = 0, MADOCR_SCRIPT_CYRILLIC = 1, MADOCR_SCRIPT_MIXED = 2 };

typedef struct MadOcr MadOcr;

typedef struct {
  const void* det; size_t det_len;           /* PP-OCRv5_mobile_det.ort */
  const void* latin; size_t latin_len;       /* latin_PP-OCRv5_mobile_rec.ort */
  const void* cyrillic; size_t cyrillic_len; /* cyrillic_PP-OCRv5_mobile_rec.ort */
  int threads;                               /* 0 = podrazumevano (2) */
} MadOcrModels;

typedef struct {
  const uint8_t* data; int width; int height; int stride; int format;
} MadOcrImage;

typedef struct {
  int max_side;    /* najveca stranica za detekciju; 0 = 1280; telefoni sa malo memorije 960 */
  int timeout_ms;  /* 0 = bez ogranicenja; proverava se izmedju koraka */
  int scripts;     /* 0 = oba pisma za svaki red (podrazumevano); 1 = samo latinica; 2 = samo cirilica (za probe) */
  int orientation; /* 0 = sama prepoznaje polozenu ili naopaku sliku (podrazumevano); 1 = slika se cita kako je data */
  int det_band;    /* 0 = detekcija nad celom slikom; inace visina trake (umnozak 32, najmanje 320): manje memorije */
  int rare_boost_off; /* 1 = bez kalibracije retkih slova (za probe i poredjenje) */
  int reread_off;     /* 1 = bez ponovnog citanja komada drugog pisma (za probe i poredjenje) */
} MadOcrOptions; /* sva polja 0 = podrazumevano ponasanje */

/* Nesiguran znak: mesto u tekstu (redni broj znaka), drugi kandidat modela i verovatnoce. Sluzi ekranu rucne potvrde;
 * jezgro samo ne menja tekst na osnovu ovoga. flags: 1 = retko slovo izabrano kalibracijom, 2 = znak treceg pisma
 * zamenjen kandidatom pisma reci. */
typedef struct { int index; uint32_t alt; float p, alt_p; int flags; } MadOcrUnc;

typedef struct {
  char* text;       /* UTF-8, izabrano citanje */
  char* alt;        /* UTF-8, citanje drugog modela (moze biti prazno) */
  float conf, alt_conf;
  int script;       /* MADOCR_SCRIPT_* */
  int row;          /* redni broj reda teksta, odozgo nadole */
  float x, y, w, h; /* polozaj u uspravljenoj slici, 0..1 (ispravljen za nagib) */
  MadOcrUnc* unc; int unc_count; /* nesigurni znakovi (najvise MADOCR_MAX_UNC) */
} MadOcrItem;

typedef struct {
  MadOcrItem* items; int count;
  int boxes;                      /* nadjeno mesta sa tekstom pre citanja */
  int duplicates_removed;
  float skew_deg;
  int det_width, det_height;      /* velicina slike za detekciju */
  double ms_det, ms_rec, ms_total;
  int rotation;                   /* za koliko je stepeni slika uspravljena (0, 90, 180, 270 u smeru kazaljke) */
  int det_bands;                  /* broj traka detekcije (1 = cela slika) */
  int rereads;                    /* broj ponovnih citanja komada */
  float orient_normal, orient_flipped; /* zbir pouzdanosti probnih redova u datom i u obrnutom polozaju */
} MadOcrResult;

/* Ucitava tri modela iz memorije. Bajtovi modela moraju ostati dostupni do madocr_destroy. */
int madocr_create(const MadOcrModels* models, MadOcr** out, char* err, size_t err_len);
void madocr_destroy(MadOcr* h);
/* Cita sliku. Rezultat se oslobadja sa madocr_result_free. Pri gresci *out je NULL. */
int madocr_run(MadOcr* h, const MadOcrImage* image, const MadOcrOptions* options, MadOcrResult** out);
/* Bezbedno iz druge niti: prekida obradu koja je u toku. */
void madocr_cancel(MadOcr* h);
const char* madocr_last_error(MadOcr* h);
void madocr_result_free(MadOcrResult* r);
/* Rezultat kao JSON (isti oblik na obe platforme): {"items":[{"text","x","y","w","h","c","src","row","alt","altc","u":[[mesto,"drugi znak",p,p2,oznaka]]}],"rot",...}.
 * Vraca niz koji se oslobadja sa madocr_free; NULL ako nema memorije. */
char* madocr_result_json(const MadOcrResult* r);
void madocr_free(void* p);
const char* madocr_error_name(int code);
/* SHA-256 (hex, 64 znaka + 0) - ista provera kojom jezgro proverava modele. */
void madocr_sha256_hex(const void* data, size_t len, char out[65]);
const char* madocr_expected_sha256(int which); /* 0 detekcija, 1 latinica, 2 cirilica */
const char* madocr_runtime_version(void);

#ifdef __cplusplus
}
#endif
#endif
