# Kalibrasi Rain Gauge (sketch terpisah)

Sketch khusus untuk mengukur **mm per jungkitan** rain gauge tipping bucket.
Kode utama `flood_fuzzy.ino` **tidak diubah** — sketch ini hanya dipakai
sementara saat kalibrasi.

## Alur pakai

1. Upload `kalibrasi_rain_gauge` ke ESP32.
2. Buka Serial Monitor, baud **115200**, akhiran baris **Newline**.
3. Mulai sesi dengan volume air dan diameter corong:
   ```
   START 100 20
   ```
   (100 mL, diameter corong 20 cm)
4. Tuang air perlahan lewat corong. Jungkitan tampil otomatis:
   ```
   jungkitan: 1  (100.00 mL/tip | 4 s)
   jungkitan: 16 (6.25 mL/tip | 42 s)
   ```
5. Setelah air habis:
   ```
   STOP
   ```
6. Upload kembali `flood_fuzzy.ino`. Nilai tersimpan otomatis terbaca karena
   kedua sketch memakai NVS yang sama (`flood` / `calRainTip`).

## Perintah

| Perintah | Fungsi |
|---|---|
| `HELP` | Bantuan |
| `STATUS` | Nilai tersimpan + jumlah jungkitan sejak boot |
| `START <mL> <diameter_cm>` | Mulai sesi kalibrasi |
| `STOP` | Selesai: hitung & simpan mm/tip |
| `ABORT` | Batalkan sesi tanpa mengubah nilai |
| `COUNT` | Hitung jungkitan saja (cek sensor) |
| `SET <mm>` | Set manual + simpan |
| `RESET` | Kembali ke default 0.2 mm/tip |

## Wiring

| Rain gauge | ESP32 |
|---|---|
| Kaki 1 | GPIO 4 |
| Kaki 2 | GND |

GPIO 4 memakai pull-up internal, jadi tidak perlu resistor tambahan.

## Rumus

```
A = π × (D/2)²
mm/tip = 10 × volume(mL) / (A × jumlah_tip)
```

Contoh: 100 mL, D = 20 cm → A = 314.16 cm², 16 jungkitan → **0.1989 mm/tip**.

## Catatan

- Debounce 100 ms (sama dengan kode utama). Tuang perlahan agar tidak ada
  jungkitan yang terlewat.
- Nilai wajar 0.01–10 mm/tip; di luar itu ditolak.
- Data NVS bertahan walau ganti sketch, kecuali flash di-erase total.
- `COUNT` berguna untuk memastikan sensor/reed switch bekerja sebelum
  menghitung volume.
