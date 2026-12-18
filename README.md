# Sistem Pendeteksi Dini Banjir Berbasis Fuzzy Logic (ESP32)

Alat pemantau banjir mandiri berbasis **ESP32** dengan metode **Fuzzy Mamdani**. Alat membaca tinggi air (sensor ultrasonik JSN-SR04T) dan curah hujan (rain gauge tipping bucket), menghitung skor bahaya 0–100, lalu mengaktifkan lampu peringatan, sirine, dan mengirim notifikasi Telegram.

## Fitur

- Fuzzy Mamdani: 2 input (tinggi air, curah hujan), 9 aturan, defuzzifikasi centroid.
- Status **AMAN / SIAGA / BAHAYA** dengan anti-flapping (status turun setelah 3 siklus stabil).
- Lampu peringatan (relay) + sirine (SSR) sesuai status.
- LCD 16x2 I2C, 2 halaman bergantian.
- Notifikasi Telegram otomatis ke semua penerima terdaftar.
- Pengaturan penuh lewat **Serial Monitor** (tanpa menu Telegram).
- Ambang dan kalibrasi disimpan di **NVS**, tetap berlaku setelah reboot/mati listrik.

## Perangkat

| Komponen | Pin ESP32 | Keterangan |
|---|---|---|
| JSN-SR04T TRIG | GPIO 5 | Sensor jarak ultrasonik |
| JSN-SR04T ECHO | GPIO 18 | Lewat pembagi tegangan 5V → 3.3V |
| Rain gauge (reed) | GPIO 4 | `INPUT_PULLUP`, interrupt FALLING |
| Relay lampu | GPIO 33 | Active LOW |
| SSR sirine | GPIO 32 | Active HIGH |
| LCD I2C SDA | GPIO 21 | Alamat default `0x27` |
| LCD I2C SCL | GPIO 22 | |

## Library

- **LiquidCrystal I2C** (Frank de Brabander)
- **ArduinoJson** (Benoit Blanchon) — v6/v7

Board: **ESP32 Dev Module**.

## Konfigurasi

Isi bagian berikut di `flood_fuzzy.ino` (namespace `cfg`):

```cpp
constexpr const char* WIFI_SSID     = "NAMA_WIFI";
constexpr const char* WIFI_PASSWORD = "PASSWORD_WIFI";
constexpr const char* TELEGRAM_BOT_TOKEN = "123456789:ISI_TOKEN_DARI_BOTFATHER";
```

> **Penting:** jangan commit token bot atau password WiFi asli ke repo publik. Ganti dulu dengan placeholder.

Buat bot Telegram melalui [@BotFather](https://t.me/BotFather), lalu tempel tokennya.

## Cara Kerja

Setiap **5 detik** (`SAMPLE_INTERVAL_MS`):

```
baca sensor → fuzzifikasi → aturan Mamdani → defuzzifikasi (centroid)
→ status AMAN/SIAGA/BAHAYA → lampu & sirine → LCD → Telegram
```

### Asal data input

| Input | Sumber | Perhitungan |
|---|---|---|
| Tinggi air | JSN-SR04T (median 5 sampel) | `tinggi = jarak_acuan − jarak_ukur + offset`, min 0, lalu dijepit 0–300 cm |
| Curah hujan | Rain gauge tipping bucket | `intensitas = jumlah_tip × mm_per_tip × 3.600.000 / jendela_ms`; jendela 10 menit (minimum 2 menit setelah boot) |

## Penjelasan Fuzzy Mamdani

Sistem memakai **Fuzzy Mamdani** dengan 2 input, 1 output, 3 himpunan fuzzy per
variabel, dan 9 aturan. Implementasinya ada di `class FuzzyMamdani`
(`flood_fuzzy.ino`, bagian 2) dan disimulasikan ulang di MATLAB
(`simulasi_matlab/`).

### Variabel & himpunan fuzzy

Fungsi keanggotaan memakai trapesium `{a, b, c, d}` (segitiga bila `b = c`,
bahu bila `a = b` atau `c = d`):

```
naik  = (b > a) ? (x - a) / (b - a) : (x >= b ? 1 : 0)
turun = (d > c) ? (d - x) / (d - c) : (x <= c ? 1 : 0)
μ(x)  = clamp(min(naik, turun), 0, 1)
```

**Input 1 — Tinggi air (universe 0–300 cm)**

| Himpunan | Parameter `{a,b,c,d}` | μ = 1 pada | Keterangan |
|---|---|---|---|
| Rendah | `{0, 0, 60, 110}` | 0–60 cm | bahu kiri, turun 60→110 cm |
| Sedang | `{80, 150, 150, 220}` | 150 cm | segitiga |
| Tinggi | `{190, 240, 300, 300}` | 240–300 cm | bahu kanan, naik 190→240 cm |

**Input 2 — Curah hujan (universe 0–50 mm/jam)**

| Himpunan | Parameter `{a,b,c,d}` | μ = 1 pada | Keterangan |
|---|---|---|---|
| Ringan | `{0, 0, 2, 5}` | 0–2 mm/jam | bahu kiri, turun 2→5 mm/jam |
| Sedang | `{2, 7.5, 7.5, 13}` | 7.5 mm/jam | segitiga |
| Lebat | `{8, 15, 50, 50}` | 15–50 mm/jam | bahu kanan, naik 8→15 mm/jam |

**Output — Skor risiko (universe 0–100)**

| Himpunan | Parameter `{a,b,c,d}` | μ = 1 pada | Keterangan |
|---|---|---|---|
| Aman | `{0, 0, 20, 40}` | 0–20 | bahu kiri, turun 20→40 |
| Siaga | `{30, 50, 50, 70}` | 50 | segitiga |
| Bahaya | `{60, 80, 100, 100}` | 80–100 | bahu kanan, naik 60→80 |

![Fungsi keanggotaan](simulasi_matlab/hasil/1_fungsi_keanggotaan.png)

### Basis aturan (9 aturan)

`RULES[tinggi air][curah hujan]`:

| Tinggi air \ Curah hujan | Ringan | Sedang | Lebat |
|---|---|---|---|
| **Rendah** | Aman (R1) | Aman (R2) | Siaga (R3) |
| **Sedang** | Siaga (R4) | Siaga (R5) | Bahaya (R6) |
| **Tinggi** | Bahaya (R7) | Bahaya (R8) | Bahaya (R9) |

- R1: IF air Rendah AND hujan Ringan THEN Aman
- R2: IF air Rendah AND hujan Sedang THEN Aman
- R3: IF air Rendah AND hujan Lebat THEN Siaga
- R4: IF air Sedang AND hujan Ringan THEN Siaga
- R5: IF air Sedang AND hujan Sedang THEN Siaga
- R6: IF air Sedang AND hujan Lebat THEN Bahaya
- R7: IF air Tinggi AND hujan Ringan THEN Bahaya
- R8: IF air Tinggi AND hujan Sedang THEN Bahaya
- R9: IF air Tinggi AND hujan Lebat THEN Bahaya

### Tahapan inferensi

1. **Fuzzifikasi** — hitung derajat keanggotaan `μ` tinggi air dan curah hujan
   pada masing-masing himpunan.
2. **Evaluasi aturan** — operator `AND` = `min`. Kekuatan tiap himpunan output
   adalah nilai maksimum dari aturan yang menuju himpunan tersebut:
   ```
   α_Aman   = max( min(Rendah, Ringan), min(Rendah, Sedang) )
   α_Siaga  = max( min(Rendah, Lebat),  min(Sedang, Ringan), min(Sedang, Sedang) )
   α_Bahaya = max( min(Sedang, Lebat),  min(Tinggi, Ringan),
                   min(Tinggi, Sedang), min(Tinggi, Lebat) )
   ```
3. **Implikasi** — potong (*clip*) fungsi keanggotaan output dengan `min(α, μ(z))`.
4. **Agregasi** — gabungkan ketiga output dengan `max`:
   ```
   μ_agg(z) = max( min(α_Aman, μ_Aman(z)),
                   min(α_Siaga, μ_Siaga(z)),
                   min(α_Bahaya, μ_Bahaya(z)) )
   ```
5. **Defuzzifikasi centroid** — titik berat area hasil agregasi, dihitung
   diskret dengan langkah `0.1` (`RISK_STEP`):
   ```
   skor = Σ (z × μ_agg(z)) / Σ μ_agg(z),   z = 0, 0.1, 0.2, ..., 100
   ```
6. **Klasifikasi status** — membandingkan skor dengan ambang (default 35/65):
   ```
   skor < 35            → AMAN
   35 <= skor < 65      → SIAGA
   skor >= 65           → BAHAYA
   ```

### Contoh perhitungan

Tinggi air **150 cm**, curah hujan **10 mm/jam**:

| Langkah | Hasil |
|---|---|
| μ tinggi air | Rendah `0.00`, Sedang `1.00`, Tinggi `0.00` |
| μ curah hujan | Ringan `0.00`, Sedang `0.545`, Lebat `0.286` |
| Kekuatan aturan | α_Aman `0.000`, α_Siaga `0.545`, α_Bahaya `0.286` |
| Centroid | **62.48** |
| Status | **SIAGA** (35 ≤ 62.48 < 65) |

![Contoh inferensi](simulasi_matlab/hasil/2_contoh_inferensi.png)

### Contoh hasil untuk beberapa kondisi

| Tinggi air (cm) | Curah hujan (mm/jam) | Skor | Status |
|---:|---:|---:|---|
| 0 | 0 | 15.53 | AMAN |
| 30 | 0 | 15.53 | AMAN |
| 60 | 8 | 15.87 | AMAN |
| 100 | 2 | 36.55 | SIAGA |
| 150 | 10 | 62.48 | SIAGA |
| 180 | 5 | 50.00 | SIAGA |
| 200 | 25 | 81.42 | BAHAYA |
| 240 | 10 | 82.61 | BAHAYA |
| 300 | 50 | 84.47 | BAHAYA |

> **Catatan:** karena batas support fungsi keanggotaan output, centroid tidak
> pernah mencapai 0 atau 100. Skor efektif berada di kisaran **±15.5–84.5**.
> Nilai ambang di luar kisaran itu (mis. `SET AS 10`) membuat status tertentu
> tidak pernah tercapai.

### Ambang & anti-flapping

| Preset | `SET AS` (Aman→Siaga) | `SET SB` (Siaga→Bahaya) |
|---|---:|---:|
| `PRESET 1` | 30 | 60 |
| `PRESET 2` (default) | 35 | 65 |
| `PRESET 3` | 40 | 70 |

- Ambang hanya mengubah klasifikasi skor; proses fuzzy tidak berubah.
- **Status naik** (AMAN→SIAGA→BAHAYA) langsung diterapkan.
- **Status turun** baru diterapkan setelah **3 siklus berturut-turut** stabil
  (`STATUS_DOWN_CONFIRM = 3`, ±15 detik) untuk mencegah kedip-kedip
  (*anti-flapping*).
- Jika sensor ultrasonik gagal dibaca 3 siklus berturut-turut, status terakhir
  dipertahankan dan dikirim peringatan sensor gagal.

![Peta status](simulasi_matlab/hasil/4_peta_status.png)

## Simulasi MATLAB

Folder `simulasi_matlab/` berisi port langsung logika fuzzy firmware ke MATLAB
(tanpa Fuzzy Logic Toolbox, butuh MATLAB R2016b atau lebih baru):

| File | Isi |
|---|---|
| `flood_fuzzy_infer.m` | Fungsi inferensi Mamdani (identik dengan `FuzzyMamdani`) |
| `fuzzy_flood_sim.m` | Script demo: tabel contoh, 5 grafik, perbandingan preset |
| `hasil/*.png` | Grafik hasil simulasi |

Jalankan `fuzzy_flood_sim.m` di MATLAB. Grafik yang dihasilkan:

1. Fungsi keanggotaan input/output + basis aturan
2. Contoh proses inferensi langkah demi langkah
3. Permukaan skor fuzzy terhadap tinggi air & curah hujan
4. Peta status AMAN/SIAGA/BAHAYA
5. Simulasi deret waktu + efek anti-flapping

Contoh pemakaian fungsi:

```matlab
[skor, status] = flood_fuzzy_infer(150, 10);
% skor = 62.48, status = 1 (SIAGA)

[skor, status, detail] = flood_fuzzy_infer(150, 10, 35, 65);
% detail.muAir, detail.muRain, detail.strength, detail.agg, detail.z
```

Lihat [simulasi_matlab/README.md](simulasi_matlab/README.md) untuk detail.

## Penerima Notifikasi

- Kirim `/start` ke bot saat alat online → chat ID otomatis tersimpan di NVS.
- Bisa juga ditambah manual dari Serial: `CHAT ADD <chat_id>`.
- `/stop` di chat pribadi untuk berhenti menerima.
- Notifikasi dikirim ke **semua** penerima terdaftar.

### Perintah Telegram

| Perintah | Fungsi |
|---|---|
| `/start` | Daftar sebagai penerima notifikasi |
| `/stop` | Berhenti menerima (chat pribadi) |
| `/info` / `/status` | Kirim informasi kondisi terkini |

## Perintah Serial Monitor

Baud **115200**, line ending **Newline** atau **Both NL & CR**.

### Umum

| Perintah | Fungsi |
|---|---|
| `HELP` / `?` | Daftar perintah |
| `STATUS` | Baca sensor + fuzzy + status + konfigurasi |
| `TH` | Tampilkan ambang fuzzy |
| `VER` | Info perangkat & build |
| `WIFI` | Status WiFi, IP, RSSI |
| `LOG ON` / `LOG OFF` | Log periodik ON/OFF |
| `SAVE` | Simpan ulang ambang + kalibrasi ke NVS |
| `REBOOT` | Restart ESP32 |

### Ambang Fuzzy

| Perintah | Contoh |
|---|---|
| `SET AS <n>` | `SET AS 40` |
| `SET SB <n>` | `SET SB 70` |
| `SET TH <as> <sb>` | `SET TH 35 65` |
| `PRESET 1\|2\|3` | 30/60, 35/65, 40/70 |
| `RESET TH` | Kembali ke default 35/65 |

### Kalibrasi

| Perintah | Fungsi |
|---|---|
| `CAL` | Info kalibrasi + bantuan |
| `CAL DIST` | Ukur jarak sensor sekarang |
| `CAL EMPTY` | Jarak sekarang = tinggi air 0 cm (saat kering) |
| `CAL LEVEL <cm>` | Kalibrasi saat tinggi air diketahui |
| `CAL OFFSET <cm>` | Koreksi tinggi air (+/−) |
| `CAL RAIN <mm>` | mm per jungkitan rain gauge |
| `CAL RESET` | Kalibrasi default |

Rumus:

```
tinggi air (cm) = jarak_acuan - jarak_ukur + offset
```

Prosedur singkat:

1. Saat kondisi kering: `CAL DIST` lalu `CAL EMPTY`.
2. Jika ada air dan tingginya diketahui: `CAL LEVEL <cm>`.
3. Koreksi sisa: `CAL OFFSET <cm>`.
4. Verifikasi: `STATUS`.

### Penerima

| Perintah | Fungsi |
|---|---|
| `CHAT LIST` | Daftar chat ID |
| `CHAT ADD <id>` | Tambah penerima |
| `CHAT DEL <id>` | Hapus penerima |
| `CHAT CLEAR` | Hapus semua penerima |

### Uji Perangkat

| Perintah | Fungsi |
|---|---|
| `TEST` | Kirim notifikasi uji (broadcast lewat antrean) |
| `TG` | Uji kirim Telegram langsung + hasil per penerima |
| `TG <chat_id>` | Uji kirim ke satu chat ID |
| `TEST LAMP [s]` | Uji lampu (default 3 detik) |
| `TEST SIREN [s]` | Uji sirine (default 3 detik) |

## Penyimpanan (NVS)

Namespace `flood`:

| Key | Tipe | Isi |
|---|---|---|
| `thAS` | float | Ambang Aman → Siaga |
| `thSB` | float | Ambang Siaga → Bahaya |
| `calHeight` | float | Jarak acuan sensor |
| `calOffset` | float | Koreksi tinggi air |
| `calRainTip` | float | mm per jungkitan |
| `chats` | string | Daftar chat ID penerima |

Data tetap tersimpan saat alat mati. Hilang hanya jika flash di-erase total (`Erase All Flash` / `esptool erase_flash`).

## Build & Upload

### Arduino IDE

1. Buka `flood_fuzzy.ino`.
2. Pilih board **ESP32 Dev Module**.
3. Install library `LiquidCrystal I2C` dan `ArduinoJson`.
4. Isi WiFi + token bot, lalu Upload.

### arduino-cli

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 .
arduino-cli upload --fqbn esp32:esp32:esp32 --port COMx .
```

## Struktur File

```
flood_fuzzy.ino                     Firmware utama: konfigurasi, fuzzy, sensor,
                                    aktuator, LCD, Telegram, konsol serial
kalibrasi_rain_gauge/               Sketch terpisah kalibrasi mm/tip rain gauge
simulasi_matlab/
  flood_fuzzy_infer.m               Fungsi inferensi Mamdani (port firmware)
  fuzzy_flood_sim.m                 Script demo + grafik simulasi
  hasil/                            PNG hasil simulasi
  README.md
README.md
.gitignore
```

## Lisensi

Bebas digunakan dan dikembangkan untuk keperluan pemantauan banjir.
