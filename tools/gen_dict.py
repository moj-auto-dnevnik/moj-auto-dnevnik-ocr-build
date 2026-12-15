"""Pravi core/madocr_dict.h iz zvanicnih inference.yml fajlova modela (spisak znakova) i SHA-256 modela.
   python tools/gen_dict.py <latin inference.yml> <cyrillic inference.yml> <models dir> > core/madocr_dict.h"""
import sys, hashlib, yaml
def esc(s): return "".join("\\%03o" % b for b in s.encode("utf8"))
def table(name, path):
    y = yaml.safe_load(open(path, encoding="utf8"))
    d = [""] + [str(c) for c in y["PostProcess"]["character_dict"]] + [" "]
    out = ["static const char* const %s[] = {" % name]
    for i in range(0, len(d), 12): out.append("  " + ",".join('"%s"' % esc(c) for c in d[i:i + 12]) + ",")
    out.append("};"); out.append("#define %s_N %d" % (name, len(d)))
    return "\n".join(out), hashlib.sha256(open(path, "rb").read()).hexdigest()
lat, hl = table("MADOCR_DICT_LATIN", sys.argv[1]); cyr, hc = table("MADOCR_DICT_CYRILLIC", sys.argv[2])
sha = lambda n: hashlib.sha256(open(sys.argv[3] + "/" + n, "rb").read()).hexdigest()
print("/* GENERISANO (tools/gen_dict.py) - ne menjati rucno.\n * Spisak znakova: PaddlePaddle PP-OCRv5 (Apache 2.0), inference.yml\n *   latin    SHA-256 %s\n *   cyrillic SHA-256 %s\n * Indeks 0 je prazan znak (CTC), poslednji je razmak. */" % (hl, hc))
print(lat); print(cyr)
print('#define MADOCR_SHA_DET "%s"\n#define MADOCR_SHA_LATIN "%s"\n#define MADOCR_SHA_CYRILLIC "%s"' % (sha("PP-OCRv5_mobile_det.ort"), sha("latin_PP-OCRv5_mobile_rec.ort"), sha("cyrillic_PP-OCRv5_mobile_rec.ort")))
