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

## Poznata ograničenja (iz proba, ne prikrivaju se)

- Biblioteka je izgrađena bez izuzetaka: nestanak memorije unutar ONNX Runtime-a prekida proces. Zato jezgro
  ograničava veličinu slike; ponašanje na telefonu sa malo memorije nije provereno.
- Nema modela za okrenut tekst: račun fotografisan naopako ili položeno se ne čita.
- Ćirilični model slabo čita makedonska slova Ѓ, Ќ, Ѕ i ponekad Љ; latinični model ponekad izostavi č/ć/š/ž/đ kada je
  u istom redu ćirilica. To su granice modela, vidljive u `functests` (listovi „slova“ i „mešovito u redu“).
- Najveće zauzeće memorije na računaru sa zvaničnom bibliotekom: oko 290 MB pri 1280 tačaka; sa smanjenom
  bibliotekom i na telefonu nije izmereno.
