#!/bin/bash
# Provere izgradjene biblioteke pre nego sto se koristi: nedefinisani interni simboli, tri ispravljene funkcije,
# mrezne funkcije, najniza verzija sistema, tabele izuzetaka i probno povezivanje (uredjaj i simulator).
#   scripts/libcheck.sh <putanja-do-onnxruntime.xcframework> <fascikla-rezultata>
# Nista se ne prikriva: nema -undefined, nema -U, probni program ne definise funkcije biblioteke.
set -euo pipefail
cd "$(dirname "$0")/.."
FW="$1"; OUT="$2"; mkdir -p "$OUT" build
DEV="$FW/ios-arm64/onnxruntime.framework/onnxruntime"
SIM="$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/onnxruntime"
IOS_TARGET="${IOS_TARGET:-15.0}"
NET='^_(socket|connect|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|curl_.*|SSL_.*|CFHTTP.*|CFURL.*|nw_.*)$|NSURLSession|NSURLConnection'
FIXED="__ZN13OrtInteropAPI31ReleaseExternalResourceImporterEP27OrtExternalResourceImporter
__ZN13OrtInteropAPI27ReleaseExternalMemoryHandleEP23OrtExternalMemoryHandle
__ZN13OrtInteropAPI30ReleaseExternalSemaphoreHandleEP26OrtExternalSemaphoreHandle"
size_of() { stat -f%z "$1"; }

{
  FAIL=0
  check_slice() { # oznaka biblioteka arhitektura obavezan-minos(da/ne)
    tag="$1"; lib="$2"; arch="$3"; strict="$4"
    # biblioteka za uredjaj ima jednu arhitekturu (bez -arch); biblioteka za simulator ima dve
    AF=""; OF=""; if [ -n "$arch" ]; then AF="-arch $arch"; OF="--arch=$arch"; fi
    echo "-- $tag"
    test -f "$lib" || { echo "GRESKA: nema biblioteke $lib"; FAIL=1; return 0; }
    xcrun nm $AF "$lib" > "build/nm-$tag.txt" 2> "build/nm-$tag.err" || true
    xcrun nm $AF -u "$lib" 2>/dev/null | awk 'NF{print $NF}' | grep -v ':$' | sort -u > "$OUT/uvezene-funkcije-$tag.txt" || true
    echo "NEDEFINISANI_${tag}_UKUPNO=$(wc -l < "$OUT/uvezene-funkcije-$tag.txt" | tr -d ' ')"
    if [ ! -s "$OUT/uvezene-funkcije-$tag.txt" ]; then echo "GRESKA: spisak uvezenih funkcija ($tag) je prazan - provera nije izvrsena"; FAIL=1; fi
    # 1) nijedan nedefinisan simbol ne sme pripadati samoj biblioteci
    if grep -E 'Ort|onnxruntime' "$OUT/uvezene-funkcije-$tag.txt" > "build/interni-$tag.txt"; then
      echo "GRESKA: nedefinisani interni simboli ($tag):"; sed 's/^/   /' "build/interni-$tag.txt"; FAIL=1
    else echo "NEDEFINISANI_INTERNI_${tag}=nema"; fi
    # 2) tri ispravljene funkcije moraju biti definisane u biblioteci
    for s in $FIXED; do
      if grep -E " [TtSs] $s\$" "build/nm-$tag.txt" > /dev/null; then echo "DEFINISANA_${tag} $s"
      else echo "GRESKA: funkcija nije definisana ($tag): $s"; FAIL=1; fi
    done
    echo "FUNKCIJA_OrtInteropAPI_DEFINISANO_${tag}=$(grep -c -E ' [TtSs] __ZN13OrtInteropAPI' "build/nm-$tag.txt" || true) (ocekivano 14)"
    # 3) mrezne funkcije
    if grep -E "$NET" "$OUT/uvezene-funkcije-$tag.txt"; then echo "GRESKA: biblioteka ($tag) uvozi mrezne funkcije"; FAIL=1
    else echo "MREZNE_FUNKCIJE_${tag}=nema"; fi
    # 4) najniza verzija sistema
    xcrun otool $AF -l "$lib" > "build/otool-$tag.txt" 2>/dev/null || true
    minos="$(grep -E '^ +minos' "build/otool-$tag.txt" | sort | uniq -c | tr -s ' ' | tr '\n' ';' || true)"
    echo "MINOS_${tag}=${minos:-nije procitano}"
    if grep -E '^ +minos' "build/otool-$tag.txt" | grep -v -E "minos $IOS_TARGET\$" > /dev/null; then
      if [ "$strict" = "da" ]; then echo "GRESKA: biblioteka ($tag) trazi drugaciju najnizu verziju sistema od $IOS_TARGET"; FAIL=1
      else echo "UPOZORENJE: biblioteka ($tag) navodi drugaciju najnizu verziju sistema od $IOS_TARGET"; fi
    fi
    # 5) oznaka koja dozvoljava izbacivanje nekoriscenog koda (samo evidencija)
    flags="$(xcrun otool $AF -hv "$lib" 2>/dev/null | tail -1 || true)"
    case "$flags" in *SUBSECTIONS_VIA_SYMBOLS*) echo "OZNAKA_SUBSECTIONS_VIA_SYMBOLS_${tag}=ima";; *) echo "OZNAKA_SUBSECTIONS_VIA_SYMBOLS_${tag}=nema";; esac
    # 6) tabele izuzetaka: broj, velicina i funkcije kojima pripadaju (samo evidencija)
    echo "TABELE_IZUZETAKA_${tag}_BROJ=$(grep -c 'GCC_except_table' "build/nm-$tag.txt" || true)"
    xcrun size $AF -m "$lib" 2>/dev/null | grep -E '__text|__gcc_except_tab|__compact_unwind|__eh_frame|^total' | sed 's/^[[:space:]]*/   /' || true
    xcrun objdump --macho $OF --unwind-info "$lib" > "build/unwind-$tag.txt" 2>/dev/null || true
    awk '/start:/{s=$NF} /LSDA:/{print s}' "build/unwind-$tag.txt" | xcrun c++filt > "$OUT/tabele-izuzetaka-$tag.txt" 2>/dev/null || true
    echo "TABELE_IZUZETAKA_${tag}_FUNKCIJA=$(wc -l < "$OUT/tabele-izuzetaka-$tag.txt" | tr -d ' ') (spisak: tabele-izuzetaka-$tag.txt)"
    echo
  }

  link_test() { # oznaka sdk cilj biblioteka zaglavlja
    tag="$1"; sdk="$2"; target="$3"; lib="$4"; hdr="$5"
    sysroot="$(xcrun --sdk "$sdk" --show-sdk-path)"
    echo "-- probno povezivanje $tag: cilj $target, SDK $(xcrun --sdk "$sdk" --show-sdk-version)"
    if xcrun clang -target "$target" -isysroot "$sysroot" -Os -Wall -Wextra -I"$hdr" probe/linktest.c "$lib" \
        -lc++ -framework Foundation -framework CoreFoundation -Wl,-dead_strip -o "build/linktest-$tag" 2> "$OUT/probno-povezivanje-$tag.log"; then
      echo "PROBNO_POVEZIVANJE_${tag}_UPOZORENJA=$(grep -c -i 'warning' "$OUT/probno-povezivanje-$tag.log" || true)"
      echo "PROBNO_POVEZIVANJE_${tag}_PROGRAM_BAJTOVA=$(size_of "build/linktest-$tag")"
      echo "PROBNO_POVEZIVANJE_${tag}=OK"
    else
      echo "GRESKA: probno povezivanje ($tag) nije uspelo:"; sed 's/^/   /' "$OUT/probno-povezivanje-$tag.log" | tail -40; FAIL=1
    fi
    echo
  }

  echo "== Alat"; xcodebuild -version; xcrun clang --version | head -1; echo
  echo "== Simboli, mreza, najniza verzija sistema, tabele izuzetaka"
  check_slice uredjaj-arm64 "$DEV" "" da
  check_slice simulator-arm64 "$SIM" arm64 ne
  check_slice simulator-x86_64 "$SIM" x86_64 ne
  echo "== Probno povezivanje (bez -undefined i -U; probni program ne definise funkcije biblioteke)"
  link_test uredjaj-arm64 iphoneos "arm64-apple-ios$IOS_TARGET" "$DEV" "$FW/ios-arm64/onnxruntime.framework/Headers"
  link_test simulator-arm64 iphonesimulator "arm64-apple-ios$IOS_TARGET-simulator" "$SIM" "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/Headers"
  link_test simulator-x86_64 iphonesimulator "x86_64-apple-ios$IOS_TARGET-simulator" "$SIM" "$FW/ios-arm64_x86_64-simulator/onnxruntime.framework/Headers"
  if [ "$FAIL" != "0" ]; then echo "PROVERA_BIBLIOTEKE=NEUSPEH"; exit 1; fi
  echo "PROVERA_BIBLIOTEKE=OK"
} 2>&1 | tee "$OUT/provere-biblioteke.txt"
