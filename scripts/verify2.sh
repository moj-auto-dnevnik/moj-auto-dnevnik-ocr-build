#!/bin/bash
# Provera SHA-256 svih fajlova probe pre bilo kog koraka (modeli, probni podaci, jezgro, skripte, probne slike,
# ocekivani tekst, licence). Ako ijedan fajl ne odgovara, posao se prekida.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-results}"; mkdir -p "$OUT"
{
  echo "== SHA-256: modeli i probni podaci (SHA256SUMS)"
  shasum -a 256 -c SHA256SUMS
  echo "== SHA-256: jezgro, skripte, probne slike, ocekivani tekst, licence (SHA256SUMS-PROBA2)"
  shasum -a 256 -c SHA256SUMS-PROBA2 > "$OUT/sha256-proba2.txt" || { grep -v ': OK$' "$OUT/sha256-proba2.txt"; echo "GRESKA: fajl probe ne odgovara spisku"; exit 1; }
  echo "Potvrdjeno fajlova: $(grep -c ': OK$' "$OUT/sha256-proba2.txt") od $(wc -l < SHA256SUMS-PROBA2 | tr -d ' ')"
  echo "SHA256_PROVERA=OK"
} 2>&1 | tee "$OUT/01-sha256.txt"
