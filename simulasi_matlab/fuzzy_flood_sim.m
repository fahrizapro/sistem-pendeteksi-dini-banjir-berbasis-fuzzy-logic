%% ========================================================================
%  SIMULASI FUZZY MAMDANI - SISTEM DETEKSI DINI BANJIR
%  ------------------------------------------------------------------------
%  Script demo untuk fungsi flood_fuzzy_infer.m. Logika fuzzy di sini
%  identik dengan class FuzzyMamdani di flood_fuzzy.ino:
%    - Input : tinggi air (0-300 cm) dan curah hujan (0-50 mm/jam)
%    - Output: skor risiko 0-100, status AMAN / SIAGA / BAHAYA
%    - 9 aturan Mamdani, implikasi clip, agregasi max, centroid 0:0.1:100
%
%  Tidak membutuhkan Fuzzy Logic Toolbox.
%  Jalankan: buka file ini di MATLAB lalu tekan Run (F5).
%  Hasil grafik otomatis disimpan ke folder "hasil" (PNG).
%
%  File terkait:
%    flood_fuzzy_infer.m  - fungsi inferensi (port langsung dari firmware)
%    README.md            - penjelasan cara pakai & parameter
% =========================================================================
clear; clc; close all;

scriptDir = fileparts(mfilename('fullpath'));
if ~isempty(scriptDir)
  addpath(scriptDir);
end
outDir = fullfile(scriptDir, 'hasil');
if ~exist(outDir, 'dir')
  mkdir(outDir);
end

TH_AS = 35;            % Ambang Aman -> Siaga
TH_SB = 65;            % Ambang Siaga -> Bahaya
STATUS_NAME = {'AMAN', 'SIAGA', 'BAHAYA'};
cAman  = [0.20 0.65 0.35];
cSiaga = [0.95 0.75 0.15];
cBaha  = [0.85 0.25 0.20];
col3   = [cAman; cSiaga; cBaha];
colAir = [0.00 0.45 0.74; 0.93 0.69 0.13; 0.80 0.20 0.20];
savePlots = true;

%% ========================================================================
%  1) TABEL CONTOH
% =========================================================================
samples = [  0   0;
            30   0;
            60   8;
           100   2;
           120  15;
           150  10;
           180   5;
           200  25;
           240  10;
           300  50];

fprintf('=== CONTOH HASIL INFERENSI (ambang %.0f / %.0f) ===\n', TH_AS, TH_SB);
fprintf('%9s %11s %8s  %s\n', 'Air(cm)', 'Hujan', 'Skor', 'Status');
fprintf('%9s %11s %8s\n', '', '(mm/jam)', '');
for k = 1:size(samples, 1)
  [sc, st] = flood_fuzzy_infer(samples(k,1), samples(k,2), TH_AS, TH_SB);
  fprintf('%9.0f %9.1f %8.2f  %s\n', samples(k,1), samples(k,2), ...
          sc, STATUS_NAME{double(st)+1});
end

%% ========================================================================
%  2) GAMBAR 1: FUNGSI KEANGGOTAAN + BASIS ATURAN
% =========================================================================
[~, ~, det0] = flood_fuzzy_infer(0, 0, TH_AS, TH_SB);
MF_AIR  = det0.MF_AIR;
MF_RAIN = det0.MF_RAIN;
MF_RISK = det0.MF_RISK;
RULES   = det0.RULES;

xAir  = linspace(0, 300, 601);
xRain = linspace(0, 50, 501);
xRisk = linspace(0, 100, 1001);

fig1 = figure('Name', 'Fungsi Keanggotaan', 'Color', 'w', ...
              'Position', [80 80 980 680]);

subplot(2,2,1); hold on;
for i = 1:3
  plot(xAir, trapmf_plot(xAir, MF_AIR(i,:)), 'LineWidth', 2, 'Color', colAir(i,:));
end
hold off; grid on; xlim([0 300]); ylim([0 1.05]);
xlabel('Tinggi air (cm)'); ylabel('\mu');
title('Input 1: Tinggi Air'); legend('Rendah', 'Sedang', 'Tinggi', 'Location', 'east');

subplot(2,2,2); hold on;
for i = 1:3
  plot(xRain, trapmf_plot(xRain, MF_RAIN(i,:)), 'LineWidth', 2, 'Color', colAir(i,:));
end
hold off; grid on; xlim([0 50]); ylim([0 1.05]);
xlabel('Curah hujan (mm/jam)'); ylabel('\mu');
title('Input 2: Curah Hujan'); legend('Ringan', 'Sedang', 'Lebat', 'Location', 'east');

subplot(2,2,3); hold on;
for i = 1:3
  plot(xRisk, trapmf_plot(xRisk, MF_RISK(i,:)), 'LineWidth', 2, 'Color', col3(i,:));
end
hold off; grid on; xlim([0 100]); ylim([0 1.05]);
xlabel('Skor risiko'); ylabel('\mu');
title('Output: Skor Risiko'); legend('Aman', 'Siaga', 'Bahaya', 'Location', 'east');

subplot(2,2,4); axis off; hold on;
title('Basis Aturan (9 aturan)');
txt = { ...
  '              Curah hujan', ...
  'Air \ Hujan   Ringan   Sedang   Lebat', ...
  'Rendah        AMAN     AMAN     SIAGA', ...
  'Sedang        SIAGA    SIAGA    BAHAYA', ...
  'Tinggi        BAHAYA   BAHAYA   BAHAYA'};
for r = 1:numel(txt)
  text(0, 1 - 0.14*r, txt{r}, 'FontName', 'Courier', 'FontSize', 11, ...
       'Interpreter', 'none');
end
text(0, 0.05, sprintf('Ambang: AMAN < %.0f <= SIAGA < %.0f <= BAHAYA', ...
     TH_AS, TH_SB), 'FontSize', 10, 'Color', [0.3 0.3 0.3], ...
     'Interpreter', 'none');
hold off;

if savePlots, saveFig(fig1, outDir, '1_fungsi_keanggotaan'); end

%% ========================================================================
%  3) GAMBAR 2: CONTOH PROSES INFERENSI (air 150 cm, hujan 10 mm/jam)
% =========================================================================
airDemo  = 150;
rainDemo = 10;
[scoreDemo, statusDemo, det] = flood_fuzzy_infer(airDemo, rainDemo, TH_AS, TH_SB);

fig2 = figure('Name', 'Contoh Inferensi', 'Color', 'w', ...
              'Position', [60 60 1020 720]);

% --- Fuzzifikasi tinggi air
subplot(2,2,1); hold on;
leg = cell(1,3);
for i = 1:3
  plot(xAir, trapmf_plot(xAir, MF_AIR(i,:)), 'LineWidth', 1.8, 'Color', colAir(i,:));
  leg{i} = sprintf('\\mu=%.2f', det.muAir(i));
end
plot([airDemo airDemo], [0 1.02], 'k--', 'LineWidth', 1.2);
for i = 1:3
  plot(airDemo, det.muAir(i), 'o', 'MarkerSize', 8, 'MarkerFaceColor', colAir(i,:), ...
       'MarkerEdgeColor', 'k');
end
hold off; grid on; xlim([0 300]); ylim([0 1.05]);
xlabel('Tinggi air (cm)'); ylabel('\mu');
title(sprintf('Fuzzifikasi tinggi air = %.0f cm', airDemo));
legend(leg, 'Location', 'east');

% --- Fuzzifikasi curah hujan
subplot(2,2,2); hold on;
leg = cell(1,3);
for i = 1:3
  plot(xRain, trapmf_plot(xRain, MF_RAIN(i,:)), 'LineWidth', 1.8, 'Color', colAir(i,:));
  leg{i} = sprintf('\\mu=%.2f', det.muRain(i));
end
plot([rainDemo rainDemo], [0 1.02], 'k--', 'LineWidth', 1.2);
for i = 1:3
  plot(rainDemo, det.muRain(i), 'o', 'MarkerSize', 8, 'MarkerFaceColor', colAir(i,:), ...
       'MarkerEdgeColor', 'k');
end
hold off; grid on; xlim([0 50]); ylim([0 1.05]);
xlabel('Curah hujan (mm/jam)'); ylabel('\mu');
title(sprintf('Fuzzifikasi curah hujan = %.0f mm/jam', rainDemo));
legend(leg, 'Location', 'east');

% --- Kekuatan aturan per himpunan output
subplot(2,2,3);
try
  hb = bar(1:3, det.strength, 0.55, 'FaceColor', 'flat');
  hb.CData = col3;
catch
  hb = bar(1:3, det.strength, 0.55);
  set(hb, 'FaceColor', [0.40 0.50 0.65]);
end
set(gca, 'XTick', 1:3, 'XTickLabel', {'Aman', 'Siaga', 'Bahaya'});
ylim([0 1.05]); grid on;
ylabel('Kekuatan (\alpha)');
title('Kekuatan aturan per output (AND=min, agregasi=max)');
for i = 1:3
  text(i, det.strength(i) + 0.04, sprintf('%.2f', det.strength(i)), ...
       'HorizontalAlignment', 'center');
end

% --- Agregasi output + centroid
subplot(2,2,4); hold on;
for i = 1:3
  hLine = plot(xRisk, trapmf_plot(xRisk, MF_RISK(i,:)), 'LineWidth', 1.2, ...
               'Color', [0.75 0.75 0.75]);
  if i == 1, hMF = hLine; else, set(hLine, 'HandleVisibility', 'off'); end
end
hArea = area(det.z, det.agg, 'FaceColor', [0.93 0.60 0.15], 'FaceAlpha', 0.45, ...
             'EdgeColor', [0.65 0.35 0.05], 'LineWidth', 1.2);
hT1 = plot([TH_AS TH_AS], [0 1.02], ':', 'Color', [0.3 0.3 0.3], 'LineWidth', 1.2);
hT2 = plot([TH_SB TH_SB], [0 1.02], ':', 'Color', [0.3 0.3 0.3], 'LineWidth', 1.2);
set(hT2, 'HandleVisibility', 'off');
hC = plot([scoreDemo scoreDemo], [0 1.05], 'k-', 'LineWidth', 2.2);
hold off; grid on; xlim([0 100]); ylim([0 1.1]);
xlabel('Skor risiko'); ylabel('\mu');
title(sprintf('Agregasi + centroid = %.2f -> %s', scoreDemo, ...
      STATUS_NAME{double(statusDemo)+1}));
legend([hMF hArea hT1 hC], {'MF output', 'Area agregasi', 'Ambang', 'Centroid'}, ...
       'Location', 'northwest');

if savePlots, saveFig(fig2, outDir, '2_contoh_inferensi'); end

%% ========================================================================
%  4) GAMBAR 3 & 4: PERMUKAAN SKOR DAN PETA STATUS
% =========================================================================
airG  = 0:5:300;       % 61 titik
rainG = 0:1:50;        % 51 titik
[AI, RA] = meshgrid(airG, rainG);
[SC, ST] = flood_fuzzy_infer(AI, RA, TH_AS, TH_SB);

% Warna permukaan mengikuti status (hijau -> kuning -> merah)
cmapS = interp1([0; TH_AS; TH_SB; 100], ...
                [cAman; [0.95 0.85 0.35]; [0.90 0.30 0.20]; cBaha], ...
                linspace(0, 100, 64));

fig3 = figure('Name', 'Permukaan Skor Fuzzy', 'Color', 'w', ...
              'Position', [60 60 880 640]);
surf(AI, RA, SC, 'EdgeColor', 'none');
hold on;
contour3(AI, RA, SC, [TH_AS TH_SB], 'k-', 'LineWidth', 1.5);
hold off;
colormap(fig3, cmapS); caxis([0 100]);
cb = colorbar; ylabel(cb, 'Skor risiko');
view(-40, 30); grid on;
xlabel('Tinggi air (cm)'); ylabel('Curah hujan (mm/jam)');
zlabel('Skor risiko');
title(sprintf('Permukaan skor Fuzzy Mamdani (garis hitam = ambang %.0f & %.0f)', ...
      TH_AS, TH_SB));

if savePlots, saveFig(fig3, outDir, '3_permukaan_skor'); end

fig4 = figure('Name', 'Peta Status', 'Color', 'w', ...
              'Position', [80 80 900 620]);
% Peta wilayah status diwarnai per piksel (truecolor), lalu digaris ambang.
RGB = zeros([size(ST) 3]);
for k = 0:2
  mask = (ST == k);
  for ch = 1:3
    tmp = RGB(:,:,ch);
    tmp(mask) = col3(k+1, ch);
    RGB(:,:,ch) = tmp;
  end
end
image(airG, rainG, RGB);
set(gca, 'YDir', 'normal');
hold on;
contour(AI, RA, SC, [TH_AS TH_SB], 'k-', 'LineWidth', 1.6);
hold off;
colormap(fig4, col3);
caxis([0 2]);
cb = colorbar;
set(cb, 'YTick', [0.33 1 1.67], 'YTickLabel', STATUS_NAME);
xlim([0 300]); ylim([0 50]);
xlabel('Tinggi air (cm)'); ylabel('Curah hujan (mm/jam)');
title(sprintf('Peta status banjir (ambang %.0f / %.0f)', TH_AS, TH_SB));

if savePlots, saveFig(fig4, outDir, '4_peta_status'); end

%% ========================================================================
%  5) PERBANDINGAN PRESET AMBANG
% =========================================================================
fprintf('\n=== PERBANDINGAN PRESET AMBANG (luas peta status, %dx%d grid) ===\n', ...
        numel(rainG), numel(airG));
fprintf('%14s %10s %10s %10s\n', 'Ambang AS/SB', '% AMAN', '% SIAGA', '% BAHAYA');
presets = [30 60; 35 65; 40 70];
for p = 1:size(presets, 1)
  [~, stp] = flood_fuzzy_infer(AI, RA, presets(p,1), presets(p,2));
  frac = [mean(stp(:)==0) mean(stp(:)==1) mean(stp(:)==2)] * 100;
  fprintf('%7.0f / %4.0f %9.1f%% %9.1f%% %9.1f%%\n', ...
          presets(p,1), presets(p,2), frac(1), frac(2), frac(3));
end

%% ========================================================================
%  6) GAMBAR 5: SIMULASI DERET WAKTU + ANTI-FLAPPING
%     (status naik langsung, status turun setelah 3 siklus berturut-turut)
% =========================================================================
t = 0:5:1500;                     % detik; siklus 5 detik = SAMPLE_INTERVAL_MS
airTs = interp1([0 300 420 720 900 1500], ...
                [20 240 240 40 40 40], t, 'linear');
rainTs = 12 * ones(size(t));      % hujan 12 mm/jam (Sedang)

[scoreTs, rawTs] = flood_fuzzy_infer(airTs, rainTs, TH_AS, TH_SB);
rawTs = double(rawTs);            % status fuzzy mentah per siklus

% Anti-flapping persis seperti updateStatus() di firmware
filtTs = rawTs;
active = rawTs(1);
downCount = 0;
for k = 2:numel(rawTs)
  cand = rawTs(k);
  if cand > active
    active = cand; downCount = 0;              % naik: langsung
  elseif cand < active
    downCount = downCount + 1;                 % turun: tunggu 3 siklus
    if downCount >= 3
      active = cand; downCount = 0;
    end
  else
    downCount = 0;
  end
  filtTs(k) = active;
end

fig5 = figure('Name', 'Deret Waktu + Anti-Flapping', 'Color', 'w', ...
              'Position', [60 60 960 680]);

subplot(2,1,1); hold on;
plot(t/60, scoreTs, 'LineWidth', 1.8, 'Color', [0.00 0.35 0.70]);
plot([t(1) t(end)]/60, [TH_AS TH_AS], '--', 'Color', cSiaga, 'LineWidth', 1.2);
plot([t(1) t(end)]/60, [TH_SB TH_SB], '--', 'Color', cBaha, 'LineWidth', 1.2);
hold off; grid on; xlim([0 t(end)/60]); ylim([0 100]);
xlabel('Waktu (menit)'); ylabel('Skor risiko');
title('Simulasi: air naik lalu surut (hujan tetap 12 mm/jam)');
legend('Skor fuzzy', sprintf('Ambang %.0f', TH_AS), sprintf('Ambang %.0f', TH_SB), ...
       'Location', 'northeast');

subplot(2,1,2); hold on;
plot(t/60, rawTs, '--', 'Color', [0.5 0.5 0.5], 'LineWidth', 1.3);
stairs(t/60, filtTs, 'LineWidth', 2.2, 'Color', [0.80 0.20 0.20]);
hold off; grid on; xlim([0 t(end)/60]); ylim([-0.3 2.3]);
set(gca, 'YTick', 0:2, 'YTickLabel', STATUS_NAME);
xlabel('Waktu (menit)'); ylabel('Status');
title('Status fuzzy mentah vs setelah anti-flapping (turun butuh 3 siklus stabil)');
legend('Status mentah', 'Status aktif');

if savePlots, saveFig(fig5, outDir, '5_deret_waktu_anti_flapping'); end

fprintf('\nSelesai. Grafik (PNG) tersimpan di: %s\n', outDir);

%% ========================================================================
%  FUNGSI LOKAL
% =========================================================================
function mu = trapmf_plot(x, p)
%TRAPMF_PLOT  Trapesium untuk keperluan gambar (identik dengan firmware).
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

function saveFig(figHandle, outDir, baseName)
fname = fullfile(outDir, [baseName '.png']);
print(figHandle, '-dpng', '-r150', fname);
fprintf('Grafik tersimpan: %s\n', fname);
end
