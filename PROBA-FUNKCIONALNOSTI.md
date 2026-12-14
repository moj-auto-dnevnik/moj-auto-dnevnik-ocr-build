# Proba funkcionalnosti ONNX Runtime biblioteke za iOS 15.0 (izdvojena, nije deo aplikacije)

Ovaj repozitorijum ne sadrži kod aplikacije Moj Auto Dnevnik. Postupak ne koristi tajne, potpisivanje ni otpremanje.
Probni program ne koristi mrežu: čita fajlove iz repozitorijuma i ispisuje merenja.

## Šta postupak `ort-ios-functional` radi

1. Proverava SHA-256 biblioteke iz izgradnje `ort-ios-minimal` #1 (ZIP i svih 35 fajlova), tri modela i probnih podataka.
   Zbirovi biblioteke i modela zaključani su i u samom workflow fajlu.
2. Povezuje mali probni program u C-u sa bibliotekom, za uređaj (arm64, iOS 15.0) i za simulator, uz uklanjanje
   nekorišćenog koda. Meri veličinu programa i doprinos biblioteke (razlika prema istom programu bez biblioteke).
   Proverava `minos 15.0` i da povezani program ne uvozi mrežne funkcije.
3. U iOS simulatoru učitava i izvršava sva tri modela (detekcija, latinica, ćirilica) i poredi izlaz sa referentnim
   izlazom sa računara. Tolerancija 10⁻⁵. Uz to poredi ono od čega zavisi pročitani tekst: masku teksta (detekcija)
   i najverovatniji znak po koraku (prepoznavanje).
4. Meri vreme učitavanja, vreme obrade (prvo i srednje od pet), memoriju po modelu i sa sva tri modela učitana.
5. Potvrđuje da biblioteka odbija običan ONNX format.
6. Posao `xcode-26-6` radi sve to alatom kojim se gradi aplikacija (Xcode 26.6).
   Posao `xcode-16-4-ios15` radi isto alatom kojim je biblioteka izgrađena (Xcode 16.4) i pokušava da besplatno
   preuzme simulator iOS 15.5. Ako preuzimanje ne uspe, to se samo evidentira; najniža verzija sistema se ne menja.

## Ocene u rezultatu

- `U_TOLERANCIJI` — najveća razlika ≤ 10⁻⁵.
- `ODSTUPANJE_IZNAD_TOLERANCIJE` — razlika > 10⁻⁵, ali maska/znaci isti. Posao ne pada; razlika se obrazlaže.
- `NEUSPEH` — greška biblioteke, drugačiji oblik, NaN, drugačiji znak ili maska. Posao pada.
- ONNX: `ODBIJEN_PORUKOM` (očekivano), `ODBIJEN_PREKIDOM_PROCESA` (model nije učitan, ali je proces prekinut —
  važno za ugradnju), `PRIHVACEN` (posao pada).

## Sadržaj

| Putanja | Šta je |
| --- | --- |
| `artifacts/onnxruntime-ios15-minimal.zip` | biblioteka iz izgradnje #1, neizmenjena (SHA-256 `9828e334…3679`) |
| `artifacts/sha256-fajlovi.txt` | spisak 35 fajlova iz iste izgradnje |
| `models/*.ort` | tri PaddleOCR PP-OCRv5 mobile modela u ORT formatu |
| `testdata/*_input.bin`, `*_ref.bin` | probni ulazi i referentni izlazi (zvanični onnxruntime 1.32.0, x86_64, jedna nit) |
| `testdata/*.png` | iste probne slike za pregled; sadržaj je izmišljen, nije pravi račun |
| `testdata/PP-OCRv5_mobile_det.onnx` | običan ONNX model, samo za proveru odbijanja |
| `testdata/make_reference.py`, `reference.json` | kako su referentni izlazi napravljeni i šta sadrže |
| `probe/ortprobe.c` | probni program |
| `scripts/*.sh` | provera zbirova, povezivanje, pokretanje u simulatoru, zbirni pregled |
| `SHA256SUMS` | kontrolni zbirovi biblioteke, modela i probnih podataka |

## Napomene

- Vremena i memorija mere se u simulatoru na Mac računaru; to nisu merenja na iPhone-u.
- Simulator ne zamenjuje proveru na pravom iPhone-u sa iOS 15.0.
- Telemetrija je isključena pri izgradnji biblioteke; ovaj postupak biblioteku ne gradi ponovo.
