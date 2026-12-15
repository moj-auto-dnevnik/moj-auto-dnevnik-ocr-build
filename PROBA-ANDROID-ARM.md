# Objedinjena proba: ARM referenca, Android biblioteka, zajedničko OCR jezgro

Workflow `ocr-android-arm` (grana `android-ocr-proba`). Izdvojena proba — ne sadrži kod aplikacije, tajne,
potpisivanje ni otpremanje; probni programi ne koriste mrežu.

| Posao | Gde | Šta se IZVRŠAVA | Šta se samo POVEZUJE |
| --- | --- | --- | --- |
| `racunar-arm64` | Linux ARM | zvanična biblioteka 1.32.0: tri modela, poređenje sa x86_64 referencom i sa izlazom iOS simulatora; jezgro nad svim slikama | — |
| `racunar-x86_64` | Linux x86_64 | isto + JNI sloj na računaru | — |
| `android-<abi>` ×4 | Linux | izgradnja biblioteke, provere (zavisnosti, 16 KB, API 24, mreža, telemetrija, zaštite, SHA-256) | probni programi, jezgro i JNI sloj za tu arhitekturu |
| `emulator-android-7.0-x86_64`, `-x86` | emulator API 24 | tri modela smanjenom bibliotekom, odbijanje ONNX-a, jezgro nad svim slikama, JNI sloj | — |
| `ios-jezgro-simulator` | Mac, Xcode 26.6 | jezgro nad svim slikama u iOS simulatoru (biblioteka iz pokretanja 2, bez nove izgradnje) | jezgro za uređaj arm64, iOS 15.0 |
| `zbirni-rezultat` | — | jedan artefakt `ocr-android-arm-rezultat` sa `00-zbirno.txt` | — |

Android `arm64-v8a` i `armeabi-v7a`: potvrđeno je samo povezivanje; modeli se na tim arhitekturama ne izvršavaju
(GitHub nema ARM emulator Androida). Ostaje za telefon.

Ocene: brojčano odstupanje iznad 10⁻⁵ se prijavljuje i traži obrazloženje (tolerancija se ne menja); razlika u
tekstu ili maski detekcije, razlika teksta jezgra na čistoj slici, neuspela provera biblioteke ili prihvaćen ONNX
model prekidaju posao.
