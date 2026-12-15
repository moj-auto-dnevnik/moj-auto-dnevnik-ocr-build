# Probni slučajevi za osam jezičkih opcija

Sadržaj svih slika je **izmišljen** (nisu pravi računi); tačan tekst i polja su poznati (`truth.json`).
Slike pravi `make_tests.py` (samo pri pripremi); proba koristi gotove fajlove proverene po SHA-256.

| Skup | Slika | Šta pokriva |
| --- | --- | --- |
| 12 računa × 3 kvaliteta (L0 čista, L1 nagnuta i izbledela, L2 iskošena, mutna, neravnomerno osvetljena) | 36 | sr-Latn, sr-Cyrl, hr, bs, en, de (Nemačka i Austrija), mk, sl; latinica, ćirilica i mešoviti računi; RSD, BAM (KM), EUR, GBP, MKD (ДЕН); datumi sa i bez završne tačke, kosa crta, vreme; decimalni zarez i tačka; originalni nazivi brendova |
| `list-mesovito-u-redu` | 2 | oba pisma u istom redu, nezavisno od jezika aplikacije |
| `list-valute` | 2 | svih 14 valuta aplikacije, oznaka pre i posle iznosa, ДЕН, дин., €, $, £ |
| `list-brendovi` | 2 | nazivi lanaca u oba pisma (НИС/NIS, ОМВ/OMV, МОЛ/MOL, Макпетрол, ОКТА, Petrol, INA …) |
| `list-datumi-iznosi` | 2 | oblici datuma, iznosa, cene po litru, količine, poreza |
| `list-slova` | 2 | č ć š ž đ, ä ö ü ß, ђ ћ љ њ џ, ѓ ќ ѕ ј |

Jezik aplikacije nije ulaz jezgra: isti račun daje isti tekst u svih osam opcija. Tekstovi ekrana potvrde i formati
prikaza proveravaju se u aplikaciji, ne ovde.

## Dva odvojena merila

1. **Tehnička ispravnost** — tekst jezgra na platformi jednak je `expected/<ime>.txt` (dobijen istim jezgrom na
   računaru x86_64 sa zvaničnom bibliotekom). Razlika znači da platforma računa drugačije.
2. **Tačnost čitanja** — udeo pogrešnih znakova prema tačnom tekstu. To je merilo modela i jezgra.

Polja računa (datum, litri, cena, iznos, pumpa) proverava se stvarnom obradom aplikacije van ovog repozitorijuma.

## Autentični računi

U repozitorijumu ih nema i ne smeju se dodavati sa ličnim podacima. Anonimizovan račun (bez imena, kartice, PIB-a
fizičkog lica, tablice) dodaje se kao `images/<ime>.madg.gz` uz red u `truth.json`.
Nedostaje: autentični računi za svaku od osam opcija; termalni papir, zgužvan i dugačak račun; fotografija kamerom
telefona; okrenut račun; računi iz Slovenije, Severne Makedonije, BiH, Hrvatske, Nemačke i Austrije.
