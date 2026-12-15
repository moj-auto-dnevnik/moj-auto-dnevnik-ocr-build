# Zavisnosti koje ulaze u konačne biblioteke, verzije i licence

Stanje: 15.12.2026. Spisak je utvrđen iz izgradnje (komanda povezivanja `libonnxruntime.so`, fascikla `_deps`,
`cmake/deps.txt` zaključanog izvora), ne iz dokumentacije. Originalni tekstovi licenci su u `licenses/`.

| Komponenta | Verzija | Licenca | Android | iOS | Napomena |
| --- | --- | --- | --- | --- | --- |
| ONNX Runtime | v1.32.0, commit `fab30a46…` | MIT | da | da (+ jedna zakrpa, vidi ODRZAVANJE.md) | uključuje MLAS |
| Abseil | 20250814.0 | Apache 2.0 | da | da | |
| Protocol Buffers (lite) + utf8_range | v33.6 | BSD-3-Clause, MIT | da | da | |
| ONNX | v1.23.2 | Apache 2.0 | da | da | opisi operacija |
| FlatBuffers | v23.5.26 | Apache 2.0 | da | da | čitanje ORT formata modela |
| RE2 | 2024-07-02 | BSD-3-Clause | da | da | |
| cpuinfo | commit `66ee79c0…` | BSD-2-Clause | da | da | prepoznavanje procesora |
| KleidiAI | v1.30.0 | Apache 2.0 | samo arm64-v8a | ne (`--no_kleidiai`) | |
| Eigen | commit `bc3b3987…` | MPL 2.0 | da (zaglavlja) | da | |
| Microsoft GSL | v4.2.1 | MIT | zaglavlja | zaglavlja | |
| Boost.Mp11 | boost-1.82.0 | BSL 1.0 | zaglavlja | zaglavlja | |
| nlohmann/json | v3.11.3 | MIT | zaglavlja | zaglavlja | |
| SafeInt | 3.0.28 | MIT | zaglavlja | zaglavlja | |
| date | v3.0.1 | MIT | zaglavlja | zaglavlja | |
| libc++ (LLVM) | NDK r28c / Xcode | Apache 2.0 sa LLVM izuzetkom | statički u biblioteci | sistemska | |
| Modeli PP-OCRv5 mobile (det, latin, cyrillic) | revizije `0d63e78e…`, `ab2cd5cc…`, `712d2d65…` | Apache 2.0 | da | da | PaddlePaddle; pretvoreni u ORT format |
| Zajedničko jezgro i JNI sloj | 0.1.0-proba | sopstveni kod | da | da | bez tuđeg koda |

iOS: sastav je potvrđen po tragovima u biblioteci (Abseil, protobuf, ONNX, FlatBuffers, RE2, cpuinfo, Eigen
prisutni; KleidiAI nije), ne iz zapisa izgradnje.

## Obaveštenja koja aplikacija mora da prikaže (pre komercijalne upotrebe)

- Tekstovi licenci MIT, Apache 2.0, BSD, MPL 2.0 i BSL 1.0 za gornje komponente, uz nazive autora, u postojećem
  ekranu „Licence otvorenog koda“ na svih osam jezičkih opcija (tekstovi licenci ostaju u originalu).
- `licenses/onnxruntime-ThirdPartyNotices.txt` pokriva i komponente koje u ovu izgradnju ne ulaze; za aplikaciju se
  koristi gornji spisak.
- Apache 2.0 (modeli, Abseil, ONNX, FlatBuffers, KleidiAI): navesti da su modeli pretvoreni u drugi format.
- MPL 2.0 (Eigen): izvor Eigen-a nije menjan; dovoljna je adresa izvora.

## Poznati bezbednosni problemi

- Provera 15.12.2026 u bazi OSV po commit-u svake komponente: nijedan zapis. Baza ne pokriva sve C++ biblioteke,
  pa ovo nije dokaz da problema nema.
- ONNX Runtime: raniji pregled NVD (CVE-2026-14647, CVE-2026-0994) ostaje na snazi; ispravke su u 1.32.0.
- FlatBuffers v23.5.26 je verzija koju propisuje ONNX Runtime; starija je od tekuće. Modeli se čitaju samo iz paketa
  aplikacije i proveravaju po SHA-256 pre čitanja, pa neproveren fajl ne stiže do čitača.
- Pre svake objave ponoviti proveru (OSV, NVD, bezbednosna obaveštenja ONNX Runtime-a).
