#!/bin/bash
# Zajednicko jezgro na iOS-u: povezivanje sa smanjenom bibliotekom (uredjaj arm64 i simulator, najnizi iOS 15.0)
# i izvrsavanje nad svim probnim slikama u iOS simulatoru. Biblioteka je ona iz pokretanja ort-ios-minimal #2
# (ne gradi se ponovo), proverena po SHA-256 pre upotrebe.
#   scripts/ios-core.sh <fascikla sa onnxruntime.xcframework> <fascikla rezultata>
set -uo pipefail
cd "$(dirname "$0")/.."
FW="$1/onnxruntime.xcframework"; OUT="$2"; mkdir -p "$OUT" build; case "$OUT" in /*) ;; *) OUT="$PWD/$OUT";; esac
R="$OUT/05-jezgro-ios.txt"; : > "$R"; say() { echo "$@" | tee -a "$R"; }
HOST_ARCH="$(uname -m)"; [ "$HOST_ARCH" = "arm64" ] || HOST_ARCH=x86_64
say "== Jezgro na iOS-u: $(xcodebuild -version | tr '\n' ' '), racunar $(uname -m)"
link_one() { # oznaka sdk cilj biblioteka zaglavlja
  tag="$1"; sysroot="$(xcrun --sdk "$2" --show-sdk-path)"
  xcrun clang -target "$3" -isysroot "$sysroot" -std=c11 -Os -Wall -Wextra -Icore -I"$5" core/madocr.c tools/ocrcli.c "$4" -lc++ -framework Foundation -framework CoreFoundation \
    -Wl,-dead_strip -o "build/ocrcli-$tag" 2> "$OUT/jezgro-povezivanje-$tag.log" || { cat "$OUT/jezgro-povezivanje-$tag.log"; say "GRESKA: povezivanje jezgra ($tag)"; return 1; }
  w="$(grep -c -i warning "$OUT/jezgro-povezivanje-$tag.log" || true)"; say "JEZGRO_LINK_${tag}_UPOZORENJA=$w"; [ "$w" = "0" ] || { cat "$OUT/jezgro-povezivanje-$tag.log"; return 1; }
  cp "build/ocrcli-$tag" "build/ocrcli-$tag.stripped"; xcrun strip -x "build/ocrcli-$tag.stripped" 2>/dev/null
  say "JEZGRO_LINK_${tag}_PROGRAM_BAJTOVA=$(stat -f%z "build/ocrcli-$tag")"; say "JEZGRO_LINK_${tag}_BEZ_SIMBOLA_BAJTOVA=$(stat -f%z "build/ocrcli-$tag.stripped")"
  xcrun otool -l "build/ocrcli-$tag" | grep -A4 LC_BUILD_VERSION | grep -E "platform|minos" | sed 's/^/   /' | tee -a "$R"
  xcrun otool -l "build/ocrcli-$tag" | grep -A4 LC_BUILD_VERSION | grep -q "minos 15.0" || { say "GRESKA: program ($tag) ne navodi minos 15.0"; return 1; }
  if xcrun nm -u "build/ocrcli-$tag" | awk '{print $NF}' | grep -E "^_(socket|connect|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom)$|NSURLSession|NSURLConnection"; then say "GRESKA: program ($tag) uvozi mrezne funkcije"; return 1; fi
  say "JEZGRO_LINK_${tag}=OK"
}
link_one uredjaj iphoneos arm64-apple-ios15.0 "$FW/ios-arm64/onnxruntime.framework/onnxruntime" "$FW/ios-arm64/onnxruntime.framework/Headers" || { say "ISHOD_JEZGRO_IOS=NEUSPEH"; exit 1; }
link_one simulator iphonesimulator "$HOST_ARCH-apple-ios15.0-simulator" "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/onnxruntime" "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/Headers" || { say "ISHOD_JEZGRO_IOS=NEUSPEH"; exit 1; }

PICK="$(xcrun simctl list -j runtimes devicetypes | python3 -c '
import json, sys
d = json.load(sys.stdin)
rts = [r for r in d["runtimes"] if r.get("isAvailable") and r["identifier"].startswith("com.apple.CoreSimulator.SimRuntime.iOS")]
if not rts: sys.exit(0)
r = sorted(rts, key=lambda r: [int(x) for x in r["version"].split(".")])[-1]
types = [t["identifier"] for t in r.get("supportedDeviceTypes", []) if t.get("productFamily") == "iPhone"] or [t["identifier"] for t in d["devicetypes"] if "iPhone" in t["name"]]
print(r["identifier"], r["version"], types[-1])
')"
[ -n "$PICK" ] || { say "SIMULATOR=NEDOSTUPAN"; say "ISHOD_JEZGRO_IOS=POVEZANO_NIJE_IZVRSENO"; exit 1; }
set -- $PICK
say "== Simulator: iOS $2 ($1), $3"
UDID="$(xcrun simctl create madocr-proba "$3" "$1")" && xcrun simctl boot "$UDID" >> "$R" 2>&1 && xcrun simctl bootstatus "$UDID" -b > "$OUT/simulator-pokretanje.txt" 2>&1 || { say "SIMULATOR=GRESKA_PRI_POKRETANJU"; say "ISHOD_JEZGRO_IOS=POVEZANO_NIJE_IZVRSENO"; exit 1; }
FAIL=0; ROOT="$PWD"; M="$ROOT/models/PP-OCRv5_mobile_det.ort $ROOT/models/latin_PP-OCRv5_mobile_rec.ort $ROOT/models/cyrillic_PP-OCRv5_mobile_rec.ort"
gzip -dc functests/images/sr-cyr-mixed-nis_L1.madg.gz > build/proba.madg
say "-- provere gresaka, otkazivanja, isteka vremena i memorije"
xcrun simctl spawn "$UDID" "$ROOT/build/ocrcli-simulator" selftest $M "$ROOT/build/proba.madg" > "$OUT/selftest-ios.txt" 2>&1; code=$?
sed 's/^/   /' "$OUT/selftest-ios.txt" | tee -a "$R"
[ "$code" = "0" ] && say "OCENA_JEZGRO_PROVERE=OK" || { say "OCENA_JEZGRO_PROVERE=NEUSPEH"; FAIL=1; }
say "-- sve probne slike"
bash scripts/functest.sh "$OUT/jezgro" xcrun simctl spawn "$UDID" "$ROOT/build/ocrcli-simulator" | tee -a "$R"; [ "${PIPESTATUS[0]}" = "0" ] || FAIL=1
grep -h -E "^MS_TOTAL=|^PEAK_MB=" "$OUT"/jezgro/ispis/*.txt | awk -F= '{ if ($2 > m[$1]) m[$1] = $2; s[$1] += $2; n[$1]++ } END { for (k in m) printf "   %s najvise %.1f, prosek %.1f\n", k, m[k], s[k] / n[k] }' | sort | tee -a "$R"
xcrun simctl shutdown "$UDID" >/dev/null 2>&1; xcrun simctl delete "$UDID" >/dev/null 2>&1
[ "$FAIL" = "0" ] && say "ISHOD_JEZGRO_IOS=USPEH" || say "ISHOD_JEZGRO_IOS=NEUSPEH"
exit $FAIL
