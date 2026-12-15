#!/bin/bash
# Provere Android biblioteke jedne arhitekture. Ako ijedna provera ne prodje, posao se prekida (nista se ne prikriva).
#   scripts/android-libcheck.sh <abi> <libonnxruntime.so> <CMakeCache.txt> <NDK> <izlazna fascikla>
set -euo pipefail
ABI="$1"; SO="$2"; CACHE="$3"; NDK="$4"; OUT="$5"; mkdir -p "$OUT"
BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"; RE="$BIN/llvm-readelf"; NM="$BIN/llvm-nm"
ALLOWED="libc.so libdl.so liblog.so libm.so"
case "$ABI" in arm64-v8a) MACH="AArch64" ;; armeabi-v7a) MACH="ARM" ;; x86_64) MACH="X86-64" ;; x86) MACH="Intel 80386" ;; *) echo "GRESKA: arhitektura"; exit 1 ;; esac
{
  echo "== Provere biblioteke: $ABI"
  "$RE" -h "$SO" | grep -E "Class|Machine|Type" | sed 's/^ */   /'
  "$RE" -h "$SO" | grep -q "Machine:.*$MACH" || { echo "GRESKA: biblioteka nije za $ABI"; exit 1; }
  echo "ARHITEKTURA_$ABI=OK"

  echo "-- zavisnosti (dozvoljene: $ALLOWED)"
  for n in $("$RE" -d "$SO" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'); do
    case " $ALLOWED " in *" $n "*) echo "   $n" ;; *) echo "GRESKA: nedozvoljena zavisnost $n"; exit 1 ;; esac
  done
  echo "ZAVISNOSTI_$ABI=OK"

  echo "-- najnizi Android (zapis u biblioteci)"
  API="$(python3 - "$SO" <<'P'
import sys, struct
d = open(sys.argv[1], "rb").read(); i = d.find(b"Android\x00")
# beleska: namesz(4) descsz(4) type(4) "Android\0" api(4)
print(struct.unpack("<I", d[i + 8:i + 12])[0] if i >= 12 and struct.unpack("<III", d[i - 12:i]) [0] == 8 else -1)
P
)"
  echo "   API $API"; [ "$API" = "24" ] || { echo "GRESKA: biblioteka ne navodi API 24 (Android 7.0)"; exit 1; }
  echo "NAJNIZI_ANDROID_$ABI=API_24"

  echo "-- poravnanje delova koji se ucitavaju (16 KB = 0x4000)"
  "$RE" -lW "$SO" | awk '$1=="LOAD"{print "   LOAD poravnanje " $NF}'
  BAD="$("$RE" -lW "$SO" | awk '$1=="LOAD"{print $NF}' | python3 -c "import sys; print(sum(1 for l in sys.stdin if int(l,16) < 0x4000))")"
  [ "$BAD" = "0" ] || { echo "GRESKA: deo biblioteke nije poravnat na 16 KB"; exit 1; }
  echo "PORAVNANJE_16KB_$ABI=OK"

  echo "-- zastite"
  if "$RE" -d "$SO" | grep -q TEXTREL; then echo "GRESKA: biblioteka ima TEXTREL"; exit 1; fi
  "$RE" -lW "$SO" | awk '$1=="GNU_STACK"{print "   GNU_STACK " $(NF-1)}'
  if "$RE" -lW "$SO" | awk '$1=="GNU_STACK"' | grep -q "RWE"; then echo "GRESKA: izvrsiv stek"; exit 1; fi
  "$RE" -lW "$SO" | grep -q GNU_RELRO && echo "   GNU_RELRO ima"
  echo "ZASTITE_$ABI=OK"

  echo "-- uvezene funkcije"
  "$NM" -D --undefined-only "$SO" | awk '{print $NF}' | sed 's/@.*//' | sort -u > "$OUT/uvezene-funkcije-$ABI.txt"
  echo "   ukupno $(wc -l < "$OUT/uvezene-funkcije-$ABI.txt")"
  if grep -E "^(Ort|_ZN11onnxruntime|_ZNK11onnxruntime)" "$OUT/uvezene-funkcije-$ABI.txt"; then echo "GRESKA: nedefinisani sopstveni simboli"; exit 1; fi
  echo "NEDEFINISANI_SOPSTVENI_SIMBOLI_$ABI=nema"
  if grep -E "^(socket|connect|getaddrinfo|gethostbyname|gethostbyname2|send|sendto|sendmsg|recv|recvfrom|recvmsg|bind|listen|accept|curl_.*|SSL_.*)$" "$OUT/uvezene-funkcije-$ABI.txt"; then echo "GRESKA: biblioteka uvozi mrezne funkcije"; exit 1; fi
  echo "MREZNE_FUNKCIJE_$ABI=nema"
  if grep -E "^(fork|vfork|execv|execve|execvp|system|popen|posix_spawn)$" "$OUT/uvezene-funkcije-$ABI.txt"; then echo "GRESKA: biblioteka pokrece procese"; exit 1; fi
  echo "POKRETANJE_PROCESA_$ABI=nema"
  echo "   ucitavanje drugih biblioteka (dlopen/dlsym): $(grep -c -E "^(dlopen|dlsym|android_dlopen_ext)$" "$OUT/uvezene-funkcije-$ABI.txt" || true) (evidentira se, nije greska)"
  "$NM" -D --defined-only "$SO" | grep -q " OrtGetApiBase" || { echo "GRESKA: biblioteka ne izvozi OrtGetApiBase"; exit 1; }
  echo "   izvezenih simbola: $("$NM" -D --defined-only "$SO" | wc -l)"

  echo "-- telemetrija i obim izgradnje (CMakeCache.txt izgradnje)"
  grep -E "^onnxruntime_(USE_TELEMETRY|MINIMAL_BUILD|DISABLE_EXCEPTIONS|DISABLE_RTTI|DISABLE_ML_OPS|REDUCED_OPS_BUILD)[:=]|^CMAKE_BUILD_TYPE|^ANDROID_PLATFORM|^CMAKE_SYSTEM_VERSION|^ANDROID_ABI" "$CACHE" | sed 's/^/   /'
  grep -q "^onnxruntime_USE_TELEMETRY:BOOL=OFF" "$CACHE" || { echo "GRESKA: telemetrija nije iskljucena"; exit 1; }
  echo "TELEMETRIJA_$ABI=ISKLJUCENA"
  if strings -a "$SO" | grep -i -E "https?://[a-z0-9.-]*(microsoft|visualstudio|applicationinsights|aria)" ; then echo "GRESKA: adresa za slanje podataka u biblioteci"; exit 1; fi
  echo "ADRESE_ZA_SLANJE_PODATAKA_$ABI=nema"

  echo "-- velicina i kontrolni zbir"
  B="$(stat -c %s "$SO")"; Z="$(gzip -9 -c "$SO" | wc -c)"
  echo "BAJTOVA_$ABI=$B"; echo "SAZETO_BAJTOVA_$ABI=$Z"; echo "SHA256_$ABI=$(sha256sum "$SO" | cut -d' ' -f1)"
  echo "PROVERA_BIBLIOTEKE_$ABI=OK"
} 2>&1 | tee "$OUT/provere-biblioteke-$ABI.txt"
