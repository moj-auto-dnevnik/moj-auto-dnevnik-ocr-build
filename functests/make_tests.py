"""Pravi probne slike za zajednicko OCR jezgro. Sadrzaj je IZMISLJEN (nisu pravi racuni); tacan tekst je poznat.
Pokrece se samo pri pripremi (Python + Pillow + numpy); CI koristi gotove fajlove i proverava ih po SHA-256.
   python functests/make_tests.py <izlazna fascikla>
Za svaku sliku: images/<ime>.madg.gz (sivi bajtovi, "MADG"+sirina+visina), pregled/<ime>.jpg (samo za pregled),
truth.json (tacni redovi i polja)."""
import json, random, os, sys, gzip, struct
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
OUT = sys.argv[1]; os.makedirs(OUT + "/images", exist_ok=True); os.makedirs(OUT + "/pregled", exist_ok=True)
F = {"dejavu": "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
     "liberation": "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
     "noto": "/usr/share/fonts/noto/NotoSansMono.ttf"}
COLS = 40
def lr(a, b): return a + " " * max(1, COLS - len(a) - len(b)) + b
def ce(a): return " " * max(0, (COLS - len(a)) // 2) + a
R = []
def rec(id, lang, script, font, lines, date, liters, unit, total, station):
    R.append(dict(id=id, lang=lang, script=script, font=font, lines=lines, truth=dict(date=date, liters=liters, unitPrice=unit, amount=total, station=station)))

rec("sr-cyr-mixed-nis", "sr-Cyrl", "mixed", "dejavu", [
 ce("НИС А.Д. НОВИ САД"), ce("БС Београд 12"), ce("Булевар ослобођења 45, Београд"), ce("ПИБ: 104052135"),
 ce("============ ФИСКАЛНИ РАЧУН ============"), lr("Касир:", "Марко П."), lr("ЕСИР број:", "418/2.0"), ce("-------- ПРОМЕТ ПРОДАЈА --------"),
 "Артикли", lr("Назив   Цена   Кол.", "Укупно"), "EVRO DIZEL /L (Ђ)", lr("45,32 L x 198,00 RSD/L", "8.973,36"),
 ce("----------------------------------------"), lr("Укупан износ:", "8.973,36"), lr("Платна картица:", "8.973,36"),
 ce("========================================"), lr("Ознака  Име   Стопа", "Порез"), lr("Ђ      О-ПДВ  20,00%", "1.495,56"),
 lr("ПФР време:", "12.11.2026. 14:32:05"), lr("ПФР број рачуна:", "AB12CD34-AB12CD34-5521"), lr("Бројач рачуна:", "5301/5521ПП"), ce("===== КРАЈ ФИСКАЛНОГ РАЧУНА =====")],
 "2026-11-12", 45.32, 198.00, 8973.36, "nis")
rec("sr-cyr-omv", "sr-Cyrl", "cyrillic", "liberation", [
 ce("ОМВ СРБИЈА Д.О.О."), ce("Бензинска станица Чачак"), ce("Кнеза Милоша 7, Чачак"), ce("ПИБ: 100145236"),
 ce("======== ФИСКАЛНИ РАЧУН ========"), lr("Касир:", "Јелена Ђ."), ce("------ ПРОМЕТ ПРОДАЈА ------"),
 "Артикли", "ЕВРО ДИЗЕЛ /L (Ђ)", lr("38,75 L x 201,50 РСД/L", "7.808,13"),
 lr("Укупан износ:", "7.808,13"), lr("Готовина:", "8.000,00"), lr("Повраћај:", "191,87"),
 lr("Ђ   О-ПДВ   20,00%", "1.301,36"), lr("ПФР време:", "03.10.2026. 09:15:44"), lr("ПФР број рачуна:", "XY98ZT76-XY98ZT76-1045"), ce("=== КРАЈ ФИСКАЛНОГ РАЧУНА ===")],
 "2026-10-03", 38.75, 201.50, 7808.13, "omv")
rec("sr-lat-mol", "sr", "latin", "noto", [
 ce("MOL SERBIA D.O.O."), ce("BS Niš Jug"), ce("Bulevar Nemanjića 88, Niš"), ce("PIB: 103987456"),
 ce("======== FISKALNI RAČUN ========"), lr("Kasir:", "Miloš Ž."), ce("------ PROMET PRODAJA ------"),
 "Artikli", "EVO DIZEL /L (Đ)", lr("52,10 L x 199,90 RSD/L", "10.414,79"),
 lr("Ukupan iznos:", "10.414,79"), lr("Platna kartica:", "10.414,79"),
 lr("Đ   O-PDV   20,00%", "1.735,80"), lr("PFR vreme:", "21.09.2026. 18:02:11"), lr("PFR broj računa:", "MN45OP67-MN45OP67-8891"), ce("=== KRAJ FISKALNOG RAČUNA ===")],
 "2026-09-21", 52.10, 199.90, 10414.79, "mol")
rec("hr-ina", "hr", "latin", "dejavu", [
 ce("INA - INDUSTRIJA NAFTE d.d."), ce("Maloprodajno mjesto Šibenik"), ce("Ulica Stjepana Radića 14, Šibenik"), ce("OIB: 27759560625"),
 lr("Račun br:", "4471/BP12/3"), lr("Datum:", "05.08.2026 11:47"), lr("Blagajnik:", "Željka Č."),
 ce("----------------------------------------"), "EURODIESEL CLASS PLUS", lr("41,06 L x 1,459 EUR/L", "59,91"),
 ce("----------------------------------------"), lr("UKUPNO EUR:", "59,91"), lr("Kartica:", "59,91"),
 lr("PDV 25%  Osnovica 47,93", "11,98"), "ZKI: 5f3a9c1e77b2d04a8e6f1c2b3a4d5e6f", "JIR: 9c8b7a6d-5e4f-3a2b-1c0d-9e8f7a6b5c4d", ce("Hvala na povjerenju!")],
 "2026-08-05", 41.06, 1.459, 59.91, "ina")
rec("bs-energopetrol", "bs", "latin", "liberation", [
 ce("ENERGOPETROL d.d. SARAJEVO"), ce("BP Tuzla 2"), ce("Mitra Trifunovića Uče 9, Tuzla"), ce("ID broj: 4200322570008"),
 ce("FISKALNI RAČUN"), lr("BF:", "118834"), lr("Datum:", "17.07.2026. 08:21"), lr("Kasir:", "Emina Š."),
 ce("----------------------------------------"), "EURODIZEL BAS EN590", lr("47,80 L x 2,46 KM/L", "117,59"),
 ce("----------------------------------------"), lr("UKUPNO:", "117,59"), lr("Gotovina:", "120,00"), lr("Povrat:", "2,41"),
 lr("PDV 17,00%", "17,09"), ce("Hvala na posjeti. Sretan put!")],
 "2026-07-17", 47.80, 2.46, 117.59, "energopetrol")
rec("sl-petrol", "sl", "latin", "noto", [
 ce("PETROL d.d., Ljubljana"), ce("BS Maribor Tržaška"), ce("Tržaška cesta 61, Maribor"), ce("ID za DDV: SI80267432"),
 lr("Račun št.:", "BS0461-2-88213"), lr("Datum:", "29.06.2026 16:05"), lr("Blagajnik:", "Špela Ž."),
 ce("----------------------------------------"), "Q MAX DIESEL", lr("36,44 L x 1,512 EUR/L", "55,10"),
 ce("----------------------------------------"), lr("SKUPAJ EUR:", "55,10"), lr("ZA PLAČILO:", "55,10"), lr("Plačilna kartica:", "55,10"),
 lr("DDV 22%  Osnova 45,16", "9,94"), "ZOI: a1b2c3d4e5f60718293a4b5c6d7e8f90", "EOR: 7d6c5b4a-3f2e-1d0c-9b8a-7f6e5d4c3b2a", ce("Hvala za obisk in srečno vožnjo!")],
 "2026-06-29", 36.44, 1.512, 55.10, "petrol")
rec("de-shell", "de", "latin", "dejavu", [
 ce("Shell Station Müller GmbH"), ce("Hauptstraße 112"), ce("80331 München"), ce("USt-IdNr.: DE129273398"),
 lr("Beleg-Nr.:", "0047/118/00321"), lr("Datum:", "14.05.2026 07:58"), lr("Säule:", "6"),
 ce("----------------------------------------"), "Diesel FuelSave", lr("43,27 Liter x 1,689 EUR/L", "73,08"),
 ce("----------------------------------------"), lr("Gesamtbetrag EUR:", "73,08"), lr("girocard:", "73,08"),
 lr("MwSt 19,00%  Netto 61,41", "11,67"), ce("Vielen Dank für Ihren Besuch!"), ce("Gute Fahrt wünscht Ihr Shell Team")],
 "2026-05-14", 43.27, 1.689, 73.08, "shell")
rec("at-omv", "de", "latin", "liberation", [
 ce("OMV Tankstelle Graz Süd"), ce("Triester Straße 310, 8073 Graz"), ce("UID: ATU14189108"),
 lr("Rechnung Nr.:", "2026-0098-4411"), lr("Datum:", "02.04.2026 19:22"), lr("Zapfsäule:", "3"),
 ce("----------------------------------------"), "OMV MaxxMotion Diesel", lr("50,02 L x 1,574 EUR/L", "78,73"),
 ce("----------------------------------------"), lr("SUMME EUR:", "78,73"), lr("Bankomat:", "78,73"),
 lr("USt 20%  Netto 65,61", "13,12"), ce("Danke für Ihren Einkauf!")],
 "2026-04-02", 50.02, 1.574, 78.73, "omv")
rec("en-shell", "en", "latin", "noto", [
 ce("SHELL WESTFIELD SERVICE STATION"), ce("221 Station Road, Leeds LS1 4DY"), ce("VAT No: GB 235 7632 55"),
 lr("Receipt No:", "00872-551"), lr("Date:", "18/03/2026 12:40"), lr("Pump:", "4"),
 ce("----------------------------------------"), "Unleaded FuelSave", lr("33.91 L x 1.439 GBP/L", "48.80"),
 ce("----------------------------------------"), lr("TOTAL GBP:", "48.80"), lr("Visa Debit:", "48.80"),
 lr("VAT 20.00%  Net 40.67", "8.13"), ce("Thank you for your custom"), ce("Please retain for your records")],
 "2026-03-18", 33.91, 1.439, 48.80, "shell")
rec("mk-makpetrol", "mk", "cyrillic", "dejavu", [
 ce("МАКПЕТРОЛ АД СКОПЈЕ"), ce("БС Битола 2"), ce("ул. Столарска бб, Битола"), ce("ЕДБ: 4030954100001"),
 ce("ФИСКАЛНА СМЕТКА"), lr("Број:", "0004521"), lr("Датум:", "09.02.2026 10:12"), lr("Оператор:", "Ѓорѓи Ќ."),
 ce("----------------------------------------"), "ЕУРОДИЗЕЛ БС", lr("40,15 L x 78,50 ДЕН/L", "3.152,00"),
 ce("----------------------------------------"), lr("ВКУПНО:", "3.152,00"), lr("КАРТИЧКА:", "3.152,00"),
 lr("ДДВ 18%", "480,81"), ce("Ви благодариме на довербата")],
 "2026-02-09", 40.15, 78.50, 3152.00, "makpetrol")
rec("mk-mixed-okta", "mk", "mixed", "liberation", [
 ce("OKTA АД Скопје"), ce("Бензинска станица Охрид"), ce("бул. Туристичка 50, Охрид"), ce("ЕДБ: 4030981254488"),
 ce("ФИСКАЛНА СМЕТКА"), lr("Број:", "0018873"), lr("Датум:", "26.01.2026 15:36"), lr("Оператор:", "Љупчо Џ."),
 ce("----------------------------------------"), "EVRODIZEL EKTO", lr("44,60 L x 79,00 ДЕН/L", "3.523,00"),
 ce("----------------------------------------"), lr("ВКУПНО:", "3.523,00"), lr("ВО ГОТОВО:", "3.600,00"), lr("КУСУР:", "77,00"),
 lr("ДДВ 18%", "537,41"), ce("Среќен пат!")],
 "2026-01-26", 44.60, 79.00, 3523.00, "okta")
rec("sr-mixed-lukoil", "sr", "mixed", "noto", [
 ce("LUKOIL SRBIJA AD"), ce("БС Крагујевац 3"), ce("Краља Петра I 21, Крагујевац"), ce("ПИБ: 100002057"),
 ce("======== ФИСКАЛНИ РАЧУН ========"), lr("Касир:", "Nenad Ć."), ce("------ ПРОМЕТ ПРОДАЈА ------"),
 "Артикли", "ECTO DIESEL /L (Ђ)", lr("60,00 L x 203,00 RSD/L", "12.180,00"),
 lr("Укупан износ:", "12.180,00"), lr("Platna kartica:", "12.180,00"),
 lr("Ђ   О-ПДВ   20,00%", "2.030,00"), lr("ПФР време:", "30.11.2026. 21:09:37"), lr("ПФР број рачуна:", "QW12ER34-QW12ER34-7710"), ce("=== КРАЈ ФИСКАЛНОГ РАЧУНА ===")],
 "2026-11-30", 60.00, 203.00, 12180.00, "lukoil")


# Dodatni listovi (nisu racuni): pisma u istom redu, valute, brendovi, datumi i iznosi, posebna slova.
def sheet(id, font, lines): R.append(dict(id=id, lang="-", script="mixed", font=font, lines=lines, truth=None))
sheet("list-mesovito-u-redu", "dejavu", [
 "Касир: Nenad Ć.", "НИС Petrol Šabac", "Shell Београд Žarkovo", "Укупно EUR 61,50", "OMV Ниш Čair 12", "Плаћено: Visa Đorđe",
 "Račun број 4471", "Čačak Чачак Šid Шид", "Вкупно MKD 3.780,00", "Датум: 14.12.2026 Petrol", "EVRO DIZEL Количина 45,32 L", "Skupaj Укупно Вкупно Total"])
sheet("list-valute", "liberation", [
 "8.973,36 RSD", "117,59 KM", "117,59 BAM", "61,50 EUR", "3.780,00 MKD", "3.780,00 ДЕН", "48.80 GBP", "73,08 CHF", "52,40 USD", "81,15 AUD",
 "1.245,00 CZK", "18.450 HUF", "212,30 PLN", "305,75 RON", "12.450 ALL", "1.980,00 TRY",
 "RSD 8.973,36", "EUR 61,50", "МКД 3.780,00", "8.973,36 дин.", "€ 61,50", "$ 52.40", "£ 48.80"])
sheet("list-brendovi", "noto", [
 "НИС Петрол", "NIS Petrol", "ОМВ Србија", "OMV", "МОЛ Србија", "MOL", "Макпетрол", "Makpetrol", "ОКТА", "OKTA", "Лукоил", "LUKOIL",
 "Petrol d.d.", "INA d.d.", "Shell", "EKO Serbia", "Gazprom", "Knez Petrol", "Euro Petrol", "Hifa Petrol", "Energopetrol", "Tifon", "Crodux",
 "Avanti", "Aral", "TotalEnergies", "Dadi Oil", "Detoil", "Maxen", "Logo"])
sheet("list-datumi-iznosi", "dejavu", [
 "12.11.2026.", "12.11.2026", "12. 11. 2026", "12/11/2026", "2026-11-12", "12.11.26 14:32", "12.11.2026. 14:32:05",
 "1.234,56", "1,234.56", "12.180,00", "0,00", "198,00 RSD/L", "1,459 EUR/L", "78,50 ДЕН/L", "45,32 L", "45,32 L x 198,00", "43,27 Liter",
 "PDV 20,00%", "ДДВ 18%", "MwSt 19,00%"])
sheet("list-slova", "liberation", [
 "Čačak Šećer Žuća Đorđe", "čćšžđ ČĆŠŽĐ", "Müller Straße Größe", "Äpfel Öl Übung", "Ђорђе Ћуприја Љубав Њива Џак", "ђћљњџ ЂЋЉЊЏ",
 "Ѓорѓи Ќерка Ѕвезда Јагода", "ѓќѕј ЃЌЅЈ", "Špela Žiga Črt", "Abcdefghijklm Nopqrstuvwxyz", "Абвгдежзијклм Нопрстуфхцчш", "0123456789 ,.:/-%"])
def render(r):
    f = ImageFont.truetype(F[r["font"]], 26)
    cw = f.getlength("M"); lh = 40
    W = int(cw * COLS + 90); H = lh * len(r["lines"]) + 120
    im = Image.new("L", (W, H), 250); d = ImageDraw.Draw(im)
    for i, l in enumerate(r["lines"]): d.text((45, 60 + i * lh), l, font=f, fill=25)
    return im
def degrade(im, level, seed):
    rnd = random.Random(seed); np.random.seed(seed)
    if level == 0: return im.convert("RGB"), 95
    fade = 60 if level == 1 else 105
    a = np.asarray(im, dtype=np.float32); a = 250 - (250 - a) * (1 - fade / 250.0)  # thermal fade
    im = Image.fromarray(a.clip(0, 255).astype(np.uint8))
    pad = 120; bg = 95 if level == 1 else 70
    canvas = Image.new("L", (im.width + 2 * pad, im.height + 2 * pad), bg); canvas.paste(im, (pad, pad))
    ang = 2.0 if level == 1 else -4.0
    canvas = canvas.rotate(ang, resample=Image.BICUBIC, expand=True, fillcolor=bg)
    if level == 2:
        w, h = canvas.size; k = 0.045  # slight perspective: top narrower
        canvas = canvas.transform((w, h), Image.QUAD, (-w * k, 0, 0, h, w, h, w + w * k, 0), resample=Image.BICUBIC, fillcolor=bg)
    canvas = canvas.filter(ImageFilter.GaussianBlur(0.8 if level == 1 else 1.4))
    a = np.asarray(canvas, dtype=np.float32); h, w = a.shape
    yy, xx = np.mgrid[0:h, 0:w]
    a *= (0.80 + 0.25 * xx / w) * (1.02 - 0.12 * yy / h)  # uneven light
    a += np.random.normal(0, 6 if level == 1 else 10, a.shape)
    out = Image.fromarray(a.clip(0, 255).astype(np.uint8)).convert("RGB")
    if level == 2: out.thumbnail((1300, 1300), Image.LANCZOS)
    return out, (70 if level == 1 else 50)

meta = []
for n, r in enumerate(R):
    base = render(r)
    for level in ((0, 1, 2) if r["truth"] else (0, 1)):
        im, q = degrade(base, level, 1000 + n * 10 + level)
        g = im.convert("L"); name = f'{r["id"]}_L{level}'
        raw = b"MADG" + struct.pack("<II", g.width, g.height) + np.asarray(g, dtype=np.uint8).tobytes()
        with open(f"{OUT}/images/{name}.madg.gz", "wb") as f:
            with gzip.GzipFile(filename="", mode="wb", fileobj=f, compresslevel=9, mtime=0) as z: z.write(raw)
        g.save(f"{OUT}/pregled/{name}.jpg", quality=55)
        meta.append(dict(name=name, id=r["id"], level=level, lang=r["lang"], script=r["script"], width=g.width, height=g.height,
                         truth=r["truth"], lines=[l.strip() for l in r["lines"]]))
json.dump(meta, open(f"{OUT}/truth.json", "w", encoding="utf8"), ensure_ascii=False, indent=1)
print(len(meta), "slika")
