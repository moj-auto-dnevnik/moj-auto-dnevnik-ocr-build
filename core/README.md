# Zajedničko OCR jezgro (izdvojena implementacija, nije deo aplikacije)

Jedan izvor u C-u za Android i iOS: `madocr.c`, `madocr.h`, `madocr_dict.h` (generisan spisak znakova i SHA-256
modela). Android ga zove kroz JNI sloj (`jni/madocr_jni.c`, Java `MadOcrNative`), iOS direktno preko C zaglavlja.
Jezgro ne otvara mrežu ni fajlove i nema globalno stanje.

## Tok obrade

1. Slika (RGBA, BGRA, RGB ili siva) se smanjuje na najviše 1280 tačaka po dužoj strani (960 za telefone sa malo
   memorije); slika veća od 64 MP se odbija pre zauzimanja memorije.
2. Detekcija teksta (PP-OCRv5 mobile det) → okviri redova (prag 0,3; prosek okvira 0,6; proširenje 1,5; ugao do 20°).
3. Svaki okvir se iseca iz slike pune veličine, ispravlja za ugao i čita **sa oba modela** (latinica i ćirilica).
4. Izbor čitanja ne zavisi od jezika aplikacije:
   - red bez slova (brojevi, znaci) isti je u oba pisma;
   - red koji ćirilični model vidi bez ćirilice ostaje latinični;
   - red sa oba pisma spaja se znak po znak: modeli ne zamenjuju slovo koje ne poznaju nego ga izostave, pa se dva
     čitanja poravnaju po koraku; pismo svake reči određuju slova koja nemaju dvojnika u drugom pismu, a reč samo od
     slova-dvojnika (A/А, e/е, P/Р …) prati pismo reda; reč ne ostaje mešana.
5. Nagib fotografije se ispravlja pri računanju položaja; isto mesto pročitano dva puta ostaje jednom (pouzdanije);
   redosled: redovi odozgo nadole, u redu sleva nadesno.
6. Rezultat: mesta sa tekstom, položajem (0..1), pouzdanošću, pismom i čitanjem drugog modela; isti JSON na obe
   platforme, u obliku koji aplikacija već koristi (`text, x, y, w, h, c`).

Jezgro ne odlučuje o poljima računa i ništa ne čuva: ručna potvrda i ispravka ostaju u aplikaciji.

## Zaštite

- Modeli se predaju kao bajtovi iz paketa aplikacije i proveravaju po SHA-256 pre učitavanja; izmenjen model se odbija.
- Jedna obrada u isto vreme (druga dobija `BUSY`); otkazivanje iz druge niti (`madocr_cancel`); vremensko
  ograničenje; posle greške, isteka ili otkazivanja jezgro radi dalje i daje isti rezultat.
- Sve greške su kod + poruka; proces se ne prekida. JNI sloj proverava da bafer pokriva celu sliku.
- Memorija: bez zadržavanja velikih blokova između obrada; `ocrcli selftest` proverava da zauzeće ne raste.

## Dopune u verziji 0.2.0-proba (15.12.2026)

- **Orijentacija.** Položen račun (90°/270°) prepoznaje se po tome što je većina nađenih mesta uspravna; naopak (180°)
  tako što se nekoliko redova pročita i u obrnutom položaju. Isti modeli, bez novih. Slika se ne kopira (pogled sa
  okretanjem). Cena: do 16 kratkih čitanja po slici, a za okrenutu sliku jedna ili dve dodatne detekcije.
- **Ponovno čitanje komada drugog pisma.** Deo reda koji nije pisma reda (npr. „Nenad Ć.“ u ćiriličnom redu) iseca se
  i čita ponovo, sam, modelom svog pisma. Prihvata se samo pouzdano čitanje (≥ 0,6) koje nema manje slova.
- **Kalibracija retkih slova.** Modeli potcenjuju Ѓ ѓ Ќ ќ Ѕ ѕ Ђ ђ Ћ ћ Љ љ Њ њ Џ џ i Č č Ć ć Š š Ž ž Đ đ. Takvo slovo
  se bira ako mu model daje bar 1/20 verovatnoće izabranog znaka (1/5 praznog mesta). Izbor je uvek između kandidata
  samog modela; nema rečnika ni zamene po pravilu. U probama je odnos za osnovna slova (Б, Г, К, С, D, c) bio najviše
  0,002, tj. 25 puta ispod praga. Svaki tako izabran znak je označen kao nesiguran. Može se isključiti
  (`rare_boost_off`). **Prag je određen na izmišljenim slikama i mora se potvrditi na pravim računima.**
- **Znak trećeg pisma u reči** (npr. grčko ο u „Ѓори“): uzima se kandidat pisma te reči sa istog mesta ako ga model
  vidi sa bar 20 % verovatnoće; označava se kao nesiguran.
- **Slova-dvojnici** (K/К, P/Р …) u reči prate pismo te reči i kada red nije spajan („KУСУP“ → „КУСУР“).
- **Nesigurni znakovi** (`u` u JSON-u): mesto u tekstu, drugi kandidat i verovatnoće. Namenjeno ekranu ručne potvrde;
  jezgro na osnovu toga ništa ne menja. Razlike između platformi očekuju se upravo na tim mestima.
- **Detekcija po trakama** (`det_band`): model detekcije se pokreće po vodoravnim trakama sa preklapanjem; najveće
  zauzeće memorije manje je za oko trećinu. Nije podrazumevano: po grupama tačnost nije svuda ista kao bez traka.
- **Vreme i memorija.** Rok se proverava i između dva čitanja istog reda, pre svake detekcije i svakog ponovnog
  čitanja. Greška zauzimanja memorije u ONNX Runtime-u vraća se kao `MEMORY` (kada biblioteka ima izuzetke).
- **Ispravljena greška** iz 0.1.0: dvostruko oslobađanje memorije kada zauzimanje pri promeni veličine slike ne uspe
  (našla ju je nova proba `ocrcli faulttest`).

## Probe

- `ocrcli selftest`: greške, otkazivanje, istek vremena u svakoj fazi, okrenuta slika, trake, memorija.
- `ocrcli faulttest` (samo gradnja `-DMADOCR_FAULT_TEST`): svako zauzimanje memorije u jezgru redom ne uspeva; obrada
  mora vratiti `MEMORY` ili uspeti, bez pada i curenja (uz proveru grešaka memorije prevodioca).
- `scripts/functest.sh` sa `EXTRA="okreni=1"` (2, 3): sve probne slike okrenute; tekst mora biti jednak uspravnom.

## Poznata ograničenja (iz proba, ne prikrivaju se)

- Biblioteka je izgrađena bez izuzetaka: nestanak memorije unutar ONNX Runtime-a prekida proces. Zato jezgro
  ograničava veličinu slike; ponašanje na telefonu sa malo memorije nije provereno.
- Orijentacija se prepoznaje samo u koracima od 90°; nagib do 20° se ispravlja kao i ranije. Prepoznavanje naopake
  slike oslanja se na pouzdanost čitanja i provereno je samo na izmišljenim slikama.
- Ćirilični model slabo čita makedonska slova Ѓ, Ќ, Ѕ i ponekad Љ (posle kalibracije tačno 9 od 32 pojavljivanja u
  probama, ranije 3 od 32; Ќ nijednom): to se bez drugog ili doučenog modela ne može popraviti; latinični model ponekad izostavi č/ć/š/ž/đ kada je
  u istom redu ćirilica. To su granice modela, vidljive u `functests` (listovi „slova“ i „mešovito u redu“).
- Najveće zauzeće memorije na računaru sa zvaničnom bibliotekom: oko 290 MB pri 1280 tačaka; sa smanjenom
  bibliotekom i na telefonu nije izmereno.
