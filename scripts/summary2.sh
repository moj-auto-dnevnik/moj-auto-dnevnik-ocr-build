#!/bin/bash
# Zbirni pregled objedinjene probe: najvazniji redovi iz svih delova na jednom mestu. Nista ne ocenjuje samo;
# prenosi ishode koje su delovi zabelezili i jasno razdvaja IZVRSENO od POVEZANO (nije izvrseno) i NIJE IZVRSENO.
cd "$(dirname "$0")/.."
D="${1:-rezultat}"; S="$D/00-zbirno.txt"
sec() { echo; echo "[$1]"; }
pick() { f="$1"; shift; if [ -f "$f" ]; then grep -h -E "$@" "$f" || echo "   (nema zabelezenih redova)"; else echo "   NIJE IZVRSENO (nema fajla $(basename "$f"))"; fi; }
{
  echo "ZBIRNI PREGLED - objedinjena proba (ARM referenca, Android, jezgro) - $(date -u '+%Y-%m-%d %H:%M UTC')"
  echo "Ishod poslova: racunar=${ISHOD_RACUNAR:-?} android-biblioteka=${ISHOD_ANDROID:-?} emulator=${ISHOD_EMULATOR:-?} ios-jezgro=${ISHOD_IOS:-?}"
  sec "1. ARM referentno poredjenje - zvanicna biblioteka na ARM procesoru (IZVRSENO na racunaru, ne na telefonu)"
  pick "$D/deo-racunar-arm64/02-referentno-poredjenje.txt" "^ARHITEKTURA|^ONNXRUNTIME|^-- |MAX_ABS_DIFF|VALUES_OVER_TOL|STRUCT_MISMATCH|TEKST_ISTI|NAJBLIZE|^OCENA|^ISHOD|^POREDJENJA"
  sec "1b. Isto na x86_64 racunaru (kontrola postupka)"
  pick "$D/deo-racunar-x86_64/02-referentno-poredjenje.txt" "^ARHITEKTURA|^ISHOD|^POREDJENJA"
  for A in arm64-v8a armeabi-v7a x86_64 x86; do
    sec "2. Android biblioteka $A - izgradnja i provere (IZVRSENO); povezivanje (POTVRDJENO)"
    pick "$D/deo-android-$A/provere-biblioteke-$A.txt" "^[A-Z_0-9a-z-]+=|GRESKA|API "
    pick "$D/deo-android-$A/paket/povezivanje-$A.txt" "^POVEZ|^JEZGRO|GRESKA"
    pick "$D/deo-android-$A/izgradnja-$A.env" "BAJTOVA"
  done
  for A in x86_64 x86; do
    sec "3. Emulator Android 7.0 $A - modeli, jezgro i JNI IZVRSENI u emulatoru"
    pick "$D/deo-emulator-$A/02-dostupnost-emulatora.txt" "=DOSTUP|=NEDOSTUP"
    pick "$D/deo-emulator-$A/03-emulator-$A.txt" "Emulator:|^EMULATOR|^-- |ORT_VERSION|LOAD_MS|RUN_|LOADALL_|PEAK_MB|MAX_ABS_DIFF|VALUES_OVER_TOL|STRUCT_MISMATCH|REJECT|OCENA_|SELFTEST|JNI_|MS_TOTAL|slika:|ISHOD_|GRESKA|ERROR"
    pick "$D/deo-emulator-$A/06-poredjenje-teksta.txt" "^SLIKA|^REDOVA|^CISTIH|^RAZLIKA|^sve|^ISHOD"
  done
  sec "3b. Android arm64-v8a i armeabi-v7a: SAMO POVEZIVANJE potvrdjeno; modeli NISU IZVRSENI (nema ARM emulatora; ostaje za telefon)"
  sec "4. Zajednicko jezgro na racunaru ARM (zvanicna biblioteka)"
  pick "$D/deo-racunar-arm64/04-jezgro-racunar.txt" "^PREVOD|OCENA|SELFTEST|JEZGRO_SVE|najvise|^ISHOD|GRESKA|OKRENUTO|TRAKA|FAULT"
  pick "$D/deo-racunar-arm64/06-poredjenje-teksta.txt" "^SLIKA|^REDOVA|^CISTIH|^RAZLIKA|^sve|^ISHOD"
  sec "4b. Zajednicko jezgro na racunaru x86_64 (zvanicna biblioteka; ovde je nastao ocekivani tekst)"
  pick "$D/deo-racunar-x86_64/04-jezgro-racunar.txt" "^PREVOD|OCENA|JNI_|JEZGRO_SVE|najvise|^ISHOD|GRESKA|OKRENUTO|TRAKA|FAULT"
  pick "$D/deo-racunar-x86_64/06-poredjenje-teksta.txt" "^SLIKA|^REDOVA|^CISTIH|^RAZLIKA|^ISHOD|pogresnih"
  sec "5. Zajednicko jezgro na iOS-u (smanjena biblioteka iz pokretanja 2; uredjaj: SAMO POVEZIVANJE; simulator: IZVRSENO)"
  pick "$D/deo-ios-jezgro/05-jezgro-ios.txt" "Simulator:|^JEZGRO_LINK|minos|OCENA|SELFTEST|JEZGRO_SVE|najvise|^ISHOD|GRESKA|SIMULATOR"
  pick "$D/deo-ios-jezgro/06-poredjenje-teksta.txt" "^SLIKA|^REDOVA|^CISTIH|^RAZLIKA|^sve|^ISHOD"
  echo
  echo "Napomene:"
  echo " - Vremena i memorija su iz emulatora, simulatora i racunara; nisu merenja na telefonu."
  echo " - 'Jednako ocekivanom' znaci da platforma racuna isto (tehnicka ispravnost); tacnost citanja je posebno merilo (udeo pogresnih znakova)."
  echo " - Probne slike su izmisljene, nisu pravi racuni. Android 7.0 na arm telefonima i iOS 15.x ostaju za fizicku proveru."
} > "$S" 2>&1
cat "$S"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then { echo '```'; cat "$S"; echo '```'; } >> "$GITHUB_STEP_SUMMARY"; fi
exit 0
