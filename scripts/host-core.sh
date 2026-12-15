#!/bin/bash
# Zajednicko jezgro na racunaru (Linux x86_64 ili ARM) sa ZVANICNOM bibliotekom onnxruntime 1.32.0:
# prevodjenje bez upozorenja, provere gresaka/otkazivanja/memorije, sve probne slike, JNI sloj (ako postoji Java).
#   scripts/host-core.sh <fascikla zvanicne biblioteke (include/, lib/)> <fascikla rezultata> [JAVA_HOME]
set -uo pipefail
cd "$(dirname "$0")/.."
O="$(cd "$1" && pwd)"; OUT="$2"; JAVA="${3:-}"; mkdir -p "$OUT" build; case "$OUT" in /*) ;; *) OUT="$PWD/$OUT";; esac
R="$OUT/04-jezgro-racunar.txt"; : > "$R"; say() { echo "$@" | tee -a "$R"; }
FAIL=0
say "== Jezgro na racunaru: $(uname -m), $(gcc --version | head -1)"
gcc -std=c11 -O2 -Wall -Wextra -Icore -I"$O/include" core/madocr.c tools/ocrcli.c -o build/ocrcli -L"$O/lib" -lonnxruntime -lm -pthread -Wl,-rpath,"$O/lib" 2> "$OUT/prevodjenje-jezgra.log" || { cat "$OUT/prevodjenje-jezgra.log"; say "GRESKA: prevodjenje jezgra"; say "ISHOD_JEZGRO_RACUNAR=NEUSPEH"; exit 1; }
W="$(grep -c -i warning "$OUT/prevodjenje-jezgra.log" || true)"; say "PREVODJENJE_JEZGRA_UPOZORENJA=$W"; [ "$W" = "0" ] || { cat "$OUT/prevodjenje-jezgra.log"; FAIL=1; }
M="models/PP-OCRv5_mobile_det.ort models/latin_PP-OCRv5_mobile_rec.ort models/cyrillic_PP-OCRv5_mobile_rec.ort"
gzip -dc functests/images/sr-cyr-mixed-nis_L1.madg.gz > build/proba.madg
say "-- provere gresaka, otkazivanja, isteka vremena i memorije"
build/ocrcli selftest $M build/proba.madg > "$OUT/selftest.txt" 2>&1; code=$?
sed 's/^/   /' "$OUT/selftest.txt" | tee -a "$R"
[ "$code" = "0" ] && say "OCENA_JEZGRO_PROVERE=OK" || { say "OCENA_JEZGRO_PROVERE=NEUSPEH"; FAIL=1; }
say "-- sve probne slike"
bash scripts/functest.sh "$OUT/jezgro" "$PWD/build/ocrcli" | tee -a "$R"; [ "${PIPESTATUS[0]}" = "0" ] || FAIL=1
grep -h -E "^MS_TOTAL=|^PEAK_MB=" "$OUT"/jezgro/ispis/*.txt | awk -F= '{ if ($2 > m[$1]) m[$1] = $2; s[$1] += $2; n[$1]++ } END { for (k in m) printf "   %s najvise %.1f, prosek %.1f\n", k, m[k], s[k] / n[k] }' | sort | tee -a "$R"
say "-- okrenute slike (90, 180, 270 stepeni): tekst mora biti jednak uspravnom"
for k in 1 2 3; do
  EXTRA="okreni=$k" bash scripts/functest.sh "$OUT/okrenuto-$k" "$PWD/build/ocrcli" > /dev/null || FAIL=1
  python3 functests/compare.py "$OUT/okrenuto-$k" "okrenuto $k" > "$OUT/okrenuto-$k.txt" 2>&1; c=$?
  say "OKRENUTO_${k}x90=$(grep -h '^ISHOD_POREDJENJA' "$OUT/okrenuto-$k.txt" | cut -d= -f2) (slika uspravljenih: $(grep -l -E '^ROTATION=(90|180|270)$' "$OUT/okrenuto-$k"/ispis/*.txt | wc -l | tr -d ' ') od $(ls "$OUT/okrenuto-$k"/ispis/*.txt | wc -l | tr -d ' '))"
  [ "$c" = "0" ] || FAIL=1
done
say "-- detekcija po trakama (manje memorije): tacnost i najvece zauzece, samo kao merenje"
EXTRA="traka=480" bash scripts/functest.sh "$OUT/traka-480" "$PWD/build/ocrcli" > /dev/null || FAIL=1
python3 functests/compare.py "$OUT/traka-480" "traka 480" > "$OUT/traka-480.txt" 2>&1 || true
say "TRAKA_480: $(grep -h '^sve' "$OUT/traka-480.txt" | tail -1 | tr -s ' ')"
grep -h -E "^PEAK_MB=" "$OUT"/traka-480/ispis/*.txt | awk -F= '{ if ($2 > m) m = $2; s += $2; n++ } END { printf "   TRAKA_480 PEAK_MB najvise %.1f, prosek %.1f\n", m, s / n }' | tee -a "$R"
say "-- nedostatak memorije: svako zauzimanje u jezgru redom ne uspeva (uz proveru gresaka memorije)"
if gcc -std=c11 -O1 -g -DMADOCR_FAULT_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Icore -I"$O/include" core/madocr.c tools/ocrcli.c -o build/ocrcli-fault -L"$O/lib" -lonnxruntime -lm -pthread -Wl,-rpath,"$O/lib" 2> "$OUT/prevodjenje-fault.log"; then
  gzip -dc functests/images/list-mesovito-u-redu_L0.madg.gz > build/fault.madg
  ASAN_OPTIONS=detect_leaks=1 build/ocrcli-fault faulttest $M build/fault.madg > "$OUT/faulttest.txt" 2>&1; code=$?
  grep -h -E "^FAULT" "$OUT/faulttest.txt" | sed 's/^/   /' | tee -a "$R"
  [ "$code" = "0" ] && say "OCENA_NEDOSTATAK_MEMORIJE=OK" || { say "OCENA_NEDOSTATAK_MEMORIJE=NEUSPEH"; tail -20 "$OUT/faulttest.txt"; FAIL=1; }
  ASAN_OPTIONS=detect_leaks=1 build/ocrcli-fault selftest $M build/proba.madg > "$OUT/selftest-asan.txt" 2>&1; code=$?
  [ "$code" = "0" ] && ! grep -q -E "ERROR: |runtime error" "$OUT/selftest-asan.txt" && say "OCENA_PROVERA_GRESAKA_MEMORIJE=OK" || { say "OCENA_PROVERA_GRESAKA_MEMORIJE=NEUSPEH"; tail -20 "$OUT/selftest-asan.txt"; FAIL=1; }
else say "OCENA_NEDOSTATAK_MEMORIJE=NIJE_IZVRSENO (prevodilac na ovom racunaru nema proveru gresaka memorije)"; fi
say "-- JNI sloj na racunaru"
if [ -n "$JAVA" ] && [ -x "$JAVA/bin/javac" ]; then
  mkdir -p build/classes
  "$JAVA/bin/javac" --release 8 -Xlint:all -Xlint:-options -Werror -d build/classes core/java/app/mojautodnevnik/ocrcore/*.java 2>&1 | tee -a "$R"
  gcc -std=c11 -O2 -Wall -Wextra -fPIC -shared -Icore -I"$O/include" -I"$JAVA/include" -I"$JAVA/include/linux" core/madocr.c core/jni/madocr_jni.c -o build/libmadocr.so -L"$O/lib" -lonnxruntime -lm -Wl,--no-undefined 2> "$OUT/prevodjenje-jni.log" || { cat "$OUT/prevodjenje-jni.log"; FAIL=1; }
  say "PREVODJENJE_JNI_UPOZORENJA=$(grep -c -i warning "$OUT/prevodjenje-jni.log" || true)"
  "$JAVA/bin/java" -cp build/classes app.mojautodnevnik.ocrcore.MadOcrJniTest "$(ls "$O"/lib/libonnxruntime.so.1.* | head -1)" build/libmadocr.so $M build/proba.madg "$OUT/jni-tekst.txt" > "$OUT/jni.txt" 2>&1; code=$?
  sed 's/^/   /' "$OUT/jni.txt" | tee -a "$R"
  if [ "$code" = "0" ] && cmp -s "$OUT/jni-tekst.txt" "$OUT/jezgro/tekst/sr-cyr-mixed-nis_L1.txt"; then say "OCENA_JNI=OK (tekst preko JNI jednak tekstu programa)"; else say "OCENA_JNI=NEUSPEH"; FAIL=1; fi
else say "OCENA_JNI=NIJE_IZVRSENO (na ovom racunaru nema Jave; JNI se proverava na x86_64 racunaru i u emulatoru)"; fi
[ "$FAIL" = "0" ] && say "ISHOD_JEZGRO_RACUNAR=USPEH" || say "ISHOD_JEZGRO_RACUNAR=NEUSPEH"
exit $FAIL
