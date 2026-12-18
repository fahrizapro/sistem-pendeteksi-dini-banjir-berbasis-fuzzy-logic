function [score, status, detail] = flood_fuzzy_infer(airCm, rainMmh, thAS, thSB)
%FLOOD_FUZZY_INFER  Inferensi Fuzzy Mamdani sistem deteksi banjir.
%
%   [SCORE, STATUS] = FLOOD_FUZZY_INFER(AIRCM, RAINMMH) menghitung skor
%   risiko banjir 0-100 dari tinggi air (cm) dan curah hujan (mm/jam).
%   Implementasi identik dengan class FuzzyMamdani di flood_fuzzy.ino:
%     - 2 input, masing-masing 3 himpunan fuzzy (trapesium/segitiga)
%     - 9 aturan Mamdani (AND = min)
%     - implikasi clip (min), agregasi max
%     - defuzzifikasi centroid diskret z = 0:0.1:100
%
%   Input boleh skalar atau array; array di-broadcast secara implisit
%   (butuh MATLAB R2016b atau lebih baru).
%
%   [SCORE, STATUS, DETAIL] = ...  (khusus input skalar) mengembalikan
%   struct DETAIL berisi jejak proses inferensi: derajat keanggotaan input,
%   kekuatan tiap aturan, kurva agregasi, dan nilai centroid.
%
%   STATUS: 0 = AMAN, 1 = SIAGA, 2 = BAHAYA.
%   Ambang default: AMAN->SIAGA = 35, SIAGA->BAHAYA = 65.
%   Ubah lewat argumen ke-3 dan ke-4, contoh:
%       [s, st] = flood_fuzzy_infer(150, 10, 30, 60);
%
%   Tidak membutuhkan Fuzzy Logic Toolbox (fungsi trapmf ditulis sendiri
%   agar identik dengan firmware, termasuk bahu a==b dan c==d).
%
%   Lihat juga: fuzzy_flood_sim (demo + grafik), README.md

if nargin < 3 || isempty(thAS), thAS = 35; end
if nargin < 4 || isempty(thSB), thSB = 65; end

% =========================================================================
% PARAMETER (sama dengan namespace cfg:: di flood_fuzzy.ino)
% =========================================================================
AIR_MIN   = 0;   AIR_MAX   = 300;     % tinggi air (cm)
RAIN_MIN  = 0;   RAIN_MAX  = 50;      % curah hujan (mm/jam)
RISK_MIN  = 0;   RISK_MAX  = 100;     % skor risiko
RISK_STEP = 0.1;                      % resolusi defuzzifikasi

% Fungsi keanggotaan trapesium {a, b, c, d}
% Segitiga jika b == c; bahu jika a == b atau c == d.
MF_AIR = [  0    0   60  110;     % Rendah
           80  150  150  220;     % Sedang
          190  240  300  300];    % Tinggi

MF_RAIN = [  0    0    2    5;    % Ringan
             2  7.5  7.5   13;    % Sedang
             8   15   50   50];   % Lebat

MF_RISK = [  0    0   20   40;    % Aman
            30   50   50   70;    % Siaga
            60   80  100  100];   % Bahaya

% Basis aturan RULES(i,j): i = tinggi air (baris), j = curah hujan (kolom)
% 1 = AMAN, 2 = SIAGA, 3 = BAHAYA (di firmware 0/1/2)
RULES = [1 1 2;     % Rendah : Ringan->Aman,  Sedang->Aman,  Lebat->Siaga
         2 2 3;     % Sedang : Ringan->Siaga, Sedang->Siaga, Lebat->Bahaya
         3 3 3];    % Tinggi : semua Bahaya

% =========================================================================
% BROADCAST INPUT (dukung skalar maupun array)
% =========================================================================
air  = airCm  + zeros(size(rainMmh));
rain = rainMmh + zeros(size(airCm));
sz   = size(air);
A = air(:);
R = rain(:);
N = numel(A);

if any(A < AIR_MIN | A > AIR_MAX | isnan(A)) || ...
   any(R < RAIN_MIN | R > RAIN_MAX | isnan(R))
  warning('flood_fuzzy_infer:clamp', ...
    ['Input di luar universe (0-300 cm / 0-50 mm/jam) atau NaN: ' ...
     'nilai dijepit ke batas, sama seperti clampf() di firmware.']);
end
A = min(max(A, AIR_MIN), AIR_MAX);
R = min(max(R, RAIN_MIN), RAIN_MAX);

% =========================================================================
% 1) FUZZIFIKASI
% =========================================================================
muAir  = zeros(3, N);
muRain = zeros(3, N);
for i = 1:3
  muAir(i,:)  = trapmf_fw(A, MF_AIR(i,:));
  muRain(i,:) = trapmf_fw(R, MF_RAIN(i,:));
end

% =========================================================================
% 2) EVALUASI ATURAN
%    kekuatan tiap himpunan output = max atas aturan yang menuju ke sana
%    (operator AND = min, agregasi kekuatan = max)
% =========================================================================
strength = zeros(3, N);
for i = 1:3
  for j = 1:3
    k = RULES(i, j);
    strength(k,:) = max(strength(k,:), min(muAir(i,:), muRain(j,:)));
  end
end

% =========================================================================
% 3-5) IMPLIKASI (CLIP) + AGREGASI (MAX) + DEFUZZIFIKASI (CENTROID)
%      z diskret 0:0.1:100, sama dengan RISK_STEP di firmware.
% =========================================================================
z = RISK_MIN:RISK_STEP:RISK_MAX;
num = zeros(1, N);
den = zeros(1, N);

wantDetail = (nargout >= 3) && isscalar(airCm) && isscalar(rainMmh);
aggZ = zeros(numel(z), 1);

for s = 1:numel(z)
  agg = zeros(1, N);
  for k = 1:3
    mu = trapmf_fw(z(s), MF_RISK(k,:));
    agg = max(agg, min(strength(k,:), mu));    % implikasi clip + agregasi max
  end
  num = num + z(s) * agg;
  den = den + agg;
  if wantDetail, aggZ(s) = agg; end
end

scoreVec = num ./ den;
scoreVec(den == 0) = 0;          % tidak ada aturan aktif (seharusnya tidak terjadi)
score = reshape(scoreVec, sz);

% =========================================================================
% KLASIFIKASI STATUS (identik dengan FuzzyMamdani::classify)
% =========================================================================
status = zeros(sz, 'uint8');
status(score >= thAS) = 1;       % SIAGA
status(score >= thSB) = 2;       % BAHAYA

% =========================================================================
% DETAIL (opsional, hanya input skalar)
% =========================================================================
if wantDetail
  detail = struct();
  detail.air      = A;
  detail.rain     = R;
  detail.muAir    = muAir(:,1);
  detail.muRain   = muRain(:,1);
  detail.strength = strength(:,1);
  detail.z        = z;
  detail.agg      = aggZ;
  detail.score    = scoreVec;
  detail.thAS     = thAS;
  detail.thSB     = thSB;
  detail.ruleAlpha  = zeros(3,3);
  for i = 1:3
    for j = 1:3
      detail.ruleAlpha(i,j) = min(muAir(i,1), muRain(j,1));
    end
  end
  detail.ruleOutput = RULES;
  detail.MF_AIR   = MF_AIR;
  detail.MF_RAIN  = MF_RAIN;
  detail.MF_RISK  = MF_RISK;
  detail.RULES    = RULES;
end

end

% =========================================================================
function mu = trapmf_fw(x, p)
%TRAPMF_FW  Trapesium, identik dengan FuzzyMamdani::trapmf() firmware.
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
