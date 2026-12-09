/* ============================================================================
 * KALIBRASI RAIN GAUGE (TIPPING BUCKET) - SKETCH TERPISAH
 * ----------------------------------------------------------------------------
 * Sketch ini HANYA untuk mengukur dan menyimpan nilai "mm per jungkitan".
 * Kode utama (flood_fuzzy.ino) tidak diubah dan tetap dipakai seperti biasa.
 *
 * Cara kerja:
 *   1. Upload sketch ini ke ESP32 (menggantikan firmware utama sementara).
 *   2. Tuang air dengan volume tertentu lewat corong rain gauge.
 *   3. Sketch menghitung jungkitan secara otomatis dan menghitung mm/tip.
 *   4. Nilai disimpan ke NVS (namespace "flood", key "calRainTip").
 *   5. Upload kembali flood_fuzzy.ino -> nilai langsung terbaca otomatis,
 *      karena keduanya memakai namespace & key NVS yang sama.
 *
 * ----------------------------------------------------------------------------
 * WIRING
 * ----------------------------------------------------------------------------
 *   Rain gauge (reed switch) : salah satu kaki -> GPIO 4
 *                              kaki lain       -> GND
 *   (GPIO 4 memakai INPUT_PULLUP internal, jadi tidak perlu resistor pull-up)
 *
 *   Pastikan board yang dipilih di Arduino IDE: ESP32 Dev Module.
 *
 * ----------------------------------------------------------------------------
 * PERINTAH (Serial Monitor, baud 115200, akhiran baris "Newline")
 * ----------------------------------------------------------------------------
 *   HELP                     tampilkan bantuan
 *   STATUS                   nilai tersimpan + jumlah jungkitan sejak boot
 *   START <mL> <diameter_cm> mulai sesi kalibrasi (contoh: START 100 20)
 *   STOP                     selesai: hitung & simpan mm/tip
 *   ABORT                    batalkan sesi tanpa mengubah nilai
 *   COUNT                    hitung jungkitan saja (cek sensor, tanpa volume)
 *   STOP                     (pada mode COUNT) selesai menghitung
 *   SET <mm>                 set mm/tip manual + simpan
 *   RESET                    kembali ke default 0.2 mm/tip + simpan
 *
 * ----------------------------------------------------------------------------
 * RUMUS
 * ----------------------------------------------------------------------------
 *   Luas corong  A = pi * (D/2)^2                     [cm2]
 *   mm per tip   = 10 * volume(mL) / (A * jumlah_tip) [mm/tip]
 *
 *   Contoh: 100 mL, D = 20 cm -> A = 314.16 cm2
 *           16 jungkitan -> 10*100/(314.16*16) = 0.1989 mm/tip
 *
 * ----------------------------------------------------------------------------
 * CATATAN
 * ----------------------------------------------------------------------------
 *   - Debounce 100 ms, sama seperti kode utama. Tuang perlahan agar tidak ada
 *     jungkitan yang terlewat.
 *   - Jendela intensitas di kode utama 10 menit; sketch ini hanya menghitung
 *     jungkitan, jadi tidak terpengaruh jendela tersebut.
 *   - Nilai wajar 0.01 - 10 mm/tip. Di luar itu dianggap salah ukur.
 *   - Data NVS tetap ada walau ganti sketch, kecuali flash di-erase total.
 * ==========================================================================*/
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

// ============================================================================
// KONFIGURASI
// ============================================================================
namespace cfg {
constexpr uint8_t     PIN_RAIN_GAUGE     = 4;        // sama dengan kode utama
constexpr uint32_t    SERIAL_BAUD        = 115200;
constexpr uint32_t    DEBOUNCE_MS        = 100;      // sama dengan kode utama
constexpr float       MM_PER_TIP_DEFAULT = 0.2f;
constexpr float       MM_PER_TIP_MIN     = 0.01f;
constexpr float       MM_PER_TIP_MAX     = 10.0f;
constexpr const char* NVS_NAMESPACE      = "flood";  // namespace kode utama
constexpr const char* NVS_KEY            = "calRainTip";  // key kode utama
}

// ============================================================================
// PENGHITUNG JUNGKITAN (interrupt)
// ============================================================================
namespace RainIsr {
static volatile uint32_t tips   = 0;
static volatile uint32_t lastMs = 0;
static portMUX_TYPE      mux    = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR onTip() {
  const uint32_t now = millis();
  portENTER_CRITICAL_ISR(&mux);
  if (tips == 0 || (now - lastMs) >= cfg::DEBOUNCE_MS) {   // abaikan pantulan
    lastMs = now;
    tips++;
  }
  portEXIT_CRITICAL_ISR(&mux);
}

uint32_t total() {
  portENTER_CRITICAL(&mux);
  const uint32_t n = tips;
  portEXIT_CRITICAL(&mux);
  return n;
}
}

// ============================================================================
// NILAI TERSIMPAN
// ============================================================================
Preferences prefs;
float       gMmPerTip = cfg::MM_PER_TIP_DEFAULT;

void loadValue() {
  prefs.begin(cfg::NVS_NAMESPACE, true);
  gMmPerTip = prefs.getFloat(cfg::NVS_KEY, cfg::MM_PER_TIP_DEFAULT);
  prefs.end();
  if (gMmPerTip < cfg::MM_PER_TIP_MIN || gMmPerTip > cfg::MM_PER_TIP_MAX)
    gMmPerTip = cfg::MM_PER_TIP_DEFAULT;
}

void saveValue(float v) {
  prefs.begin(cfg::NVS_NAMESPACE, false);
  const bool ok = prefs.putFloat(cfg::NVS_KEY, v) == sizeof(float);
  prefs.end();
  gMmPerTip = v;
  if (ok) {
    Serial.printf("tersimpan ke NVS (%s/%s) = %.4f mm/tip\n",
                  cfg::NVS_NAMESPACE, cfg::NVS_KEY, gMmPerTip);
    Serial.println("Upload flood_fuzzy.ino lagi: nilai ini otomatis terbaca.");
  } else {
    Serial.println("GAGAL menulis NVS. Coba lagi.");
  }
}

// ============================================================================
// SESI KALIBRASI
// ============================================================================
struct Session {
  bool     active    = false;
  bool     countOnly = false;
  uint32_t startTips = 0;
  uint32_t seenTips  = 0;
  uint32_t startMs   = 0;
  uint32_t lastMs    = 0;
  float    ml        = 0;
  float    areaCm2   = 0;
} s;

float elapsedSec() { return (millis() - s.startMs) / 1000.0f; }

// ============================================================================
// TAMPILAN
// ============================================================================
void printHelp() {
  Serial.println(F(
    "--- PERINTAH KALIBRASI RAIN GAUGE ---\n"
    "HELP                     bantuan ini\n"
    "STATUS                   nilai tersimpan + jungkitan sejak boot\n"
    "START <mL> <diameter_cm> mulai sesi (contoh: START 100 20)\n"
    "STOP                     selesai: hitung & simpan mm/tip\n"
    "ABORT                    batalkan sesi\n"
    "COUNT                    hitung jungkitan saja (cek sensor)\n"
    "SET <mm>                 set manual + simpan\n"
    "RESET                    default 0.2 mm/tip + simpan\n"
    "-------------------------------------\n"
    "Rumus: mm/tip = 10 x mL / (luas_corong_cm2 x jungkitan)"));
}

void printStatus() {
  const uint32_t up = millis() / 1000;
  Serial.printf("mm/tip tersimpan : %.4f\n", gMmPerTip);
  Serial.printf("Jungkitan        : %lu sejak boot (%.0f menit)\n",
                (unsigned long)RainIsr::total(), up / 60.0f);
  Serial.printf("Pin sensor       : GPIO %u (INPUT_PULLUP, FALLING)\n",
                (unsigned)cfg::PIN_RAIN_GAUGE);
  if (!s.active) {
    Serial.println(F("Sesi             : tidak ada"));
    return;
  }
  const uint32_t n = RainIsr::total() - s.startTips;
  Serial.printf("Sesi             : %s, jungkitan=%lu, waktu=%.0f s\n",
                s.countOnly ? "HITUNG SAJA" : "KALIBRASI",
                (unsigned long)n, elapsedSec());
  if (!s.countOnly) {
    Serial.printf("Volume %.1f mL, luas corong %.2f cm2, setara %.2f mm\n",
                  s.ml, s.areaCm2, 10.0f * s.ml / s.areaCm2);
  }
}

void printLive() {
  const uint32_t n = RainIsr::total() - s.startTips;
  if (n == s.seenTips) return;
  const uint32_t now = millis();
  if (now - s.lastMs < 120) return;          // batasi laju cetak
  s.seenTips = n;
  s.lastMs   = now;
  if (s.countOnly) {
    Serial.printf("  jungkitan: %lu  (%.0f s)\n", (unsigned long)n, elapsedSec());
  } else {
    Serial.printf("  jungkitan: %lu  (%.2f mL/tip | %.0f s)\n",
                  (unsigned long)n, s.ml / (float)n, elapsedSec());
  }
}

// ============================================================================
// LOGIKA SESI
// ============================================================================
void startSession(float ml, float diameterCm) {
  if (s.active) {
    Serial.println(F("GAGAL: sesi masih berjalan. Ketik STOP atau ABORT dulu."));
    return;
  }
  if (!(ml > 0) || !(diameterCm > 0) || !isfinite(ml) || !isfinite(diameterCm)) {
    Serial.println(F("GAGAL: volume dan diameter harus angka > 0."));
    return;
  }
  s.active    = true;
  s.countOnly = false;
  s.ml        = ml;
  s.areaCm2   = PI * (diameterCm / 2.0f) * (diameterCm / 2.0f);
  s.startTips = RainIsr::total();
  s.seenTips  = 0;
  s.startMs   = millis();
  s.lastMs    = s.startMs;

  Serial.println(F("=== SESI KALIBRASI DIMULAI ==="));
  Serial.printf("  Volume     : %.1f mL\n", s.ml);
  Serial.printf("  Corong     : D=%.1f cm, A=%.2f cm2\n", diameterCm, s.areaCm2);
  Serial.printf("  Setara     : %.2f mm curah hujan\n", 10.0f * s.ml / s.areaCm2);
  Serial.println(F("Tuang air perlahan lewat corong (jangan langsung ke bucket)."));
  Serial.println(F("Setelah air habis: ketik STOP"));
}

void startCount() {
  if (s.active) {
    Serial.println(F("GAGAL: sesi masih berjalan. Ketik STOP atau ABORT dulu."));
    return;
  }
  s.active    = true;
  s.countOnly = true;
  s.ml        = 0;
  s.areaCm2   = 0;
  s.startTips = RainIsr::total();
  s.seenTips  = 0;
  s.startMs   = millis();
  s.lastMs    = s.startMs;
  Serial.println(F("=== MODE HITUNG JUNGKITAN ==="));
  Serial.println(F("Jungkitan tampil otomatis. Ketik STOP untuk selesai."));
}

void stopSession() {
  if (!s.active) {
    Serial.println(F("GAGAL: tidak ada sesi. Mulai dengan START <mL> <diameter_cm>."));
    return;
  }
  const uint32_t tips = RainIsr::total() - s.startTips;
  const float    secs = elapsedSec();
  s.active = false;

  if (s.countOnly) {
    Serial.printf("Selesai: %lu jungkitan dalam %.1f detik.\n",
                  (unsigned long)tips, secs);
    Serial.println(F("Mode hitung saja: mm/tip tidak dihitung."));
    return;
  }
  if (tips == 0) {
    Serial.println(F("GAGAL: belum ada jungkitan. Cek wiring GPIO / tuang lebih perlahan."));
    return;
  }

  const float mm = 10.0f * s.ml / (s.areaCm2 * (float)tips);
  Serial.printf("Hasil: %lu jungkitan dalam %.1f detik\n", (unsigned long)tips, secs);
  Serial.printf("       %.2f mL/jungkitan -> %.4f mm/jungkitan\n",
                s.ml / (float)tips, mm);

  if (mm < cfg::MM_PER_TIP_MIN || mm > cfg::MM_PER_TIP_MAX) {
    Serial.println(F("GAGAL: nilai di luar batas wajar (0.01-10 mm). Cek data."));
    Serial.println(F("Tidak disimpan."));
    return;
  }
  saveValue(mm);
}

// ============================================================================
// PARSER PERINTAH
// ============================================================================
int splitArgs(const String& sIn, String out[], int max) {
  int n = 0, i = 0;
  const int total = (int)sIn.length();
  while (i < total && n < max) {
    while (i < total && sIn[i] == ' ') i++;
    const int start = i;
    while (i < total && sIn[i] != ' ') i++;
    if (i > start) out[n++] = sIn.substring(start, i);
  }
  return n;
}

bool parseNumber(const String& str, float& v) {
  if (!str.length()) return false;
  char* end = nullptr;
  v = strtof(str.c_str(), &end);
  return end && end != str.c_str() && *end == '\0';
}

void handle(const String& raw) {
  String a[3];
  const int n = splitArgs(raw, a, 3);
  if (n == 0) return;
  String cmd = a[0];
  cmd.toUpperCase();

  if (cmd == "HELP" || cmd == "?") { printHelp(); return; }
  if (cmd == "STATUS")             { printStatus(); return; }

  if (cmd == "START") {
    float ml = 0, d = 0;
    if (n < 3 || !parseNumber(a[1], ml) || !parseNumber(a[2], d)) {
      Serial.println(F("Format: START <mL> <diameter_corong_cm>  (contoh: START 100 20)"));
      return;
    }
    startSession(ml, d);
    return;
  }

  if (cmd == "COUNT")  { startCount(); return; }
  if (cmd == "STOP")   { stopSession(); return; }

  if (cmd == "ABORT") {
    if (!s.active) { Serial.println(F("Tidak ada sesi yang berjalan.")); return; }
    s.active = false;
    Serial.println(F("Sesi dibatalkan, nilai lama tidak diubah."));
    return;
  }

  if (cmd == "SET") {
    float v = 0;
    if (n < 2 || !parseNumber(a[1], v) ||
        v < cfg::MM_PER_TIP_MIN || v > cfg::MM_PER_TIP_MAX) {
      Serial.println(F("Format: SET <mm>  (0.01 - 10, contoh: SET 0.2)"));
      return;
    }
    saveValue(v);
    return;
  }

  if (cmd == "RESET") {
    saveValue(cfg::MM_PER_TIP_DEFAULT);
    return;
  }

  Serial.println(F("Perintah tidak dikenal. Ketik HELP."));
}

// ============================================================================
// SETUP & LOOP
// ============================================================================
void setup() {
  Serial.begin(cfg::SERIAL_BAUD);
  delay(200);

  loadValue();

  pinMode(cfg::PIN_RAIN_GAUGE, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(cfg::PIN_RAIN_GAUGE),
                  RainIsr::onTip, FALLING);

  Serial.println();
  Serial.println(F("=== KALIBRASI RAIN GAUGE (terpisah) ==="));
  Serial.printf("mm/tip sekarang: %.4f | pin: GPIO %u\n",
                gMmPerTip, (unsigned)cfg::PIN_RAIN_GAUGE);
  printHelp();
  Serial.println(F("\nSiap. Ketik START 100 20 untuk mulai (contoh)."));
}

void loop() {
  if (s.active) printLive();

  while (Serial.available()) {
    static char    line[96];
    static uint8_t len = 0;

    const char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      line[len] = '\0';
      String cmd(line);
      len = 0;
      if (cmd.length()) handle(cmd);
    } else if (len < sizeof(line) - 1) {
      line[len++] = c;
    }
  }

  delay(10);
}
