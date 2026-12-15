#!/bin/bash
# Izgradnja smanjene ONNX Runtime biblioteke za jednu Android arhitekturu (samo biblioteka, ne aplikacija).
# Ista podesavanja kao u izdvojenoj probi od 15.12.2026: najnizi sistem Android 7.0 (API 24), 29 operacija, bez
# telemetrije, bez izuzetaka i RTTI, samo procesor. Promenljive okruzenja racunara se uklanjaju pre izgradnje
# (uzrok ranije zavisnosti libpthread.so.0 u x86_64).
#   scripts/android-build.sh <abi> <izvor ONNX Runtime> <NDK> <fascikla izgradnje>
set -euo pipefail
ABI="$1"; SRC="$(cd "$2" && pwd)"; NDK="$(cd "$3" && pwd)"; BUILD="$4"; ROOT="$(cd "$(dirname "$0")/.." && pwd)"
unset LIBRARY_PATH CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LDFLAGS CFLAGS CXXFLAGS LD_LIBRARY_PATH || true
mkdir -p "$BUILD" "$ROOT/build/sdk"
python "$SRC/tools/ci_build/build.py" \
  --build_dir "$BUILD" --config MinSizeRel \
  --android --android_abi "$ABI" --android_api 24 \
  --android_ndk_path "$NDK" --android_sdk_path "$ROOT/build/sdk" \
  --minimal_build --include_ops_by_config "$ROOT/required_operators_and_types.config" --enable_reduced_operator_type_support \
  --no_telemetry --disable_ml_ops --disable_exceptions --disable_rtti \
  --build_shared_lib --skip_tests --skip_submodule_sync --parallel --cmake_generator Ninja \
  --cmake_extra_defines onnxruntime_BUILD_UNIT_TESTS=OFF ${ORT_BUILD_EXTRA:-}
test -f "$BUILD/MinSizeRel/libonnxruntime.so"
echo "IZGRADNJA_$ABI=OK"
