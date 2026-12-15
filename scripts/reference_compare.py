"""Referentno poredjenje sa ZVANICNOM bibliotekom onnxruntime 1.32.0 na procesoru ovog racunara (ARM ili x86_64).
Isti modeli (.ort), isti ulazi, jedna nit. Tolerancija 1e-5 se ne menja; svako odstupanje se ispisuje.
   python scripts/reference_compare.py <izlazna fascikla>
Poredi izlaz zvanicne biblioteke na ovom procesoru sa:
  a) referencom sa x86_64 racunara (testdata/*_ref.bin),
  b) izlazom smanjene biblioteke iz iOS simulatora (testdata/ios-run2/*.bin; pokretanje ort-ios-minimal #2,
     isti bajtovi sa Xcode 26.6 i 16.4).
Izlazni kod: 0 = tekst i maska detekcije isti u svim poredjenjima; 2 = razlika u tekstu ili maski; 1 = greska."""
import sys, os, json, platform, hashlib
import numpy as np
import onnxruntime as ort
OUT = sys.argv[1]; os.makedirs(OUT, exist_ok=True)
TOL = 1e-5
CASES = [("det", "PP-OCRv5_mobile_det.ort", (1, 3, 640, 480)), ("latin", "latin_PP-OCRv5_mobile_rec.ort", (1, 3, 48, 320)), ("cyrillic", "cyrillic_PP-OCRv5_mobile_rec.ort", (1, 3, 48, 320))]
LEVELS = [("ukljuceno_sve", ort.GraphOptimizationLevel.ORT_ENABLE_ALL), ("iskljuceno", ort.GraphOptimizationLevel.ORT_DISABLE_ALL)]
def dict_of(name): return [""] + open(f"testdata/dict_{name}.txt", encoding="utf8").read().split("\n") + [" "]
def decode(p, chars):
    idx = p[0].argmax(1); out = []; prev = 0
    for i in idx:
        if i != prev and i != 0: out.append(chars[i])
        prev = i
    return "".join(out)
def run(model, x, level):
    so = ort.SessionOptions(); so.intra_op_num_threads = 1; so.inter_op_num_threads = 1; so.graph_optimization_level = level
    s = ort.InferenceSession("models/" + model, so, providers=["CPUExecutionProvider"])
    return s.run(None, {s.get_inputs()[0].name: x})[0].astype(np.float32)
def compare(tag, a, b, key):
    d = np.abs(a.astype(np.float64) - b.astype(np.float64)); over = int((d > TOL).sum())
    if key == "det":
        mism = int(((a > 0.3) != (b > 0.3)).sum()); units = a.size; what = "maska_prag_0.3"
        near = float(np.abs(np.concatenate([a.ravel(), b.ravel()]) - 0.3).min())
        extra = f"NAJBLIZE_PRAGU_0.3={near:.3e}"
    else:
        mism = int((a[0].argmax(1) != b[0].argmax(1)).sum()); units = a.shape[1]; what = "znak_po_koraku"
        ch = dict_of(key); ta, tb = decode(a, ch), decode(b, ch)
        extra = f"TEKST_A={ta}\nTEKST_B={tb}\nTEKST_ISTI={int(ta == tb)}"
        if ta != tb: mism = max(mism, 1)
    print(f"-- {tag}\nMAX_ABS_DIFF={d.max():.3e}\nMEAN_ABS_DIFF={d.mean():.3e}\nVALUES={a.size}\nVALUES_OVER_TOL={over}\nCOMPARE={what}\nSTRUCT_UNITS={units}\nSTRUCT_MISMATCH={mism}\n{extra}")
    print("OCENA=" + ("NEUSPEH_RAZLIKA_U_TEKSTU_ILI_MASKI" if mism else "ODSTUPANJE_IZNAD_TOLERANCIJE (tekst/maska isti)" if d.max() > TOL else "U_TOLERANCIJI"))
    return mism, d.max() > TOL
def main():
    cpu = ""
    try:
        for ln in open("/proc/cpuinfo"):
            if ln.lower().startswith(("model name", "features", "flags", "cpu part", "cpu implementer")) and ln.split(":")[0].strip() not in cpu: cpu += "   " + ln.strip()[:400] + "\n"
    except OSError: pass
    print(f"== Racunar\nARHITEKTURA={platform.machine()}\nSISTEM={platform.platform()}\nPYTHON={platform.python_version()}\nONNXRUNTIME={ort.__version__}\nNUMPY={np.__version__}\nNITI=1\nTOLERANCIJA={TOL:.0e}\n{cpu}")
    hard = soft = 0
    for key, model, shape in CASES:
        x = np.fromfile(f"testdata/{key}_input.bin", dtype=np.float32).reshape(shape)
        ref = np.fromfile(f"testdata/{key}_ref.bin", dtype=np.float32); ios = np.fromfile(f"testdata/ios-run2/{key}.bin", dtype=np.float32)
        outs = {}
        for lname, level in LEVELS:
            y = run(model, x, level); outs[lname] = y; y.tofile(f"{OUT}/{key}-{platform.machine()}-{lname}.bin")
            print(f"\n== {key}: zvanicna biblioteka na {platform.machine()}, optimizacija grafa {lname}\nIZLAZ_SHA256={hashlib.sha256(y.tobytes()).hexdigest()}\nOBLIK={'x'.join(map(str, y.shape))}")
        y = outs["ukljuceno_sve"]; ref = ref.reshape(y.shape); ios = ios.reshape(y.shape)
        for tag, a, b in [(f"{key}: zvanicna {platform.machine()} (A) prema referenci x86_64 (B)", y, ref),
                          (f"{key}: smanjena biblioteka u iOS simulatoru arm64 (A) prema zvanicnoj {platform.machine()} (B)", ios, y),
                          (f"{key}: smanjena biblioteka u iOS simulatoru arm64 (A) prema referenci x86_64 (B) - ranije izmereno", ios, ref),
                          (f"{key}: zvanicna {platform.machine()}, optimizacija ukljucena (A) prema iskljucenoj (B)", y, outs["iskljuceno"])]:
            m, s = compare(tag, a, b, key); hard += m; soft += int(s)
    print(f"\nPOREDJENJA_SA_RAZLIKOM_U_TEKSTU_ILI_MASKI={hard}\nPOREDJENJA_IZNAD_TOLERANCIJE={soft}")
    print("ISHOD_REFERENTNOG_POREDJENJA=" + ("NEUSPEH" if hard else "USPEH_UZ_ODSTUPANJE_IZNAD_1e-5" if soft else "USPEH"))
    sys.exit(2 if hard else 0)
main()
