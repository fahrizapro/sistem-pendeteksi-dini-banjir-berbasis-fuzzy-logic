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

## Penjelasan Fuzzy (ringkas)

Fuzzy dipakai supaya batas status tidak kaku. Contoh: air setinggi 100 cm
tidak langsung dianggap "Siaga", tetapi dinilai sebagian "Rendah" dan sebagian
"Sedang". Dari penilaian itu dihitung satu skor 0–100.

| Variabel | Rentang | Himpunan fuzzy |
|---|---|---|
| Tinggi air (input) | 0–300 cm | Rendah, Sedang, Tinggi |
| Curah hujan (input) | 0–50 mm/jam | Ringan, Sedang, Lebat |
| Skor risiko (output) | 0–100 | Aman, Siaga, Bahaya |

### Grafik himpunan fuzzy

![Himpunan fuzzy](simulasi_matlab/hasil/himpunan_fuzzy.png)

- **Trapesium** dipakai di bahu (nilai paling rendah/tinggi).
- **Segitiga** dipakai di himpunan tengah.
- Sumbu Y (0–1) adalah derajat keanggotaan: makin dekat ke puncak, makin
  besar nilainya. Contoh di grafik: air 150 cm → Sedang = 1.00; hujan
  10 mm/jam → Sedang = 0.55, Lebat = 0.29.

### Aturan (9 aturan)

| Tinggi air \ Curah hujan | Ringan | Sedang | Lebat |
|---|---|---|---|
| **Rendah** | Aman | Aman | Siaga |
| **Sedang** | Siaga | Siaga | Bahaya |
| **Tinggi** | Bahaya | Bahaya | Bahaya |

Dibaca: "JIKA air Sedang DAN hujan Lebat MAKA Bahaya".

### Cara menghitung skor

1. **Fuzzifikasi** — ubah tinggi air dan curah hujan menjadi derajat
   keanggotaan (0–1) di tiap himpunan.
2. **Aturan** — untuk tiap aturan ambil nilai terkecil dari kedua input
   (AND = min). Nilai terbesar per status menjadi kekuatan status itu.
3. **Centroid** — potong fungsi output sesuai kekuatan tadi, gabungkan,
   lalu ambil titik beratnya:

   ```
   skor = Σ (z × μ(z)) / Σ μ(z),   z = 0, 0.1, 0.2, ..., 100
   ```

4. **Status** — bandingkan skor dengan ambang (default 35 dan 65).

### Contoh

Air **150 cm**, hujan **10 mm/jam**:

| Langkah | Hasil |
|---|---|
| Derajat tinggi air | Rendah 0.00, Sedang 1.00, Tinggi 0.00 |
| Derajat curah hujan | Ringan 0.00, Sedang 0.55, Lebat 0.29 |
| Aturan aktif | R5 (Siaga) α=0.55, R6 (Bahaya) α=0.29 |
| Skor | **62.48** |
| Status | **SIAGA** (35 ≤ 62.48 < 65) |

### Status dan anti-flapping

```
skor < 35          → AMAN
35 <= skor < 65    → SIAGA
skor >= 65         → BAHAYA
```

- Ambang bisa diubah lewat Serial: `SET AS`, `SET SB`, atau `PRESET 1|2|3`.
- Status **naik** langsung; status **turun** menunggu 3 siklus (±15 detik)
  supaya tidak kedip-kedip.

## Simulasi MATLAB

Buka `simulasi_matlab/fuzzy_flood_sim.m`, ubah bagian paling atas:

```matlab
air_cm    = 150;   % tinggi air (cm), 0 - 300
hujan_mmh = 10;    % curah hujan (mm/jam), 0 - 50
```

Jalankan (F5). Command Window langsung menampilkan:

```
=== 1) FUZZIFIKASI (derajat keanggotaan 0-1) ===
Tinggi air  : Rendah 0.00 | Sedang 1.00 | Tinggi 0.00
Curah hujan : Ringan 0.00 | Sedang 0.55 | Lebat  0.29

=== 2) ATURAN AKTIF (IF ... AND ... THEN ...) ===
R5  IF air Sedang AND hujan Sedang THEN Siaga  (alpha = 0.55)
R6  IF air Sedang AND hujan Lebat  THEN Bahaya (alpha = 0.29)
Kekuatan per status : Aman 0.00 | Siaga 0.55 | Bahaya 0.29

=== HASIL ===
Skor risiko : 62.48
Status      : SIAGA (35 <= skor < 65)
```

Satu grafik himpunan fuzzy (trapesium & segitiga) ikut muncul. Tidak butuh
Fuzzy Logic Toolbox; butuh MATLAB R2016b+.

Detail: [simulasi_matlab/README.md](simulasi_matlab/README.md)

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
  fuzzy_flood_sim.m                 Script simulasi: ubah input di bagian atas
  hasil/himpunan_fuzzy.png          Grafik himpunan fuzzy (trapesium & segitiga)
  README.md
README.md
.gitignore
```

## Lisensi

Bebas digunakan dan dikembangkan untuk keperluan pemantauan banjir.
