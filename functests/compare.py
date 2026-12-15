"""Poredjenje procitanog teksta (samo standardna biblioteka Pythona).
   python3 functests/compare.py <fascikla sa tekst/*.txt> <oznaka> [--write-expected]
1) TEHNICKA ISPRAVNOST: tekst mora biti jednak ocekivanom (functests/expected/<ime>.txt), koji je dobijen istim
   jezgrom na racunaru. Razlika znaci da platforma racuna drugacije - ne govori o tacnosti citanja.
2) TACNOST CITANJA: udeo pogresnih znakova prema tacnom tekstu slike (functests/truth.json). Ovo je merilo
   modela i jezgra, isto na svim platformama ako je 1) ispunjeno.
Izlazni kod: 0 sve jednako ocekivanom; 3 ima razlika (ispisane su, ne skrivaju se); 1 nedostaju fajlovi."""
import sys, os, json, re
HERE = os.path.dirname(os.path.abspath(__file__))
def rows(path):
    out = {}
    for ln in open(path, encoding="utf8").read().split("\n"):
        if not ln: continue
        r, _src, text = ln.split("\t", 2); out.setdefault(int(r), []).append(text)
    return [" ".join(out[k]) for k in sorted(out)]
def lev(a, b):
    p = list(range(len(b) + 1))
    for i in range(1, len(a) + 1):
        c = [i]
        for j in range(1, len(b) + 1): c.append(min(p[j] + 1, c[j - 1] + 1, p[j - 1] + (a[i - 1] != b[j - 1])))
        p = c
    return p[len(b)]
norm = lambda s: re.sub(r"\s+", " ", re.sub(r"[=\-_.·•*]{3,}", " ", s)).strip()
def cer(truth, got):
    got = [g for g in map(norm, got) if g]; err = n = 0
    for t in map(norm, truth):
        if not t: continue
        n += len(t); err += min([len(t)] + [lev(t, g) for g in got])
    return err, n
def main():
    d, tag = sys.argv[1], sys.argv[2]; write = "--write-expected" in sys.argv
    meta = json.load(open(HERE + "/truth.json", encoding="utf8")); missing = diff_files = diff_lines = 0
    groups = {}; clean_diff = 0; report = []
    for m in meta:
        p = f"{d}/tekst/{m['name']}.txt"
        if not os.path.exists(p): missing += 1; report.append(f"NEDOSTAJE {m['name']}"); continue
        raw = open(p, encoding="utf8").read()
        ep = f"{HERE}/expected/{m['name']}.txt"
        if write: os.makedirs(HERE + "/expected", exist_ok=True); open(ep, "w", encoding="utf8", newline="\n").write(raw)
        exp = open(ep, encoding="utf8").read()
        if raw != exp:
            a, b = exp.split("\n"), raw.split("\n"); nd = sum(1 for x, y in zip(a, b) if x != y) + abs(len(a) - len(b))
            diff_files += 1; diff_lines += nd; clean_diff += m["level"] == 0
            report.append(f"RAZLIKA {m['name']}: {nd} redova")
            for x, y in zip(a, b):
                if x != y: report.append(f"   ocekivano: {x}\n   dobijeno:  {y}")
        e, n = cer(m["lines"], rows(p))
        kind = "racuni" if m["truth"] else "listovi"
        for key in (f"sve", f"{kind} / kvalitet L{m['level']}", f"pismo {m['script']}" if m["truth"] else None, f"jezik racuna {m['lang']}" if m["truth"] else None, m["id"] if not m["truth"] else None):
            if key: g = groups.setdefault(key, [0, 0, 0]); g[0] += e; g[1] += n; g[2] += 1
    print(f"== {tag}: tehnicka ispravnost (jednako ocekivanom tekstu jezgra)")
    print(f"SLIKA={len(meta)}\nNEDOSTAJE={missing}\nSLIKA_SA_RAZLIKOM={diff_files}\nREDOVA_SA_RAZLIKOM={diff_lines}\nCISTIH_SLIKA_SA_RAZLIKOM={clean_diff}")
    for r in report: print(r)
    print(f"\n== {tag}: tacnost citanja prema tacnom tekstu (udeo pogresnih znakova; manje je bolje)")
    for k in sorted(groups): e, n, c = groups[k]; print(f"{k:34s} slika {c:2d}  pogresnih znakova {100.0 * e / max(n, 1):5.2f} %  ({e}/{n})")
    if missing: print("ISHOD_POREDJENJA=NEDOSTAJU_FAJLOVI"); sys.exit(1)
    if diff_files: print("ISHOD_POREDJENJA=RAZLIKE" + ("_I_NA_CISTIM_SLIKAMA" if clean_diff else "_SAMO_NA_OSTECENIM_SLIKAMA")); sys.exit(3)
    print("ISHOD_POREDJENJA=JEDNAKO"); sys.exit(0)
main()
