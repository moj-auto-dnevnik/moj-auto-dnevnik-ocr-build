"""Pravi probne ulaze i referentne izlaze na racunaru (zvanicni onnxruntime 1.32.0, x86_64, jedna nit).
Sadrzaj slike je izmisljen (nije pravi racun). Pokrece se samo pri pripremi; CI ga ne koristi."""
import sys, json, hashlib, yaml
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import onnxruntime as ort

MODELS, PD, OUT, FONT = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
f20, f26 = ImageFont.truetype(FONT, 20), ImageFont.truetype(FONT, 30)

# 1) detekcija: izmisljen racun 480 x 640, oba pisma
W, H = 480, 640
img = Image.new("RGB", (W, H), (250, 250, 247)); d = ImageDraw.Draw(img)
lines = ["PROBNA PUMPA d.o.o.", "ПРОБНА ПУМПА Београд", "EVRO DIZEL /L", "45,32 L x 198,00 RSD/L", "Укупан износ: 8.973,36",
         "Skupaj EUR 61,50", "Вкупно МКД 3.780,00", "Datum: 14.12.2026. 13:40", "ПФР време: 14.12.2026.", "Hvala na poseti! Čćšžđ"]
for i, t in enumerate(lines): d.text((24, 30 + i * 58), t, font=f20, fill=(20, 20, 20))
a = np.asarray(img, dtype=np.float32)[:, :, ::-1] / 255.0
a = (a - np.array([0.485, 0.456, 0.406], dtype=np.float32)) / np.array([0.229, 0.224, 0.225], dtype=np.float32)
det_in = np.ascontiguousarray(a.transpose(2, 0, 1)[None]).astype(np.float32)

# 2) prepoznavanje: jedan red po pismu, 48 x 320
def line(text):
    im = Image.new("RGB", (320, 48), (250, 250, 247)); ImageDraw.Draw(im).text((6, 5), text, font=f26, fill=(20, 20, 20))
    b = np.asarray(im, dtype=np.float32)[:, :, ::-1] / 255.0
    return np.ascontiguousarray(((b - 0.5) / 0.5).transpose(2, 0, 1)[None]).astype(np.float32), im
lat_text, cyr_text = "Čaj 45,32 L žđšć", "Укупно Ђ 8.973,36"
lat_in, lat_im = line(lat_text); cyr_in, cyr_im = line(cyr_text)
img.save(f"{OUT}/det_input.png"); lat_im.save(f"{OUT}/latin_input.png"); cyr_im.save(f"{OUT}/cyrillic_input.png")

def run(model, x):
    so = ort.SessionOptions(); so.intra_op_num_threads = 1; so.inter_op_num_threads = 1
    s = ort.InferenceSession(model, so, providers=["CPUExecutionProvider"])
    return s.run(None, {s.get_inputs()[0].name: x})[0]
def dict_of(name):
    y = yaml.safe_load(open(f"{PD}/{name}/inference.yml", encoding="utf8"))
    return [""] + [str(c) for c in y["PostProcess"]["character_dict"]] + [" "]
def decode(p, chars):
    idx = p[0].argmax(1); out = []; prev = -1
    for i in idx:
        if i != prev and i != 0: out.append(chars[i])
        prev = i
    return "".join(out)

info = {"onnxruntime": ort.__version__, "threads": 1, "cases": {}}
for key, model, x, text in [("det", "PP-OCRv5_mobile_det", det_in, None), ("latin", "latin_PP-OCRv5_mobile_rec", lat_in, lat_text), ("cyrillic", "cyrillic_PP-OCRv5_mobile_rec", cyr_in, cyr_text)]:
    y = run(f"{MODELS}/{model}.ort", x).astype(np.float32)
    x.tofile(f"{OUT}/{key}_input.bin"); y.tofile(f"{OUT}/{key}_ref.bin")
    c = {"model": model + ".ort", "input_shape": list(x.shape), "output_shape": list(y.shape),
         "input_sha256": hashlib.sha256(x.tobytes()).hexdigest(), "ref_sha256": hashlib.sha256(y.tobytes()).hexdigest(),
         "ref_min": float(y.min()), "ref_max": float(y.max())}
    if text is None: c["pixels_over_0.3"] = int((y > 0.3).sum())
    else: c["rendered_text"] = text; c["decoded_text"] = decode(y, dict_of(model))
    info["cases"][key] = c
json.dump(info, open(f"{OUT}/reference.json", "w", encoding="utf8"), ensure_ascii=False, indent=1)
print(json.dumps(info, ensure_ascii=False, indent=1))
