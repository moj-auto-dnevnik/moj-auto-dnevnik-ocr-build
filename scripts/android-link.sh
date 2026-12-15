#!/bin/bash
# Povezivanje probnih programa i JNI sloja sa Android bibliotekom jedne arhitekture (NDK, najnizi sistem Android 7.0 = API 24).
# Ovo potvrdjuje POVEZIVANJE; izvrsavanje modela potvrdjuje samo proba u emulatoru (x86, x86_64) ili na telefonu (arm).
#   scripts/android-link.sh <abi> <fascikla sa libonnxruntime.so> <fascikla zaglavlja> <NDK> <izlazna fascikla>
set -euo pipefail
cd "$(dirname "$0")/.."
ABI="$1"; LIBDIR="$2"; HDR="$3"; NDK="$4"; OUT="$5"; mkdir -p "$OUT"
case "$ABI" in
  arm64-v8a) T=aarch64-linux-android24 ;; armeabi-v7a) T=armv7a-linux-androideabi24 ;;
  x86_64) T=x86_64-linux-android24 ;; x86) T=i686-linux-android24 ;; *) echo "GRESKA: nepoznata arhitektura $ABI"; exit 1 ;;
esac
BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"; CC="$BIN/clang --target=$T"
JNI_INC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/include"
COMMON="-Os -Wall -Wextra -fPIC -fstack-protector-strong -D_FORTIFY_SOURCE=2 -I$HDR -Icore"
LD="-L$LIBDIR -lonnxruntime -lm -Wl,-z,max-page-size=16384 -Wl,-z,relro -Wl,-z,now -Wl,--no-undefined -Wl,--fatal-warnings"
LOG="$OUT/povezivanje-$ABI.log"; : > "$LOG"
{
  echo "== $ABI ($T), $($BIN/clang --version | head -1)"
  $CC $COMMON -std=c11 -pie probe/ortprobe.c $LD -o "$OUT/ortprobe" 2>> "$LOG"
  $CC $COMMON -std=c11 -pie core/madocr.c tools/ocrcli.c $LD -o "$OUT/ocrcli" 2>> "$LOG"
  $CC $COMMON -std=c11 -shared -I"$JNI_INC" core/madocr.c core/jni/madocr_jni.c $LD -Wl,-soname,libmadocr.so -o "$OUT/libmadocr.so" 2>> "$LOG"
  W="$(grep -c -i -E "warning|error" "$LOG" || true)"
  echo "POVEZIVANJE_${ABI}_UPOZORENJA=$W"; [ "$W" = "0" ] || { cat "$LOG"; echo "GRESKA: povezivanje ima upozorenja"; exit 1; }
  "$BIN/llvm-strip" --strip-unneeded "$OUT/libmadocr.so" "$OUT/ortprobe" "$OUT/ocrcli"
  for f in ortprobe ocrcli libmadocr.so; do
    echo "POVEZANO_${ABI}_$f=$(stat -c %s "$OUT/$f") bajtova, zavisi od: $("$BIN/llvm-readelf" -d "$OUT/$f" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')"
  done
  for n in $("$BIN/llvm-readelf" -d "$OUT/libmadocr.so" | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'); do
    case " libonnxruntime.so libc.so libm.so libdl.so " in *" $n "*) ;; *) echo "GRESKA: libmadocr.so zavisi od nedozvoljene biblioteke $n"; exit 1 ;; esac
  done
  if "$BIN/llvm-nm" -D --undefined-only "$OUT/libmadocr.so" | awk '{print $NF}' | grep -E "^(socket|connect|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|fopen|open|dlopen)$"; then echo "GRESKA: JNI sloj i jezgro uvoze mrezne ili fajl funkcije"; exit 1; fi
  echo "JEZGRO_${ABI}_MREZA_I_FAJLOVI=nema (jezgro ne otvara ni mrezu ni fajlove)"
  echo "JEZGRO_${ABI}_BAJTOVA=$(stat -c %s "$OUT/libmadocr.so")"
  echo "JEZGRO_${ABI}_SHA256=$(sha256sum "$OUT/libmadocr.so" | cut -d' ' -f1)"
  echo "POVEZIVANJE_${ABI}=OK"
} 2>&1 | tee "$OUT/povezivanje-$ABI.txt"
