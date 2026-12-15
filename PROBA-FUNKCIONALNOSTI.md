# Izgradnja i proba funkcionalnosti ONNX Runtime biblioteke za iOS 15.0 (izdvojeno, nije deo aplikacije)

Ovaj repozitorijum ne sadrži kod aplikacije Moj Auto Dnevnik. Postupci ne koriste tajne, potpisivanje ni otpremanje.
Probni program ne koristi mrežu: čita fajlove iz repozitorijuma i ispisuje merenja.

## Jedno pokretanje: `ort-ios-minimal`

1. **Izvor:** ONNX Runtime `v1.32.0`, zaključani commit `fab30a46491a40f5e4c968b80e8a59acbbb91b53`.
2. **Zakrpa (jedan fajl):** `patches/onnxruntime-v1.32.0-interop-minimal-build.patch`, SHA-256 `e5ded091…bb34`.
   Pre primene proverava se SHA-256 zakrpe i izvornog fajla (`bc1e57d5…6a89`), posle primene SHA-256 zakrpljenog fajla
   (`229050f7…cfdf`) i da je u izvoru izmenjen tačno jedan fajl. Ako se bilo šta ne slaže, izgradnja se prekida.
3. **Izgradnja:** ista podešavanja kao u izgradnji #1 (`ios-minimal-build-settings.json` i
   `required_operators_and_types.config` nisu menjani): smanjena izgradnja, 29 operacija, bez telemetrije, bez
   izuzetaka i RTTI, iOS 15.0, uređaj arm64 + simulator arm64/x86_64.
4. **Provere biblioteke (`scripts/libcheck.sh`), sve tri arhitekture:** nema nedefinisanih simbola koji pripadaju
   samoj biblioteci; tri ispravljene funkcije su definisane; nema mrežnih funkcija; `minos 15.0`; evidencija tabela
   izuzetaka (broj, veličina, kojim funkcijama pripadaju); probno povezivanje najmanjeg programa za uređaj i oba
   simulatora. Bez `-undefined` i `-U`; probni program ne definiše nijednu funkciju biblioteke.
5. **Proba funkcionalnosti (`ort-ios-functional`)** pokreće se sama, **samo ako su izgradnja i sve provere uspele**.
   Biblioteku uzima iz artefakta iste izgradnje i proverava SHA-256 ZIP-a (vrednost koju je prijavila izgradnja), svih
   fajlova u njemu, zakrpe, tri modela i probnih podataka. Zatim, sa Xcode 26.6 i Xcode 16.4:
   povezivanje za uređaj i simulator, veličine, tri modela u simulatoru (detekcija, latinica, ćirilica), poređenje sa
   referentnim izlazom (tolerancija 10⁻⁵, uz poređenje maske i znakova), vreme učitavanja i obrade, memorija,
   odbijanje običnog ONNX formata.

Ako izgradnja ili povezivanje ne uspeju, proba se ne izvršava i u zbirnom pregledu stoji „nije izvršeno".

## Šta zakrpa radi

U izvoru 1.32.0 tabela `ort_interop_api` navodi 13 funkcija bez uslova, a tri (`ReleaseExternalResourceImporter`,
`ReleaseExternalMemoryHandle`, `ReleaseExternalSemaphoreHandle`) definisane su samo u punoj izgradnji. Zakrpa dodaje te
tri definicije u deo za smanjenu izgradnju, sa telom koje izvor već predviđa za taj slučaj (`ORT_UNUSED_PARAMETER`).
U smanjenoj izgradnji nijedna funkcija ne može da napravi objekat koji bi se oslobađao (sve vraćaju
`ORT_NOT_IMPLEMENTED`), a `OrtApis::GetInteropApi` vraća `nullptr`, pa se tabela ne koristi. Zakrpa ne dodaje
funkcionalnost i ne menja punu izgradnju.

## Ručno ponavljanje samo probe (bez nove izgradnje)

Actions → `ort-ios-functional` → Run workflow: uneti broj pokretanja izgradnje (iz adrese stranice pokretanja) i
SHA-256 ZIP-a iz `onnxruntime-ios15-minimal.zip.sha256`.

## Ocene u rezultatu

- `U_TOLERANCIJI` — najveća razlika ≤ 10⁻⁵.
- `ODSTUPANJE_IZNAD_TOLERANCIJE` — razlika > 10⁻⁵, ali maska/znaci isti. Posao ne pada; razlika se obrazlaže.
- `NEUSPEH` — greška biblioteke, drugačiji oblik, NaN, drugačiji znak ili maska. Posao pada.
- ONNX: `ODBIJEN_PORUKOM` (očekivano), `ODBIJEN_PREKIDOM_PROCESA` (model nije učitan, ali je proces prekinut —
  važno za ugradnju), `PRIHVACEN` (posao pada).

## Sadržaj

| Putanja | Šta je |
| --- | --- |
| `patches/` | zakrpa izvora i njen SHA-256 |
| `ios-minimal-build-settings.json`, `required_operators_and_types.config` | podešavanja izgradnje i spisak 29 operacija |
| `models/*.ort` | tri PaddleOCR PP-OCRv5 mobile modela u ORT formatu |
| `testdata/*_input.bin`, `*_ref.bin` | probni ulazi i referentni izlazi (zvanični onnxruntime 1.32.0, x86_64, jedna nit) |
| `testdata/*.png` | iste probne slike za pregled; sadržaj je izmišljen, nije pravi račun |
| `testdata/PP-OCRv5_mobile_det.onnx` | običan ONNX model, samo za proveru odbijanja |
| `testdata/make_reference.py`, `reference.json` | kako su referentni izlazi napravljeni i šta sadrže |
| `probe/ortprobe.c` | probni program (modeli, poređenje, merenja) |
| `probe/linktest.c` | najmanji program za probno povezivanje |
| `scripts/libcheck.sh` | provere biblioteke posle izgradnje |
| `scripts/verify.sh`, `build.sh`, `simrun.sh`, `summary.sh` | provera zbirova, povezivanje, simulator, zbirni pregled |
| `SHA256SUMS` | kontrolni zbirovi modela i probnih podataka |

## Napomene

- Vremena i memorija mere se u simulatoru na Mac računaru; to nisu merenja na iPhone-u.
- Simulator iOS 15.x nije dostupan na GitHub računarima i ne pokušava se njegovo preuzimanje. `minos 15.0` je
  deklarisana kompatibilnost; rad na iOS 15.x potvrđuje se tek fizičkom proverom.
- Biblioteka iz izgradnje #1 (bez zakrpe) uklonjena je iz repozitorijuma jer se ne može povezati.
