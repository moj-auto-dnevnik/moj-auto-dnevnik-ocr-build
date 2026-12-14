#!/bin/bash
# Povezivanje probnog programa sa bibliotekom (uredjaj arm64 i simulator), bez potpisivanja i bez koda aplikacije.
# Meri velicinu povezanog programa i doprinos biblioteke (razlika prema istom programu bez biblioteke).
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-results}"; mkdir -p "$OUT" build
FW=lib/onnxruntime.xcframework
HOST_ARCH="$(uname -m)"; [ "$HOST_ARCH" = "arm64" ] || HOST_ARCH=x86_64
size_of() { stat -f%z "$1"; }

link_one() { # oznaka sdk cilj arhitektura biblioteka zaglavlja
  tag="$1"; sdk="$2"; target="$3"; arch="$4"; lib="$5"; hdr="$6"
  sysroot="$(xcrun --sdk "$sdk" --show-sdk-path)"
  common="-target $target -isysroot $sysroot -Os -Wall -Wextra"
  echo "-- $tag: cilj $target, SDK $(xcrun --sdk "$sdk" --show-sdk-version)"
  # prevodjenje (upozorenja prevodioca posebno, da se ne mesaju sa upozorenjima povezivanja)
  xcrun clang $common -DNO_ORT -c probe/ortprobe.c -o "build/stub-$tag.o" 2> "$OUT/compile-$tag.log" \
    && xcrun clang $common -I"$hdr" -c probe/ortprobe.c -o "build/ortprobe-$tag.o" 2>> "$OUT/compile-$tag.log" \
    || { echo "GRESKA: prevodjenje ($tag) nije uspelo"; cat "$OUT/compile-$tag.log"; exit 1; }
  echo "PREVODJENJE_${tag}_UPOZORENJA=$(grep -c -i 'warning' "$OUT/compile-$tag.log" || true)"
  # isti program bez biblioteke (osnova za racunanje doprinosa)
  xcrun clang $common "build/stub-$tag.o" -Wl,-dead_strip -o "build/stub-$tag" 2> "$OUT/link-stub-$tag.log" \
    || { echo "GRESKA: povezivanje osnove ($tag) nije uspelo"; cat "$OUT/link-stub-$tag.log"; exit 1; }
  # program sa bibliotekom; uklanjanje nekoriscenog koda kao u izdanju aplikacije
  xcrun clang $common "build/ortprobe-$tag.o" "$lib" -lc++ -framework Foundation -framework CoreFoundation \
    -Wl,-dead_strip -Wl,-map,"$OUT/link-map-$tag.txt" -o "build/ortprobe-$tag" 2> "$OUT/link-$tag.log" \
    || { echo "GRESKA: povezivanje ($tag) nije uspelo"; cat "$OUT/link-$tag.log"; exit 1; }
  warn="$(grep -c -i 'warning' "$OUT/link-$tag.log" || true)"
  echo "LINK_${tag}_UPOZORENJA=$warn"; [ "$warn" = "0" ] || cat "$OUT/link-$tag.log"
  cp "build/ortprobe-$tag" "build/ortprobe-$tag.stripped"; xcrun strip -x "build/ortprobe-$tag.stripped" 2>/dev/null
  cp "build/stub-$tag" "build/stub-$tag.stripped"; xcrun strip -x "build/stub-$tag.stripped" 2>/dev/null
  a="$(size_of "build/ortprobe-$tag")"; b="$(size_of "build/stub-$tag")"
  as="$(size_of "build/ortprobe-$tag.stripped")"; bs="$(size_of "build/stub-$tag.stripped")"
  echo "LINK_${tag}_PROGRAM_BAJTOVA=$a"
  echo "LINK_${tag}_PROGRAM_BEZ_BIBLIOTEKE_BAJTOVA=$b"
  echo "LINK_${tag}_DOPRINOS_BIBLIOTEKE_BAJTOVA=$((a - b))"
  echo "LINK_${tag}_DOPRINOS_BEZ_SIMBOLA_BAJTOVA=$((as - bs))"
  echo "LINK_${tag}_STATICKA_ARHIVA_BAJTOVA=$(size_of "$lib")"
  xcrun size -m "build/ortprobe-$tag" | grep -E "Segment|total" | sed "s/^/   /"
  echo "   platforma i najniza verzija sistema u povezanom programu:"
  xcrun otool -l "build/ortprobe-$tag" | grep -A4 LC_BUILD_VERSION | grep -E "platform|minos|sdk" | sed "s/^/   /"
  if ! xcrun otool -l "build/ortprobe-$tag" | grep -A4 LC_BUILD_VERSION | grep -q "minos 15.0"; then echo "GRESKA: povezani program ($tag) ne navodi minos 15.0"; exit 1; fi
  echo "   sistemske biblioteke:"; xcrun otool -L "build/ortprobe-$tag" | tail -n +2 | sed "s/^/   /"
  xcrun nm -u "build/ortprobe-$tag" | awk '{print $NF}' | sort -u > "$OUT/uvezene-funkcije-$tag.txt"
  if grep -E "^_(socket|connect|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|curl_.*|SSL_.*|CFHTTP.*|CFURL.*|nw_.*)$|NSURLSession|NSURLConnection" "$OUT/uvezene-funkcije-$tag.txt"; then
    echo "GRESKA: povezani program ($tag) uvozi mrezne funkcije"; exit 1
  fi
  echo "LINK_${tag}_MREZNE_FUNKCIJE=nema"
  echo "LINK_${tag}=OK"; echo
}

{
  echo "== Alat"; xcodebuild -version; xcrun clang --version | head -1; echo "Racunar: $(uname -m), macOS $(sw_vers -productVersion)"; echo
  echo "== Povezivanje"
  link_one uredjaj iphoneos arm64-apple-ios15.0 arm64 \
    "$FW/ios-arm64/onnxruntime.framework/onnxruntime" "$FW/ios-arm64/onnxruntime.framework/Headers"
  link_one simulator iphonesimulator "$HOST_ARCH-apple-ios15.0-simulator" "$HOST_ARCH" \
    "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/onnxruntime" "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/Headers"
  echo "POVEZIVANJE=OK"
} 2>&1 | tee "$OUT/02-povezivanje.txt"
