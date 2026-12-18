%% ========================================================================
%  SIMULASI FUZZY MAMDANI - SISTEM DETEKSI DINI BANJIR
%  ------------------------------------------------------------------------
%  Cara pakai:
%    1. Ubah nilai di bagian "UBAH DI SINI" (tinggi air & curah hujan).
%    2. Jalankan script (F5).
%    3. Command Window menampilkan fuzzifikasi, aturan aktif, skor, status.
%       Satu grafik himpunan fuzzy (trapesium & segitiga) ikut muncul.
%
%  Logika identik dengan class FuzzyMamdani di flood_fuzzy.ino.
%  Tidak butuh Fuzzy Logic Toolbox; butuh MATLAB R2016b atau lebih baru.
% =========================================================================
clear; clc; close all;

%% ============================ UBAH DI SINI ==============================
air_cm    = 150;    % tinggi air (cm), rentang 0 - 300
hujan_mmh = 10;     % curah hujan (mm/jam), rentang 0 - 50

ambang_aman_siaga   = 35;    % skor < ini  -> AMAN
ambang_siaga_bahaya = 65;    % skor >= ini -> BAHAYA

tampilkan_grafik = true;     % false = hanya tampil hasil di Command Window
%% ========================================================================

scriptDir = fileparts(mfilename('fullpath'));
if ~isempty(scriptDir)
  addpath(scriptDir);
end

STATUS_NAME = {'AMAN', 'SIAGA', 'BAHAYA'};
AIR_NAME    = {'Rendah', 'Sedang', 'Tinggi'};
RAIN_NAME   = {'Ringan', 'Sedang', 'Lebat'};
OUT_NAME    = {'Aman', 'Siaga', 'Bahaya'};

% --- Inferensi fuzzy ---
[skor, status, d] = flood_fuzzy_infer(air_cm, hujan_mmh, ...
                                      ambang_aman_siaga, ambang_siaga_bahaya);

% --- Tampilkan hasil di Command Window ---
fprintf('\n=== INPUT ===\n');
fprintf('Tinggi air  : %.2f cm\n', d.air);
fprintf('Curah hujan : %.2f mm/jam\n', d.rain);

fprintf('\n=== 1) FUZZIFIKASI (derajat keanggotaan 0-1) ===\n');
fprintf('Tinggi air  : Rendah %.2f | Sedang %.2f | Tinggi %.2f\n', d.muAir);
fprintf('Curah hujan : Ringan %.2f | Sedang %.2f | Lebat  %.2f\n', d.muRain);

fprintf('\n=== 2) ATURAN AKTIF (IF ... AND ... THEN ...) ===\n');
adaAturan = false;
for i = 1:3
  for j = 1:3
    a = d.ruleAlpha(i, j);
    if a > 0
      adaAturan = true;
      fprintf('R%d  IF air %-6s AND hujan %-6s THEN %-6s (alpha = %.2f)\n', ...
              (i-1)*3 + j, AIR_NAME{i}, RAIN_NAME{j}, ...
              OUT_NAME{d.ruleOutput(i,j)}, a);
    end
  end
end
if ~adaAturan
  fprintf('(tidak ada aturan aktif)\n');
end
fprintf('Kekuatan per status : Aman %.2f | Siaga %.2f | Bahaya %.2f\n', ...
        d.strength);

fprintf('\n=== 3) DEFUZZIFIKASI (centroid) ===\n');
fprintf('Skor risiko : %.2f\n', skor);

if skor < ambang_aman_siaga
  ket = sprintf('skor < %.0f', ambang_aman_siaga);
elseif skor < ambang_siaga_bahaya
  ket = sprintf('%.0f <= skor < %.0f', ambang_aman_siaga, ambang_siaga_bahaya);
else
  ket = sprintf('skor >= %.0f', ambang_siaga_bahaya);
end
fprintf('\n=== HASIL ===\n');
fprintf('Skor risiko : %.2f\n', skor);
fprintf('Status      : %s (%s)\n', STATUS_NAME{double(status)+1}, ket);

%% ======================= GRAFIK HIMPUNAN FUZZY ==========================
if tampilkan_grafik
  colInp = [0.00 0.45 0.74; 0.93 0.69 0.13; 0.80 0.20 0.20];
  colOut = [0.20 0.65 0.35; 0.95 0.75 0.15; 0.85 0.25 0.20];

  xAir  = linspace(0, 300, 601);
  xRain = linspace(0, 50, 501);
  xRisk = linspace(0, 100, 1001);

  fig = figure('Name', 'Himpunan Fuzzy', 'Color', 'w', ...
               'Position', [100 80 980 680]);

  % --- Input 1: tinggi air
  subplot(2,2,1); hold on;
  for i = 1:3
    plot(xAir, trapmf_plot(xAir, d.MF_AIR(i,:)), 'LineWidth', 2, ...
         'Color', colInp(i,:));
  end
  plot([d.air d.air], [0 1.05], 'k--', 'LineWidth', 1.2);
  for i = 1:3
    plot(d.air, d.muAir(i), 'o', 'MarkerSize', 8, ...
         'MarkerFaceColor', colInp(i,:), 'MarkerEdgeColor', 'k');
  end
  hold off; grid on; xlim([0 300]); ylim([0 1.05]);
  xlabel('Tinggi air (cm)'); ylabel('\mu (derajat keanggotaan)');
  title(sprintf('Input 1: Tinggi air = %.1f cm', d.air));
  legend(AIR_NAME, 'Location', 'east');

  % --- Input 2: curah hujan
  subplot(2,2,2); hold on;
  for i = 1:3
    plot(xRain, trapmf_plot(xRain, d.MF_RAIN(i,:)), 'LineWidth', 2, ...
         'Color', colInp(i,:));
  end
  plot([d.rain d.rain], [0 1.05], 'k--', 'LineWidth', 1.2);
  for i = 1:3
    plot(d.rain, d.muRain(i), 'o', 'MarkerSize', 8, ...
         'MarkerFaceColor', colInp(i,:), 'MarkerEdgeColor', 'k');
  end
  hold off; grid on; xlim([0 50]); ylim([0 1.05]);
  xlabel('Curah hujan (mm/jam)'); ylabel('\mu (derajat keanggotaan)');
  title(sprintf('Input 2: Curah hujan = %.1f mm/jam', d.rain));
  legend(RAIN_NAME, 'Location', 'east');

  % --- Output: skor risiko + area hasil aturan + centroid
  subplot(2,2,[3 4]); hold on;
  hMF = zeros(1, 3);
  for i = 1:3
    hMF(i) = plot(xRisk, trapmf_plot(xRisk, d.MF_RISK(i,:)), ...
                  'LineWidth', 1.6, 'Color', colOut(i,:));
  end
  hArea = area(d.z, d.agg, 'FaceColor', [0.93 0.60 0.15], 'FaceAlpha', 0.45, ...
               'EdgeColor', [0.65 0.35 0.05], 'LineWidth', 1.2);
  hC = plot([skor skor], [0 1.05], 'k-', 'LineWidth', 2.2);
  hold off; grid on; xlim([0 100]); ylim([0 1.1]);
  xlabel('Skor risiko'); ylabel('\mu (derajat keanggotaan)');
  title(sprintf('Output: Skor risiko = %.2f -> %s', skor, ...
                STATUS_NAME{double(status)+1}));
  legend([hMF hArea hC], ...
         {'Aman', 'Siaga', 'Bahaya', 'Area hasil aturan (agregasi)', ...
          'Centroid = skor'}, 'Location', 'northwest');

  outDir = fullfile(scriptDir, 'hasil');
  if ~exist(outDir, 'dir')
    mkdir(outDir);
  end
  outFile = fullfile(outDir, 'himpunan_fuzzy.png');
  print(fig, '-dpng', '-r150', outFile);
  fprintf('\nGrafik himpunan fuzzy disimpan: %s\n', outFile);
end

%% ========================================================================
%  FUNGSI LOKAL
% =========================================================================
function mu = trapmf_plot(x, p)
%TRAPMF_PLOT  Trapesium untuk gambar (identik dengan firmware & inferensi).
a = p(1); b = p(2); c = p(3); d = p(4);
if b > a
  naik = (x - a) ./ (b - a);
else
  naik = double(x >= b);
end
if d > c
  turun = (d - x) ./ (d - c);
else
  turun = double(x <= c);
end
mu = min(max(min(naik, turun), 0), 1);
end
