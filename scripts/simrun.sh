#!/bin/bash
# Pokretanje probnog programa u iOS simulatoru: tri modela, poredjenje sa referentnim izlazima, odbijanje ONNX-a.
#   scripts/simrun.sh <fascikla-rezultata> <najnoviji|15>
set -uo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-results}"; WANT="${2:-najnoviji}"; mkdir -p "$OUT/izlazi"
ROOT="$PWD"; BIN="$ROOT/build/ortprobe-simulator"
REPORT="$OUT/03-simulator-ios-$WANT.txt"; : > "$REPORT"
say() { echo "$@" | tee -a "$REPORT"; }
[ -x "$BIN" ] || { say "GRESKA: probni program nije izgradjen ($BIN)"; exit 1; }

xcrun simctl list runtimes > "$OUT/simulator-sistemi-$WANT.txt" 2>&1
PICK="$(xcrun simctl list -j runtimes devicetypes | WANT="$WANT" python3 -c '
import json, os, sys
d = json.load(sys.stdin); want = os.environ["WANT"]
rts = [r for r in d["runtimes"] if r.get("isAvailable") and r.get("platform", "iOS") == "iOS" and r["identifier"].startswith("com.apple.CoreSimulator.SimRuntime.iOS")]
key = lambda r: [int(x) for x in r["version"].split(".")]
if want == "15": rts = [r for r in rts if r["version"].startswith("15.")]
if not rts: sys.exit(0)
r = sorted(rts, key=key)[-1]
types = [t["identifier"] for t in r.get("supportedDeviceTypes", []) if t.get("productFamily") == "iPhone"]
if not types: types = [t["identifier"] for t in d["devicetypes"] if "iPhone" in t["name"]]
print(r["identifier"], r["version"], types[-1])
')"
if [ -z "$PICK" ]; then
  say "SIMULATOR_IOS_${WANT}=NEDOSTUPAN"
  say "Na ovom racunaru nema instaliranog iOS simulatora trazene verzije ($WANT). Spisak je u simulator-sistemi-$WANT.txt."
  exit 10
fi
set -- $PICK; RUNTIME="$1"; VERSION="$2"; DEVTYPE="$3"
say "== Simulator: iOS $VERSION ($RUNTIME), $DEVTYPE, racunar $(uname -m)"
UDID="$(xcrun simctl create "ort-proba-$WANT" "$DEVTYPE" "$RUNTIME")" || { say "SIMULATOR_IOS_${WANT}=GRESKA_PRI_PRAVLJENJU"; exit 11; }
xcrun simctl boot "$UDID" >> "$REPORT" 2>&1
xcrun simctl bootstatus "$UDID" -b > "$OUT/simulator-pokretanje-$WANT.txt" 2>&1 || { say "SIMULATOR_IOS_${WANT}=GRESKA_PRI_POKRETANJU"; tail -5 "$OUT/simulator-pokretanje-$WANT.txt" | tee -a "$REPORT"; exit 11; }
say "SIMULATOR_IOS_${WANT}=POKRENUT"
say "SIMULATOR_VERZIJA=$VERSION"
say

HARD=0; OVER=0
run_case() { # ime model N C H W
  name="$1"; model="$2"
  say "-- $name"
  xcrun simctl spawn "$UDID" "$BIN" run "$name" "$ROOT/models/$model" "$ROOT/testdata/${name}_input.bin" "$ROOT/testdata/${name}_ref.bin" \
    "$3" "$4" "$5" "$6" "$ROOT/$OUT/izlazi/${name}-ios$WANT.bin" > "$OUT/izlazi/${name}-ios$WANT.txt" 2> "$OUT/izlazi/${name}-ios$WANT.err"
  code=$?
  sed "s/^/   /" "$OUT/izlazi/${name}-ios$WANT.txt" | tee -a "$REPORT"
  [ -s "$OUT/izlazi/${name}-ios$WANT.err" ] && { say "   (ispis gresaka:)"; sed "s/^/   /" "$OUT/izlazi/${name}-ios$WANT.err" | tail -20 | tee -a "$REPORT"; }
  say "   IZLAZNI_KOD=$code"
  if [ "$code" != "0" ]; then say "   OCENA_$name=NEUSPEH"; HARD=1
  elif grep -q "^DIFF_OVER_TOL=1" "$OUT/izlazi/${name}-ios$WANT.txt"; then say "   OCENA_$name=ODSTUPANJE_IZNAD_TOLERANCIJE (tekst/maska isti; trazi obrazlozenje)"; OVER=1
  else say "   OCENA_$name=U_TOLERANCIJI"; fi
  say
}
run_case det PP-OCRv5_mobile_det.ort 1 3 640 480
run_case latin latin_PP-OCRv5_mobile_rec.ort 1 3 48 320
run_case cyrillic cyrillic_PP-OCRv5_mobile_rec.ort 1 3 48 320

say "-- sva tri modela ucitana odjednom (memorija)"
xcrun simctl spawn "$UDID" "$BIN" loadall "$ROOT/models/PP-OCRv5_mobile_det.ort" "$ROOT/models/latin_PP-OCRv5_mobile_rec.ort" "$ROOT/models/cyrillic_PP-OCRv5_mobile_rec.ort" > "$OUT/izlazi/loadall-ios$WANT.txt" 2>&1
code=$?
sed "s/^/   /" "$OUT/izlazi/loadall-ios$WANT.txt" | tee -a "$REPORT"
say "   IZLAZNI_KOD=$code"; [ "$code" = "0" ] || { say "   OCENA_loadall=NEUSPEH"; HARD=1; }
say

say "-- odbijanje obicnog ONNX formata"
xcrun simctl spawn "$UDID" "$BIN" reject "$ROOT/testdata/PP-OCRv5_mobile_det.onnx" > "$OUT/izlazi/reject-ios$WANT.txt" 2> "$OUT/izlazi/reject-ios$WANT.err"
code=$?
sed "s/^/   /" "$OUT/izlazi/reject-ios$WANT.txt" | tee -a "$REPORT"
[ -s "$OUT/izlazi/reject-ios$WANT.err" ] && { say "   (ispis gresaka:)"; sed "s/^/   /" "$OUT/izlazi/reject-ios$WANT.err" | tail -20 | tee -a "$REPORT"; }
say "   IZLAZNI_KOD=$code"
if [ "$code" = "0" ] && grep -q "^REJECTED=1" "$OUT/izlazi/reject-ios$WANT.txt"; then say "   OCENA_ONNX=ODBIJEN_PORUKOM"
elif [ "$code" = "3" ] || grep -q "^REJECTED=0" "$OUT/izlazi/reject-ios$WANT.txt"; then say "   OCENA_ONNX=PRIHVACEN (NEUSPEH)"; HARD=1
else say "   OCENA_ONNX=ODBIJEN_PREKIDOM_PROCESA (model nije ucitan, ali je proces prekinut; vazno za ugradnju)"; fi
say

xcrun simctl shutdown "$UDID" >/dev/null 2>&1; xcrun simctl delete "$UDID" >/dev/null 2>&1
if [ "$HARD" = "1" ]; then say "ISHOD_IOS_${WANT}=NEUSPEH"; exit 1; fi
if [ "$OVER" = "1" ]; then say "ISHOD_IOS_${WANT}=USPEH_UZ_ODSTUPANJE_IZNAD_1e-5"; else say "ISHOD_IOS_${WANT}=USPEH"; fi
exit 0
