#!/bin/bash
# Proba u Android emulatoru (Android 7.0, API 24): tri modela smanjenom bibliotekom, odbijanje ONNX-a,
# zajednicko jezgro nad svim probnim slikama i JNI sloj. Poziva se iz koraka koji pokrece emulator.
#   scripts/android-emurun.sh <abi> <fascikla sa bibliotekom i programima> <fascikla rezultata>
set -uo pipefail
cd "$(dirname "$0")/.."
ABI="$1"; PK="$2"; OUT="$3"; mkdir -p "$OUT/izlazi" "$OUT/jezgro/tekst" "$OUT/jezgro/ispis" "$OUT/jni" build/slike
R="$OUT/03-emulator-$ABI.txt"; : > "$R"
say() { echo "$@" | tee -a "$R"; }
D="${ANDROID_PROBE_DIR:-/data/local/tmp/ort}"
sh_dev() { adb shell "cd $D && LD_LIBRARY_PATH=$D $* ; echo IZLAZNI_KOD_NA_UREDJAJU=\$?" 2>&1 | tr -d '\r'; }
code_of() { sed -n 's/^IZLAZNI_KOD_NA_UREDJAJU=//p' "$1" | tail -1; }

REL="$(adb shell getprop ro.build.version.release | tr -d '\r')"; SDK="$(adb shell getprop ro.build.version.sdk | tr -d '\r')"
CPU="$(adb shell getprop ro.product.cpu.abi | tr -d '\r')"; ABIS="$(adb shell getprop ro.product.cpu.abilist | tr -d '\r')"
say "== Emulator: Android $REL (API $SDK), arhitektura $CPU (podrzane: $ABIS)"
adb shell cat /proc/cpuinfo 2>/dev/null | tr -d '\r' | grep -m2 -E "model name|flags" | cut -c1-300 | sed 's/^/   /' | tee -a "$R"
adb shell cat /proc/meminfo 2>/dev/null | tr -d '\r' | grep -m1 MemTotal | sed 's/^/   /' | tee -a "$R"
if [ "$SDK" != "24" ] || [ "$CPU" != "$ABI" ]; then say "GRESKA: emulator nije Android 7.0 (API 24) arhitekture $ABI"; say "ISHOD_EMULATOR_$ABI=NEUSPEH"; exit 1; fi
say "EMULATOR_$ABI=ANDROID_7.0_API_24"

adb shell "rm -rf $D && mkdir -p $D/models $D/testdata $D/slike $D/tekst" >/dev/null
adb push "$PK/libonnxruntime.so" "$PK/libmadocr.so" "$PK/ortprobe" "$PK/ocrcli" "$D/" >/dev/null || { say "GRESKA: prenos programa"; exit 1; }
adb push models/. "$D/models/" >/dev/null && adb push testdata/det_input.bin testdata/det_ref.bin testdata/latin_input.bin testdata/latin_ref.bin testdata/cyrillic_input.bin testdata/cyrillic_ref.bin testdata/PP-OCRv5_mobile_det.onnx "$D/testdata/" >/dev/null || { say "GRESKA: prenos modela"; exit 1; }
adb shell "chmod 755 $D/ortprobe $D/ocrcli" >/dev/null
say

HARD=0; OVER=0
run_case() { # ime model N C H W
  name="$1"; f="$OUT/izlazi/$name-$ABI.txt"
  say "-- $name"
  sh_dev ./ortprobe run "$name" "models/$2" "testdata/${name}_input.bin" "testdata/${name}_ref.bin" "$3" "$4" "$5" "$6" "$D/$name-out.bin" > "$f"
  adb pull "$D/$name-out.bin" "$OUT/izlazi/$name-$ABI.bin" >/dev/null 2>&1
  sed 's/^/   /' "$f" | tee -a "$R"; code="$(code_of "$f")"
  if [ "$code" != "0" ]; then say "   OCENA_$name=NEUSPEH"; HARD=1
  elif grep -q "^DIFF_OVER_TOL=1" "$f"; then say "   OCENA_$name=ODSTUPANJE_IZNAD_TOLERANCIJE (tekst/maska isti; trazi obrazlozenje)"; OVER=1
  else say "   OCENA_$name=U_TOLERANCIJI"; fi
  say
}
run_case det PP-OCRv5_mobile_det.ort 1 3 640 480
run_case latin latin_PP-OCRv5_mobile_rec.ort 1 3 48 320
run_case cyrillic cyrillic_PP-OCRv5_mobile_rec.ort 1 3 48 320

say "-- sva tri modela ucitana odjednom (memorija)"
f="$OUT/izlazi/loadall-$ABI.txt"; sh_dev ./ortprobe loadall models/PP-OCRv5_mobile_det.ort models/latin_PP-OCRv5_mobile_rec.ort models/cyrillic_PP-OCRv5_mobile_rec.ort > "$f"
sed 's/^/   /' "$f" | tee -a "$R"; [ "$(code_of "$f")" = "0" ] || { say "   OCENA_loadall=NEUSPEH"; HARD=1; }
say

say "-- odbijanje obicnog ONNX formata"
f="$OUT/izlazi/reject-$ABI.txt"; sh_dev ./ortprobe reject testdata/PP-OCRv5_mobile_det.onnx > "$f"
sed 's/^/   /' "$f" | tee -a "$R"; code="$(code_of "$f")"
if [ "$code" = "0" ] && grep -q "^REJECTED=1" "$f"; then say "   OCENA_ONNX=ODBIJEN_PORUKOM"
elif [ "$code" = "3" ] || grep -q "^REJECTED=0" "$f"; then say "   OCENA_ONNX=PRIHVACEN (NEUSPEH)"; HARD=1
else say "   OCENA_ONNX=ODBIJEN_PREKIDOM_PROCESA (model nije ucitan, ali je proces prekinut; vazno za ugradnju)"; fi
say

M="models/PP-OCRv5_mobile_det.ort models/latin_PP-OCRv5_mobile_rec.ort models/cyrillic_PP-OCRv5_mobile_rec.ort"
say "-- zajednicko jezgro: greske, otkazivanje, istek vremena, ponovljena obrada, memorija"
gzip -dc functests/images/sr-cyr-mixed-nis_L1.madg.gz > build/slike/proba.madg && adb push build/slike/proba.madg "$D/slike/proba.madg" >/dev/null
f="$OUT/jezgro/selftest-$ABI.txt"; sh_dev ./ocrcli selftest $M slike/proba.madg > "$f"
sed 's/^/   /' "$f" | tee -a "$R"
if [ "$(code_of "$f")" = "0" ] && grep -q "^SELFTEST=OK" "$f"; then say "   OCENA_JEZGRO_PROVERE=OK"; else say "   OCENA_JEZGRO_PROVERE=NEUSPEH"; HARD=1; fi
say

say "-- zajednicko jezgro: sve probne slike"
CORE_FAIL=0; N=0
for gz in functests/images/*.madg.gz; do
  n="$(basename "$gz" .madg.gz)"; N=$((N + 1))
  gzip -dc "$gz" > build/slike/s.madg && adb push build/slike/s.madg "$D/slike/s.madg" >/dev/null
  sh_dev ./ocrcli run $M slike/s.madg "tekst/$n.txt" > "$OUT/jezgro/ispis/$n.txt"
  adb pull "$D/tekst/$n.txt" "$OUT/jezgro/tekst/$n.txt" >/dev/null 2>&1
  if [ "$(code_of "$OUT/jezgro/ispis/$n.txt")" != "0" ] || ! grep -q "^RUN=OK" "$OUT/jezgro/ispis/$n.txt"; then say "   GRESKA: $n"; tail -3 "$OUT/jezgro/ispis/$n.txt" | sed 's/^/      /' | tee -a "$R"; CORE_FAIL=1; fi
done
rm -f build/slike/s.madg
say "   slika: $N"
grep -h -E "^MS_TOTAL=|^PEAK_MB=" "$OUT"/jezgro/ispis/*.txt | awk -F= '{ if ($2 > m[$1]) m[$1] = $2; s[$1] += $2; n[$1]++ } END { for (k in m) printf "   %s najvise %.1f, prosek %.1f\n", k, m[k], s[k] / n[k] }' | sort | tee -a "$R"
if [ "$CORE_FAIL" = "0" ]; then say "   OCENA_JEZGRO_SLIKE=OBRADJENE"; else say "   OCENA_JEZGRO_SLIKE=NEUSPEH"; HARD=1; fi
say

say "-- JNI sloj (Java -> jezgro) u Android 7.0"
if [ -f "$PK/madocr-test.dex" ]; then
  adb push "$PK/madocr-test.dex" "$D/madocr-test.dex" >/dev/null
  f="$OUT/jni/jni-$ABI.txt"
  sh_dev CLASSPATH=$D/madocr-test.dex app_process $D app.mojautodnevnik.ocrcore.MadOcrJniTest $D/libonnxruntime.so $D/libmadocr.so $D/models/PP-OCRv5_mobile_det.ort $D/models/latin_PP-OCRv5_mobile_rec.ort $D/models/cyrillic_PP-OCRv5_mobile_rec.ort $D/slike/proba.madg $D/tekst/jni.txt > "$f"
  adb pull "$D/tekst/jni.txt" "$OUT/jni/jni-tekst-$ABI.txt" >/dev/null 2>&1
  sed 's/^/   /' "$f" | tail -25 | tee -a "$R"
  if [ "$(code_of "$f")" = "0" ] && grep -q "^JNI_PROBA=OK" "$f"; then
    if cmp -s "$OUT/jni/jni-tekst-$ABI.txt" "$OUT/jezgro/tekst/sr-cyr-mixed-nis_L1.txt"; then say "   OCENA_JNI=OK (tekst preko JNI jednak tekstu programa)"; else say "   OCENA_JNI=NEUSPEH (tekst preko JNI se razlikuje)"; HARD=1; fi
  else say "   OCENA_JNI=NEUSPEH"; HARD=1; fi
else say "   OCENA_JNI=NIJE_IZVRSENO (nema madocr-test.dex)"; HARD=1; fi
say

adb shell "rm -rf $D" >/dev/null 2>&1
if [ "$HARD" = "1" ]; then say "ISHOD_EMULATOR_$ABI=NEUSPEH"; exit 1; fi
if [ "$OVER" = "1" ]; then say "ISHOD_EMULATOR_$ABI=USPEH_UZ_ODSTUPANJE_IZNAD_1e-5"; else say "ISHOD_EMULATOR_$ABI=USPEH"; fi
exit 0
