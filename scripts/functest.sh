#!/bin/bash
# Pokrece jezgro nad svim probnim slikama na racunaru (ili u simulatoru preko prefiksa komande).
#   scripts/functest.sh <fascikla-rezultata> <komanda za ocrcli...>
# Primer: scripts/functest.sh results/host build/ocrcli
set -uo pipefail
cd "$(dirname "$0")/.."
OUT="$1"; shift; case "$OUT" in /*) ;; *) OUT="$PWD/$OUT";; esac; mkdir -p "$OUT/tekst" "$OUT/ispis" build/slike-$$
M="$PWD/models"; FAIL=0
for gz in functests/images/*.madg.gz; do
  n="$(basename "$gz" .madg.gz)"
  gzip -dc "$gz" > "build/slike-$$/$n.madg"
  "$@" run "$M/PP-OCRv5_mobile_det.ort" "$M/latin_PP-OCRv5_mobile_rec.ort" "$M/cyrillic_PP-OCRv5_mobile_rec.ort" "$PWD/build/slike-$$/$n.madg" "$OUT/tekst/$n.txt" ${EXTRA:-} > "$OUT/ispis/$n.txt" 2>&1
  code=$?
  if [ "$code" != "0" ] || ! grep -q "^RUN=OK" "$OUT/ispis/$n.txt"; then echo "GRESKA: $n (izlazni kod $code)"; tail -3 "$OUT/ispis/$n.txt"; FAIL=1; fi
  rm -f "build/slike-$$/$n.madg"
done
[ "$FAIL" = "0" ] && echo "JEZGRO_SVE_SLIKE=OBRADJENE" || echo "JEZGRO_SVE_SLIKE=NEUSPEH"
exit $FAIL
