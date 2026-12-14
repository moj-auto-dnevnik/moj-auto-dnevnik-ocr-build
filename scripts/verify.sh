#!/bin/bash
# Provera SHA-256: biblioteka (ZIP iz izgradnje #1 i svih 35 fajlova), tri modela, probni ulazi i referentni izlazi.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-results}"; mkdir -p "$OUT"
{
  echo "== SHA-256: biblioteka, modeli, probni podaci (SHA256SUMS)"
  shasum -a 256 -c SHA256SUMS
  echo
  echo "== SHA-256 zakljucan i u workflow fajlu (mora biti isti)"
  check() { # putanja ocekivano
    got="$(shasum -a 256 "$1" | cut -d' ' -f1)"
    if [ "$got" = "$2" ]; then echo "OK  $1"; else echo "GRESKA  $1: $got umesto $2"; exit 1; fi
  }
  check artifacts/onnxruntime-ios15-minimal.zip "$EXPECT_LIB_ZIP"
  check models/PP-OCRv5_mobile_det.ort "$EXPECT_DET"
  check models/latin_PP-OCRv5_mobile_rec.ort "$EXPECT_LATIN"
  check models/cyrillic_PP-OCRv5_mobile_rec.ort "$EXPECT_CYRILLIC"
  echo
  echo "== Raspakivanje biblioteke i provera svih fajlova (sha256-fajlovi.txt iz izgradnje #1)"
  rm -rf lib && mkdir lib && unzip -q artifacts/onnxruntime-ios15-minimal.zip -d lib
  (cd lib && shasum -a 256 -c ../artifacts/sha256-fajlovi.txt) | tee "$OUT/sha256-biblioteka-fajlovi.txt" | tail -3
  n_ok="$(grep -c ': OK$' "$OUT/sha256-biblioteka-fajlovi.txt" || true)"
  n_all="$(find lib -type f | wc -l | tr -d ' ')"
  echo "Fajlova u biblioteci: $n_all, potvrdjeno: $n_ok"
  if [ "$n_ok" != "35" ] || [ "$n_all" != "35" ]; then echo "GRESKA: ocekivano 35 fajlova"; exit 1; fi
  echo "SHA256_PROVERA=OK"
} 2>&1 | tee "$OUT/01-sha256.txt"
