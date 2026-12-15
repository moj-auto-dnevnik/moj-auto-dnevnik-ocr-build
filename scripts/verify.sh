#!/bin/bash
# Provera SHA-256 pre probe: biblioteka iz izgradnje (ZIP i svi fajlovi), zakrpa kojom je izgradjena,
# tri modela, probni ulazi i referentni izlazi. Ako ijedna provera ne prodje, proba se ne izvrsava.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-results}"; mkdir -p "$OUT"
DL="${LIB_DOWNLOAD_DIR:-libdl}"
{
  echo "== SHA-256: modeli i probni podaci (SHA256SUMS)"
  shasum -a 256 -c SHA256SUMS
  echo
  echo "== SHA-256 zakljucan i u workflow fajlu (mora biti isti)"
  check() { # putanja ocekivano
    got="$(shasum -a 256 "$1" | cut -d' ' -f1)"
    if [ -n "$2" ] && [ "$got" = "$2" ]; then echo "OK  $1  $got"; else echo "GRESKA  $1: $got umesto '$2'"; exit 1; fi
  }
  check models/PP-OCRv5_mobile_det.ort "$EXPECT_DET"
  check models/latin_PP-OCRv5_mobile_rec.ort "$EXPECT_LATIN"
  check models/cyrillic_PP-OCRv5_mobile_rec.ort "$EXPECT_CYRILLIC"
  check patches/onnxruntime-v1.32.0-interop-minimal-build.patch "$EXPECT_PATCH"
  echo
  echo "== Biblioteka iz izgradnje: ZIP mora imati SHA-256 koji je izgradnja prijavila"
  test -f "$DL/onnxruntime-ios15-minimal.zip" || { echo "GRESKA: artefakt izgradnje nije preuzet ($DL)"; exit 1; }
  check "$DL/onnxruntime-ios15-minimal.zip" "$EXPECT_LIB_ZIP"
  echo "BIBLIOTEKA_ZIP_SHA256=$EXPECT_LIB_ZIP"
  echo "BIBLIOTEKA_ZIP_BAJTOVA=$(stat -f%z "$DL/onnxruntime-ios15-minimal.zip")"
  echo
  echo "== Biblioteka mora biti izgradjena sa istom zakrpom (izgradnja.env i zakrpa.txt iz artefakta)"
  cat "$DL/izgradnja.env"
  grep -qx "PATCH_SHA256=$EXPECT_PATCH" "$DL/izgradnja.env" || { echo "GRESKA: biblioteka nije izgradjena sa ocekivanom zakrpom"; exit 1; }
  grep -qx "LIB_ZIP_SHA256=$EXPECT_LIB_ZIP" "$DL/izgradnja.env" || { echo "GRESKA: izgradnja.env navodi drugi ZIP"; exit 1; }
  grep -qx "ZAKRPA=PRIMENJENA" "$DL/zakrpa.txt" || { echo "GRESKA: zakrpa.txt ne potvrdjuje primenu zakrpe"; exit 1; }
  grep -qx "PROVERA_BIBLIOTEKE=OK" "$DL/provere-biblioteke.txt" || { echo "GRESKA: provere biblioteke u izgradnji nisu prosle"; exit 1; }
  echo "ZAKRPA_I_PROVERE_IZGRADNJE=OK"
  echo
  echo "== Raspakivanje biblioteke i provera svih fajlova (sha256-fajlovi.txt iz iste izgradnje)"
  rm -rf lib && mkdir lib && unzip -q "$DL/onnxruntime-ios15-minimal.zip" -d lib
  (cd lib && shasum -a 256 -c "../$DL/sha256-fajlovi.txt") | tee "$OUT/sha256-biblioteka-fajlovi.txt" | tail -3
  n_ok="$(grep -c ': OK$' "$OUT/sha256-biblioteka-fajlovi.txt" || true)"
  n_all="$(find lib -type f | wc -l | tr -d ' ')"
  n_list="$(wc -l < "$DL/sha256-fajlovi.txt" | tr -d ' ')"
  echo "Fajlova u biblioteci: $n_all, u spisku: $n_list, potvrdjeno: $n_ok"
  if [ "$n_all" = "0" ] || [ "$n_ok" != "$n_all" ] || [ "$n_list" != "$n_all" ]; then echo "GRESKA: broj fajlova se ne slaze"; exit 1; fi
  cp "$DL/izgradnja.env" "$DL/zakrpa.txt" "$DL/provere-biblioteke.txt" "$DL/merenja.txt" "$OUT/" 2>/dev/null || true
  echo "SHA256_PROVERA=OK"
} 2>&1 | tee "$OUT/01-sha256.txt"
