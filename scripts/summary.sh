#!/bin/bash
# Zbirni pregled: najvazniji redovi iz svih rezultata na jednom mestu (i u pregledu pokretanja na GitHub-u).
cd "$(dirname "$0")/.."
OUT="${1:-results}"; LABEL="${2:-}"; mkdir -p "$OUT"
S="$OUT/00-zbirno.txt"
{
  echo "ZBIRNI PREGLED - $LABEL - $(date -u '+%Y-%m-%d %H:%M UTC')"
  [ -f "$OUT/00-xcode.txt" ] && cat "$OUT/00-xcode.txt"
  echo
  echo "[1] SHA-256, zakrpa i provere izgradnje"; grep -h -E "^SHA256_PROVERA|^Fajlova|^BIBLIOTEKA_|^PATCH_SHA256|^ORT_COMMIT|^ZAKRPA_I_PROVERE|GRESKA" "$OUT/01-sha256.txt" 2>/dev/null || echo "nije izvrseno"
  echo
  echo "[2] Povezivanje i velicine"; grep -h -E "^LINK_|^PREVODJENJE_|^POVEZIVANJE|GRESKA|minos|platform" "$OUT/02-povezivanje.txt" 2>/dev/null || echo "nije izvrseno"
  for f in "$OUT"/03-simulator-ios-*.txt; do
    [ -f "$f" ] || continue
    echo; echo "[3] $(basename "$f")"
    grep -h -E "Simulator:|^SIMULATOR_|^-- |ORT_VERSION|LOAD_MS|RUN_|FOOTPRINT_|LOADALL_|PEAK_MB|MAX_ABS_DIFF|MEAN_ABS_DIFF|VALUES_OVER_TOL|STRUCT_MISMATCH|REJECT|OCENA_|ISHOD_|OGRANICENJE|ERROR" "$f"
  done
  ls "$OUT"/03-simulator-ios-*.txt >/dev/null 2>&1 || { echo; echo "[3] Simulator: nije izvrseno (modeli nisu pokrenuti, merenja nema)"; }
  echo
  echo "Napomena: ako deo [3] postoji, vremena i memorija izmereni su u simulatoru na Mac racunaru; nisu merenja na iPhone-u."
  echo "Simulator iOS 15.x nije dostupan na GitHub racunarima; rad na iOS 15.x ostaje za fizicku proveru (najniza verzija ostaje 15.0)."
} > "$S" 2>&1
cat "$S"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then { echo '```'; cat "$S"; echo '```'; } >> "$GITHUB_STEP_SUMMARY"; fi
exit 0
