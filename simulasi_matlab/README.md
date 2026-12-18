# Simulasi MATLAB — Fuzzy Mamdani Deteksi Banjir

Port logika fuzzy `flood_fuzzy.ino` ke MATLAB untuk mencoba nilai input
sesuka hati dan melihat hasilnya.

- **Tanpa Fuzzy Logic Toolbox** (fungsi trapesium ditulis sendiri, identik
  dengan firmware).
- Butuh **MATLAB R2016b atau lebih baru**.

## File

| File | Isi |
|---|---|
| `fuzzy_flood_sim.m` | Script utama: ubah input di paling atas, jalankan |
| `flood_fuzzy_infer.m` | Fungsi inferensi Mamdani (2 input → 1 output) |
| `hasil/himpunan_fuzzy.png` | Grafik himpunan fuzzy (dibuat otomatis) |

## Cara pakai

Buka `fuzzy_flood_sim.m` dan ubah bagian paling atas:

```matlab
%% ============================ UBAH DI SINI ==============================
air_cm    = 150;    % tinggi air (cm), rentang 0 - 300
hujan_mmh = 10;     % curah hujan (mm/jam), rentang 0 - 50

ambang_aman_siaga   = 35;    % skor < ini  -> AMAN
ambang_siaga_bahaya = 65;    % skor >= ini -> BAHAYA

tampilkan_grafik = true;     % false = hanya tampil hasil di Command Window
%% ========================================================================
```

Tekan **Run/F5**. Command Window menampilkan hasil; contoh untuk air 150 cm
dan hujan 10 mm/jam:

```
=== INPUT ===
Tinggi air  : 150.00 cm
Curah hujan : 10.00 mm/jam

=== 1) FUZZIFIKASI (derajat keanggotaan 0-1) ===
Tinggi air  : Rendah 0.00 | Sedang 1.00 | Tinggi 0.00
Curah hujan : Ringan 0.00 | Sedang 0.55 | Lebat  0.29

=== 2) ATURAN AKTIF (IF ... AND ... THEN ...) ===
R5  IF air Sedang AND hujan Sedang THEN Siaga  (alpha = 0.55)
R6  IF air Sedang AND hujan Lebat  THEN Bahaya (alpha = 0.29)
Kekuatan per status : Aman 0.00 | Siaga 0.55 | Bahaya 0.29

=== 3) DEFUZZIFIKASI (centroid) ===
Skor risiko : 62.48

=== HASIL ===
Skor risiko : 62.48
Status      : SIAGA (35 <= skor < 65)
```

Grafik yang muncul:

![Contoh grafik](hasil/himpunan_fuzzy.png)

- Kiri atas: himpunan tinggi air (Rendah, Sedang, Tinggi) + posisi input.
- Kanan atas: himpunan curah hujan (Ringan, Sedang, Lebat) + posisi input.
- Bawah: himpunan skor risiko (Aman, Siaga, Bahaya), area hasil aturan,
  dan garis centroid (skor akhir).

## Contoh: coba-coba input

| Ubah `air_cm`, `hujan_mmh` | Skor | Status |
|---|---:|---|
| `0, 0` | 15.53 | AMAN |
| `60, 8` | 15.87 | AMAN |
| `100, 2` | 36.55 | SIAGA |
| `150, 10` | 62.48 | SIAGA |
| `200, 25` | 81.42 | BAHAYA |
| `300, 50` | 84.47 | BAHAYA |

## Memakai fungsi langsung

```matlab
[skor, status] = flood_fuzzy_infer(150, 10);
% skor = 62.4822, status = 1 (0=AMAN, 1=SIAGA, 2=BAHAYA)

[skor, status] = flood_fuzzy_infer(150, 10, 30, 60);   % ambang kustom

[skor, status, detail] = flood_fuzzy_infer(150, 10);
detail.muAir        % derajat keanggotaan tinggi air
detail.muRain       % derajat keanggotaan curah hujan
detail.ruleAlpha    % kekuatan tiap aturan (3x3)
detail.strength     % kekuatan per status [Aman; Siaga; Bahaya]
```

## Mengubah parameter fuzzy

Semua parameter ada di bagian atas `flood_fuzzy_infer.m` dan sama dengan
firmware:

| Konstanta | Isi |
|---|---|
| `MF_AIR` | Himpunan tinggi air: Rendah, Sedang, Tinggi |
| `MF_RAIN` | Himpunan curah hujan: Ringan, Sedang, Lebat |
| `MF_RISK` | Himpunan skor risiko: Aman, Siaga, Bahaya |
| `RULES` | Tabel 9 aturan (baris = air, kolom = hujan) |
| `RISK_STEP` | Langkah centroid (0.1) |

Setiap himpunan ditulis `[a b c d]`. Bentuk segitiga jika `b == c`, bahu
jika `a == b` atau `c == d`.
