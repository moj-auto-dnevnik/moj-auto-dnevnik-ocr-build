#!/bin/bash
# Zbirni pregled: najvazniji redovi iz svih rezultata na jednom mestu (i u pregledu pokretanja na GitHub-u).
cd "$(dirname "$0")/.."
OUT="${1:-results}"; LABEL="${2:-}"; mkdir -p "$OUT"
S="$OUT/00-zbirno.txt"
{
  echo "ZBIRNI PREGLED - $LABEL - $(date -u '+%Y-%m-%d %H:%M UTC')"
  [ -f "$OUT/00-xcode.txt" ] && cat "$OUT/00-xcode.txt"
  echo
  echo "[1] SHA-256"; grep -h -E "^SHA256_PROVERA|^Fajlova|GRESKA" "$OUT/01-sha256.txt" 2>/dev/null || echo "nije izvrseno"
  echo
  echo "[2] Povezivanje i velicine"; grep -h -E "^LINK_|^PREVODJENJE_|^POVEZIVANJE|GRESKA|minos|platform" "$OUT/02-povezivanje.txt" 2>/dev/null || echo "nije izvrseno"
  for f in "$OUT"/03-simulator-ios-*.txt; do
    [ -f "$f" ] || continue
    echo; echo "[3] $(basename "$f")"
    grep -h -E "Simulator:|^SIMULATOR_|^-- |ORT_VERSION|LOAD_MS|RUN_|FOOTPRINT_|LOADALL_|PEAK_MB|MAX_ABS_DIFF|MEAN_ABS_DIFF|VALUES_OVER_TOL|STRUCT_MISMATCH|REJECT|OCENA_|ISHOD_|OGRANICENJE|ERROR" "$f"
  done
  if [ -f "$OUT/04-ios15-preuzimanje.txt" ]; then echo; echo "[4] Preuzimanje simulatora iOS 15.5 (kraj zapisa)"; tail -12 "$OUT/04-ios15-preuzimanje.txt"; fi
  echo
  echo "Napomena: vremena i memorija izmereni su u simulatoru na Mac racunaru; nisu merenja na iPhone-u."
} > "$S" 2>&1
cat "$S"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then { echo '```'; cat "$S"; echo '```'; } >> "$GITHUB_STEP_SUMMARY"; fi
exit 0
