# Simulasi MATLAB — Fuzzy Mamdani Deteksi Banjir

Port langsung logika fuzzy dari `flood_fuzzy.ino` (`class FuzzyMamdani`) ke
MATLAB untuk verifikasi, eksperimen ambang, dan visualisasi.

- **Tanpa Fuzzy Logic Toolbox** — fungsi trapesium ditulis sendiri agar identik
  dengan firmware.
- Butuh **MATLAB R2016b atau lebih baru** (local functions di script + implicit
  expansion array).
- Tidak mengubah/menjalankan kode ESP32; murni perhitungan di PC.

## File

| File | Isi |
|---|---|
| `flood_fuzzy_infer.m` | Fungsi inferensi Mamdani: fuzzifikasi, 9 aturan, clip, agregasi max, centroid |
| `fuzzy_flood_sim.m` | Script demo: tabel contoh, 5 grafik, perbandingan preset ambang |
| `hasil/*.png` | Grafik hasil script (dibuat otomatis saat dijalankan) |

## Cara menjalankan

1. Buka MATLAB, arahkan Current Folder ke folder `simulasi_matlab`.
2. Jalankan:
   ```matlab
   fuzzy_flood_sim
   ```
   (atau tekan **Run** pada `fuzzy_flood_sim.m`)
3. Tabel hasil muncul di Command Window; 5 grafik terbuka dan tersimpan ke
   `hasil/`.

## Pemakaian fungsi

```matlab
% Skalar
[skor, status] = flood_fuzzy_infer(150, 10);
% skor = 62.4822, status = 1 (SIAGA)

% Ambang kustom (Aman->Siaga = 30, Siaga->Bahaya = 60)
[skor, status] = flood_fuzzy_infer(150, 10, 30, 60);

% Detail proses (hanya input skalar)
[skor, status, detail] = flood_fuzzy_infer(150, 10);
detail.muAir       % derajat keanggotaan tinggi air [Rendah; Sedang; Tinggi]
detail.muRain      % derajat keanggotaan curah hujan [Ringan; Sedang; Lebat]
detail.strength    % kekuatan aturan per output [Aman; Siaga; Bahaya]
detail.z, detail.agg   % kurva hasil agregasi
detail.score       % nilai centroid

% Array (broadcast implicit, hasil berupa grid)
[AI, RA] = meshgrid(0:5:300, 0:1:50);
[skor, status] = flood_fuzzy_infer(AI, RA);
```

| Argumen | Default | Keterangan |
|---|---|---|
| `airCm` | — | Tinggi air (cm), skalar/array; di luar 0–300 dijepit |
| `rainMmh` | — | Curah hujan (mm/jam), skalar/array; di luar 0–50 dijepit |
| `thAS` | 35 | Ambang Aman → Siaga |
| `thSB` | 65 | Ambang Siaga → Bahaya |

| Output | Isi |
|---|---|
| `score` | Skor risiko 0–100 (centroid) |
| `status` | `0` = AMAN, `1` = SIAGA, `2` = BAHAYA (`uint8`) |
| `detail` | Struct jejak inferensi (input skalar saja) |

## Parameter (identik dengan `cfg::` firmware)

| Input | Universe | Himpunan `{a,b,c,d}` |
|---|---|---|
| Tinggi air | 0–300 cm | Rendah `{0,0,60,110}`, Sedang `{80,150,150,220}`, Tinggi `{190,240,300,300}` |
| Curah hujan | 0–50 mm/jam | Ringan `{0,0,2,5}`, Sedang `{2,7.5,7.5,13}`, Lebat `{8,15,50,50}` |
| Skor risiko | 0–100 | Aman `{0,0,20,40}`, Siaga `{30,50,50,70}`, Bahaya `{60,80,100,100}` |

Basis aturan `RULES[tinggi air][curah hujan]`:

| Air \ Hujan | Ringan | Sedang | Lebat |
|---|---|---|---|
| Rendah | Aman | Aman | Siaga |
| Sedang | Siaga | Siaga | Bahaya |
| Tinggi | Bahaya | Bahaya | Bahaya |

Defuzzifikasi centroid diskret `z = 0:0.1:100`; klasifikasi:
`skor < thAS → AMAN`, `skor < thSB → SIAGA`, selain itu `BAHAYA`.

## Contoh output

```
=== CONTOH HASIL INFERENSI (ambang 35 / 65) ===
  Air(cm)     Hujan     Skor  Status
      0        0.0    15.53  AMAN
     30        0.0    15.53  AMAN
     60        8.0    15.87  AMAN
    100        2.0    36.55  SIAGA
    120       15.0    82.72  BAHAYA
    150       10.0    62.48  SIAGA
    180        5.0    50.00  SIAGA
    200       25.0    81.42  BAHAYA
    240       10.0    82.61  BAHAYA
    300       50.0    84.47  BAHAYA

=== PERBANDINGAN PRESET AMBANG (luas peta status, 51x61 grid) ===
  Ambang AS/SB     % AMAN    % SIAGA    % BAHAYA
     30 /   60     6.6%     31.5%     61.9%
     35 /   65     7.5%     32.8%     59.7%
     40 /   70     7.9%     34.7%     57.4%
```

## Grafik yang dihasilkan

| File | Isi |
|---|---|
| `hasil/1_fungsi_keanggotaan.png` | Kurva μ untuk 2 input + output dan tabel basis aturan |
| `hasil/2_contoh_inferensi.png` | Langkah inferensi untuk air 150 cm, hujan 10 mm/jam |
| `hasil/3_permukaan_skor.png` | Permukaan skor terhadap tinggi air & curah hujan + garis ambang |
| `hasil/4_peta_status.png` | Peta wilayah AMAN / SIAGA / BAHAYA |
| `hasil/5_deret_waktu_anti_flapping.png` | Simulasi air naik lalu surut + efek anti-flapping 3 siklus |

## Catatan

- Skor efektif berada di kisaran **±15.5–84.5** karena batas support fungsi
  keanggotaan output; centroid tidak pernah mencapai 0 atau 100.
- Anti-flapping di simulasi deret waktu meniru `updateStatus()` di firmware:
  status naik langsung, status turun setelah 3 siklus berturut-turut.
- Jika parameter fuzzy di `flood_fuzzy.ino` diubah, samakan juga `MF_*`,
  `RULES`, dan `RISK_STEP` di `flood_fuzzy_infer.m`.
