# Održavanje: zakrpa ONNX Runtime-a, verzije i modeli

## Zakrpa (samo iOS)

- `patches/onnxruntime-v1.32.0-interop-minimal-build.patch`, SHA-256 `e5ded091…bb34`; menja jedan fajl
  (`onnxruntime/core/session/interop_api.cc`, pre `bc1e57d5…`, posle `229050f7…`): tri funkcije koje smanjena
  izgradnja navodi u tabeli a ne definiše. Android biblioteka se gradi iz neizmenjenog izvora (deljena biblioteka
  odbacuje nekorišćenu tabelu; provereno: nema nedefinisanih sopstvenih simbola).
- Greška postoji i u glavnoj grani ONNX Runtime-a (provereno 15.12.2026).

Pri svakoj novoj verziji ONNX Runtime-a:
1. Proveriti da li je greška ispravljena u izvoru (blok `ORT_MINIMAL_BUILD` u `interop_api.cc` definiše svih
   trinaest funkcija iz tabele `ort_interop_api`). Ako jeste, zakrpa se uklanja i to se beleži.
2. Ako nije: zakrpa se pravi ponovo za novu verziju, sa novim SHA-256 fajla pre i posle; izgradnja se prekida ako
   se zakrpa ne primeni tačno ili ako se izmeni više od jednog fajla (to već proverava `ort-ios-minimal`).
3. Zakrpa se nikada ne zamenjuje opcijama povezivanja (`-undefined`, `-U`) ni praznim funkcijama u aplikaciji.
4. Preporuka: prijaviti grešku projektu ONNX Runtime (nije urađeno; traži odluku vlasnice).

## Nova verzija ONNX Runtime-a, NDK-a ili Xcode-a

1. Promeniti zaključani commit / SHA-256 u workflow fajlu; ništa se ne preuzima bez provere zbira.
2. Ponoviti: izgradnju sve četiri Android arhitekture i iOS okvira, provere biblioteke, probu u emulatoru i
   simulatoru, referentno poređenje, sve probne slike. Očekivani tekst (`functests/expected`) se ne menja da bi proba
   prošla; razlika se objašnjava.
3. Ponoviti proveru bezbednosnih problema i ažurirati LICENCE-TRECIH-STRANA.md.
4. Modeli pretvoreni alatom jedne verzije učitavaju se novijom bibliotekom; posle promene verzije to ponovo proveriti.

## Novi modeli

1. Preuzeti po reviziji, proveriti objavljeni SHA-256, pretvoriti u ORT format, upisati nove zbirove u `SHA256SUMS`
   i ponovo napraviti `core/madocr_dict.h` (`tools/gen_dict.py`); jezgro odbija model čiji zbir ne odgovara.
2. Proveriti da spisak operacija ostaje u `required_operators_and_types.config`; nova operacija traži novu izgradnju.
3. Ponoviti sve probne slike i proveru polja računa obradom aplikacije.

## Otvorene provere pre komercijalne upotrebe

- Izvršavanje na pravim telefonima: arm64-v8a i armeabi-v7a (Android 7.0+), iPhone sa iOS 15.x; brzina, memorija,
  ponašanje pri malo memorije i pri prekidu (poziv, zaključavanje).
- Tačnost na autentičnim računima po opciji jezika i pismu; slova Ѓ, Ќ, Ѕ, Љ i mešoviti redovi.
- Okrenut račun (nema modela za orijentaciju).
- Veličina paketa posle obrade u prodavnicama; obaveštenja o licencama u aplikaciji.
- Integracija u aplikaciju nije odobrena ni izvedena; postojeći OCR aplikacije nije menjan.
