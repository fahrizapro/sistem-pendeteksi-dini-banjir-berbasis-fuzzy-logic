/*
 * ============================================================================
 * SISTEM DETEKSI BANJIR - FUZZY MAMDANI (ESP32) - SATU FILE
 * ============================================================================
 * Input  : 1x JSN-SR04T (tinggi air) + rain gauge tipping bucket (curah hujan)
 * Output : lampu peringatan (relay), sirine (SSR), LCD 16x2 I2C, Telegram
 * Board  : ESP32 Dev Module
 * Library: "LiquidCrystal I2C" (Frank de Brabander),
 *          "ArduinoJson" (Benoit Blanchon)
 *
 * ----------------------------------------------------------------------------
 * CARA KERJA
 * ----------------------------------------------------------------------------
 * Tiap 5 detik:
 *   baca sensor -> fuzzifikasi -> aturan Mamdani -> defuzzifikasi (centroid)
 *   -> status AMAN/SIAGA/BAHAYA -> lampu & sirine -> LCD -> notifikasi Telegram.
 * Status naik langsung; status turun setelah 3 siklus stabil (anti-flapping).
 *
 * ----------------------------------------------------------------------------
 * TELEGRAM (HANYA NOTIFIKASI)
 * ----------------------------------------------------------------------------
 * - Bot hanya MENGIRIM notifikasi. Tidak ada menu/password/pengaturan lewat
 *   Telegram; semua pengaturan dilakukan dari Serial Monitor.
 * - Penerima otomatis: kirim /start ke bot saat alat online -> chat ID
 *   disimpan di NVS. Bisa juga ditambah manual: CHAT ADD <chat_id>.
 * - /stop di chat pribadi -> berhenti menerima. Di grup diabaikan.
 * - Notifikasi dikirim ke SEMUA penerima terdaftar (broadcast).
 * - Notifikasi: perubahan status (termasuk kembali AMAN), pengingat berkala
 *   Siaga/Bahaya tiap 5 menit, dan peringatan sensor ultrasonik gagal/pulih.
 * - Perintah yang dikirim saat alat mati dilewati setelah boot (initOffset).
 *
 * PERINTAH TELEGRAM (dikirim ke bot oleh penerima)
 *   /start   daftar sebagai penerima notifikasi
 *   /stop    berhenti menerima (khusus chat pribadi)
 *   /info    minta informasi kondisi terkini (tinggi air, hujan, skor, status)
 *   /status  sama dengan /info
 *
 * ----------------------------------------------------------------------------
 * PENGATURAN: SEMUA LEWAT SERIAL MONITOR
 * ----------------------------------------------------------------------------
 * Baud 115200, line ending "Newline" atau "Both NL & CR".
 * Huruf besar/kecil bebas. Perubahan ambang/kalibrasi LANGSUNG disimpan ke NVS.
 *
 * PERINTAH UMUM
 *   HELP / ?          tampilkan daftar perintah
 *   STATUS            baca sensor sekarang + fuzzy + status + konfigurasi
 *   TH                tampilkan ambang fuzzy aktif
 *   VER               info perangkat dan waktu build
 *   WIFI              status WiFi, IP, RSSI, status Telegram
 *   LOG ON | LOG OFF  log periodik tiap siklus ON/OFF
 *   SAVE              simpan ulang ambang + kalibrasi ke NVS
 *   REBOOT            restart ESP32
 *
 * AMBANG FUZZY
 *   SET AS <n>        batas Aman -> Siaga
 *   SET SB <n>        batas Siaga -> Bahaya
 *   SET TH <as> <sb>  atur keduanya sekaligus
 *   PRESET 1|2|3      30/60 (sensitif), 35/65 (normal), 40/70 (konservatif)
 *   RESET TH          kembali ke default 35/65
 *   (nilai otomatis dijaga agar 5 <= AS <= SB-5)
 *
 * KALIBRASI SENSOR
 *   CAL               info kalibrasi + bantuan
 *   CAL DIST          ukur jarak sensor sekarang (cm)
 *   CAL EMPTY         jarak sekarang dijadikan tinggi air 0 cm (saat kering)
 *   CAL LEVEL <cm>    kalibrasi saat tinggi air diketahui (mis. CAL LEVEL 25)
 *   CAL OFFSET <cm>   koreksi tinggi air (+/-), mis. CAL OFFSET -1.5
 *   CAL RAIN <mm>     mm per jungkitan rain gauge (default 0.2)
 *   CAL RESET         kalibrasi ke default
 *   Rumus: tinggi air = jarak_acuan - jarak_ukur + offset
 *   Prosedur: saat kering -> CAL DIST -> CAL EMPTY -> STATUS.
 *             jika ada air dan tingginya diketahui -> CAL LEVEL <cm>.
 *
 * PENERIMA NOTIFIKASI
 *   CHAT LIST         daftar chat ID tersimpan
 *   CHAT ADD <id>     tambah penerima (chat ID grup diawali '-')
 *   CHAT DEL <id>     hapus satu penerima
 *   CHAT CLEAR        hapus semua penerima
 *
 * UJI PERANGKAT
 *   TEST              kirim notifikasi uji (broadcast lewat antrean)
 *   TG                uji kirim Telegram langsung ke semua penerima + hasil
 *   TG <chat_id>      uji kirim langsung ke satu chat ID
 *   TEST LAMP [s]     nyalakan lampu uji (default 3 detik)
 *   TEST SIREN [s]    nyalakan sirine uji (default 3 detik)
 *
 * ----------------------------------------------------------------------------
 * PENYIMPANAN (NVS, namespace "flood")
 * ----------------------------------------------------------------------------
 *   thAS        float   ambang Aman -> Siaga
 *   thSB        float   ambang Siaga -> Bahaya
 *   calHeight   float   jarak acuan sensor (tinggi air 0 cm)
 *   calOffset   float   koreksi tinggi air
 *   calRainTip  float   mm per jungkitan rain gauge
 *   chats       string  daftar chat ID penerima (dipisah koma)
 *   Data tetap tersimpan saat reboot/mati listrik. Hilang hanya jika flash
 *   di-erase total (Erase All Flash / esptool erase_flash).
 *
 * ----------------------------------------------------------------------------
 * SUSUNAN FILE
 * ----------------------------------------------------------------------------
 *   1 Konfigurasi | 2 Fuzzy | 3 Sensor | 4 Aktuator | 5 LCD | 6 Telegram
 *   | 7 Langganan Telegram + Kalibrasi | 8 Konsol Serial | 9 Program utama
 * ============================================================================
 */
#include <Arduino.h>
#include <math.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>

enum FloodStatus : uint8_t { STATUS_AMAN = 0, STATUS_SIAGA = 1, STATUS_BAHAYA = 2 };

// ============================================================================
// BAGIAN 1: KONFIGURASI (SEMUA PARAMETER - UBAH DI SINI SAJA)
// ============================================================================
namespace cfg {

// --- 1.1 Identitas & fitur ---
constexpr const char* DEVICE_NAME   = "Pos Pantau Banjir 01";
constexpr const char* LOCATION_NAME = "Sungai Brantas";
constexpr uint32_t    SERIAL_BAUD   = 115200;
constexpr bool ENABLE_TELEGRAM = true;
constexpr bool ENABLE_SIREN    = true;     // false = sirine mati total (mode uji)
constexpr bool ENABLE_LCD      = true;

// --- 1.2 Pin ---
constexpr uint8_t PIN_TRIG        = 5;     // JSN-SR04T TRIG
constexpr uint8_t PIN_ECHO        = 18;    // JSN-SR04T ECHO (lewat pembagi tegangan)
constexpr uint8_t PIN_RAIN_GAUGE  = 4;     // reed switch rain gauge ke GND
constexpr uint8_t PIN_RELAY_LAMPU = 33;    // relay lampu peringatan
constexpr uint8_t PIN_SSR_SIRINE  = 32;    // SSR sirine
constexpr uint8_t PIN_I2C_SDA     = 21;
constexpr uint8_t PIN_I2C_SCL     = 22;
constexpr bool LAMP_RELAY_ACTIVE_LOW = true;    // relay umumnya active LOW
constexpr bool SIREN_SSR_ACTIVE_LOW  = false;   // SSR umumnya active HIGH

// --- 1.3 WiFi & Telegram ---
constexpr const char* WIFI_SSID     = "NAMA_WIFI";
constexpr const char* WIFI_PASSWORD = "PASSWORD_WIFI";
constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS    = 15000;
constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 10000;
constexpr const char* TELEGRAM_BOT_TOKEN = "123456789:ISI_TOKEN_DARI_BOTFATHER";
constexpr uint8_t     MAX_RECIPIENTS     = 20;         // penerima notifikasi (/start atau CHAT ADD)
constexpr uint32_t TELEGRAM_TIMEOUT_MS   = 8000;
constexpr uint32_t TELEGRAM_LONG_POLL_TIMEOUT_S = 20;  // server menahan koneksi (detik)
constexpr uint32_t TELEGRAM_POLL_TIMEOUT_MS     = 30000; // timeout HTTP (harus > long poll)
constexpr uint32_t TELEGRAM_TASK_STACK          = 10240; // stack task jaringan (byte)

// --- 1.4 Sensor ultrasonik JSN-SR04T ---
constexpr float    SENSOR_HEIGHT_CM_DEFAULT = 400.0f;  // jarak sensor ke dasar (air 0)
float              SENSOR_HEIGHT_CM = SENSOR_HEIGHT_CM_DEFAULT;  // runtime, via CAL
constexpr float    US_MIN_CM        = 25.0f;   // di bawah ini = blind zone / error
constexpr float    US_MAX_CM        = 450.0f;  // di atas ini = tidak valid
constexpr uint8_t  US_SAMPLES       = 5;       // jumlah baca per siklus (diambil median)
constexpr uint8_t  US_MIN_VALID     = 3;       // minimal sampel valid
constexpr uint16_t US_SAMPLE_DELAY_MS = 60;
constexpr uint32_t US_TIMEOUT_US    = 30000;   // batas tunggu echo (~5 m)
constexpr float    US_TEMP_C        = 28.0f;   // suhu udara (kompensasi kecepatan suara)
constexpr float    US_OFFSET_CM_DEFAULT = 0.0f;  // koreksi kalibrasi tinggi air
float              US_OFFSET_CM = US_OFFSET_CM_DEFAULT;        // runtime, via CAL
constexpr uint8_t  SENSOR_FAIL_CONFIRM = 3;    // gagal baca N siklus berturut-turut = sensor rusak

// --- 1.5 Rain gauge (tipping bucket) ---
constexpr float    RAIN_MM_PER_TIP_DEFAULT = 0.2f;  // volume 1x jungkitan (cek datasheet)
float              RAIN_MM_PER_TIP = RAIN_MM_PER_TIP_DEFAULT;  // runtime, via CAL RAIN
constexpr uint32_t RAIN_DEBOUNCE_MS    = 100;
constexpr uint16_t RAIN_WINDOW_MIN     = 10;     // jendela hitung intensitas (menit)
constexpr uint16_t RAIN_MIN_WINDOW_MIN = 2;      // jendela minimum setelah boot
constexpr uint16_t RAIN_BUF_SIZE       = 200;

// --- 1.6 Fuzzy Mamdani ---
constexpr float AIR_MIN  = 0.0f, AIR_MAX  = 300.0f;   // tinggi air (cm)
constexpr float RAIN_MIN = 0.0f, RAIN_MAX = 50.0f;    // curah hujan (mm/jam)
constexpr float RISK_MIN = 0.0f, RISK_MAX = 100.0f;   // skor bahaya
constexpr float RISK_STEP = 0.1f;                      // resolusi defuzzifikasi

// Fungsi keanggotaan trapesium {a, b, c, d}. Segitiga: b == c. Bahu: a==b atau c==d.
constexpr float MF_AIR[3][4] = {      // [0]=Rendah [1]=Sedang [2]=Tinggi
  {   0,   0,  60, 110 },
  {  80, 150, 150, 220 },
  { 190, 240, 300, 300 },
};
constexpr float MF_RAIN[3][4] = {     // [0]=Ringan [1]=Sedang [2]=Lebat
  {  0,   0,   2,   5 },
  {  2, 7.5, 7.5,  13 },
  {  8,  15,  50,  50 },
};
constexpr float MF_RISK[3][4] = {     // [0]=Aman [1]=Siaga [2]=Bahaya
  {  0,   0,  20,  40 },
  { 30,  50,  50,  70 },
  { 60,  80, 100, 100 },
};
// Basis aturan RULES[tinggi air][curah hujan]
//                          Ringan         Sedang         Lebat
constexpr uint8_t RULES[3][3] = {
  /* Rendah */ { STATUS_AMAN,   STATUS_AMAN,   STATUS_SIAGA  },
  /* Sedang */ { STATUS_SIAGA,  STATUS_SIAGA,  STATUS_BAHAYA },
  /* Tinggi */ { STATUS_BAHAYA, STATUS_BAHAYA, STATUS_BAHAYA },
};
constexpr float TH_AMAN_SIAGA_DEFAULT   = 35.0f;   // batas skor Aman -> Siaga (default)
constexpr float TH_SIAGA_BAHAYA_DEFAULT = 65.0f;   // batas skor Siaga -> Bahaya (default)
float TH_AMAN_SIAGA   = TH_AMAN_SIAGA_DEFAULT;     // runtime, diubah lewat Serial (SET ...)
float TH_SIAGA_BAHAYA = TH_SIAGA_BAHAYA_DEFAULT;

// --- 1.7 Aksi per status            [Aman,  Siaga, Bahaya] ---
constexpr bool OUT_SIREN[3]       = { false, false, true };   // sirine (SSR)
constexpr bool OUT_LAMP[3]        = { false, true,  true };   // lampu peringatan (relay)
constexpr bool NOTIF_ON_CHANGE[3] = { true,  true,  true };   // Telegram saat status berubah
constexpr bool NOTIF_REMINDER[3]  = { false, true,  true };   // Telegram pengingat berkala
constexpr const char* STATUS_NAME[3]   = { "AMAN", "SIAGA", "BAHAYA" };
constexpr const char* STATUS_ICON[3]   = { "🟢", "🟡", "🔴" };
constexpr const char* STATUS_ADVICE[3] = {
  "Kondisi normal.",
  "Waspada! Pantau terus dan siapkan evakuasi.",
  "SEGERA EVAKUASI ke tempat yang lebih tinggi!",
};

// --- 1.8 Logika status & waktu ---
constexpr uint32_t SAMPLE_INTERVAL_MS    = 5000;   // periode satu siklus
constexpr uint8_t  STATUS_DOWN_CONFIRM   = 3;      // status boleh TURUN setelah N siklus berturut-turut
constexpr uint16_t TELEGRAM_REMINDER_MIN = 5;      // pengingat saat Siaga/Bahaya
constexpr uint16_t SENSOR_FAIL_ALERT_MIN = 15;     // ulang alert jika sensor rusak

// --- 1.9 LCD 16x2 I2C ---
constexpr uint8_t  LCD_I2C_ADDR   = 0x27;          // coba 0x3F jika layar kosong
constexpr uint8_t  LCD_COLS       = 16;
constexpr uint8_t  LCD_ROWS       = 2;
constexpr uint32_t LCD_REFRESH_MS = 500;
constexpr uint32_t LCD_PAGE_MS    = 3000;          // pergantian halaman 1 <-> 2

}  // namespace cfg

// ============================================================================
// BAGIAN 2: FUZZY MAMDANI
// fuzzifikasi -> aturan (AND=min) -> implikasi (clip) -> agregasi (max) -> centroid
// ============================================================================
struct FuzzyResult {
  float muAir[3], muRain[3];
  float strength[3];          // kekuatan aturan per himpunan output
  float score;                // hasil defuzzifikasi 0-100
  FloodStatus status;
};

class FuzzyMamdani {
public:
  static float trapmf(float x, float a, float b, float c, float d) {
    float naik  = (b > a) ? (x - a) / (b - a) : (x >= b ? 1.0f : 0.0f);
    float turun = (d > c) ? (d - x) / (d - c) : (x <= c ? 1.0f : 0.0f);
    return clamp01(fminf(naik, turun));
  }

  static FloodStatus classify(float score) {
    if (score < cfg::TH_AMAN_SIAGA)   return STATUS_AMAN;
    if (score < cfg::TH_SIAGA_BAHAYA) return STATUS_SIAGA;
    return STATUS_BAHAYA;
  }

  FuzzyResult infer(float airCm, float rainMmh) const {
    FuzzyResult r = {};
    float air  = clampf(airCm,   cfg::AIR_MIN,  cfg::AIR_MAX);
    float rain = clampf(rainMmh, cfg::RAIN_MIN, cfg::RAIN_MAX);

    for (uint8_t i = 0; i < 3; i++) {                       // 1) fuzzifikasi
      r.muAir[i]  = trapmf(air,  cfg::MF_AIR[i][0],  cfg::MF_AIR[i][1],  cfg::MF_AIR[i][2],  cfg::MF_AIR[i][3]);
      r.muRain[i] = trapmf(rain, cfg::MF_RAIN[i][0], cfg::MF_RAIN[i][1], cfg::MF_RAIN[i][2], cfg::MF_RAIN[i][3]);
    }
    for (uint8_t i = 0; i < 3; i++) {                       // 2) evaluasi aturan
      for (uint8_t j = 0; j < 3; j++) {
        uint8_t k = cfg::RULES[i][j];
        r.strength[k] = fmaxf(r.strength[k], fminf(r.muAir[i], r.muRain[j]));
      }
    }
    float num = 0.0f, den = 0.0f;                           // 3-5) clip, max, centroid
    const int n = (int)roundf((cfg::RISK_MAX - cfg::RISK_MIN) / cfg::RISK_STEP);
    for (int s = 0; s <= n; s++) {
      float z = cfg::RISK_MIN + s * cfg::RISK_STEP;
      float agg = 0.0f;
      for (uint8_t k = 0; k < 3; k++) {
        float mu = trapmf(z, cfg::MF_RISK[k][0], cfg::MF_RISK[k][1], cfg::MF_RISK[k][2], cfg::MF_RISK[k][3]);
        agg = fmaxf(agg, fminf(r.strength[k], mu));
      }
      num += z * agg;
      den += agg;
    }
    r.score  = (den > 0.0f) ? (num / den) : 0.0f;
    r.status = classify(r.score);
    return r;
  }

private:
  static float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
  static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
};

// ============================================================================
// BAGIAN 3: SENSOR
// WaterLevelSensor: JSN-SR04T (median beberapa sampel) -> tinggi air
// RainGauge       : tipping bucket (interrupt) -> intensitas hujan mm/jam
// ============================================================================
struct WaterLevel {
  float distCm;     // jarak sensor ke permukaan air (cm), NAN jika gagal
  float levelCm;    // tinggi air (cm), NAN jika gagal
  bool  valid;
};

class WaterLevelSensor {
public:
  void begin() const {
    pinMode(cfg::PIN_TRIG, OUTPUT);
    digitalWrite(cfg::PIN_TRIG, LOW);
    pinMode(cfg::PIN_ECHO, INPUT);
  }

  WaterLevel read() const {
    WaterLevel w;
    w.distCm = medianDistance();
    w.valid  = !isnan(w.distCm);
    if (w.valid) {
      float h = cfg::SENSOR_HEIGHT_CM - w.distCm + cfg::US_OFFSET_CM;
      w.levelCm = h < 0.0f ? 0.0f : h;
    } else {
      w.levelCm = NAN;
    }
    return w;
  }

private:
  static float readOnce() {
    digitalWrite(cfg::PIN_TRIG, LOW);  delayMicroseconds(4);
    digitalWrite(cfg::PIN_TRIG, HIGH); delayMicroseconds(12);
    digitalWrite(cfg::PIN_TRIG, LOW);
    unsigned long us = pulseIn(cfg::PIN_ECHO, HIGH, cfg::US_TIMEOUT_US);
    if (us == 0) return NAN;                                    // tidak ada echo
    const float cmPerUs = (331.3f + 0.606f * cfg::US_TEMP_C) / 10000.0f;
    return us * cmPerUs / 2.0f;
  }

  static float medianDistance() {
    float s[cfg::US_SAMPLES];
    uint8_t n = 0;
    for (uint8_t i = 0; i < cfg::US_SAMPLES; i++) {
      float d = readOnce();
      if (d >= cfg::US_MIN_CM && d <= cfg::US_MAX_CM) s[n++] = d;   // NAN otomatis tertolak
      delay(cfg::US_SAMPLE_DELAY_MS);
    }
    if (n < cfg::US_MIN_VALID) return NAN;
    for (uint8_t i = 1; i < n; i++) {                           // insertion sort
      float key = s[i]; int j = i - 1;
      while (j >= 0 && s[j] > key) { s[j + 1] = s[j]; j--; }
      s[j + 1] = key;
    }
    return (n % 2) ? s[n / 2] : 0.5f * (s[n / 2 - 1] + s[n / 2]);
  }
};

namespace RainIsr {
  static volatile uint32_t tipTime[cfg::RAIN_BUF_SIZE];         // ring buffer waktu jungkitan (ms)
  static volatile uint16_t head = 0;
  static volatile uint16_t count = 0;
  static volatile uint32_t lastTip = 0;
  static volatile uint32_t totalTips = 0;
  static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

  void IRAM_ATTR onTip() {
    uint32_t now = millis();
    portENTER_CRITICAL_ISR(&mux);
    if (totalTips == 0 || (now - lastTip) >= cfg::RAIN_DEBOUNCE_MS) {
      lastTip = now;
      tipTime[head] = now;
      head = (head + 1) % cfg::RAIN_BUF_SIZE;
      if (count < cfg::RAIN_BUF_SIZE) count++;
      totalTips++;
    }
    portEXIT_CRITICAL_ISR(&mux);
  }
}

class RainGauge {
public:
  void begin() const {
    pinMode(cfg::PIN_RAIN_GAUGE, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(cfg::PIN_RAIN_GAUGE), RainIsr::onTip, FALLING);
  }

  // Intensitas hujan (mm/jam) dari jungkitan dalam jendela waktu terakhir
  float mmPerHour() const {
    const uint32_t now = millis();
    const uint32_t maxWin = (uint32_t)cfg::RAIN_WINDOW_MIN * 60000UL;
    const uint32_t minWin = (uint32_t)cfg::RAIN_MIN_WINDOW_MIN * 60000UL;
    uint32_t win = now < maxWin ? now : maxWin;                 // jendela tumbuh sejak boot
    if (win < minWin) win = minWin;

    uint16_t n = 0;
    portENTER_CRITICAL(&RainIsr::mux);
    for (uint16_t i = 0; i < RainIsr::count; i++) {             // dari jungkitan terbaru ke lama
      uint16_t idx = (RainIsr::head + cfg::RAIN_BUF_SIZE - 1 - i) % cfg::RAIN_BUF_SIZE;
      if ((now - RainIsr::tipTime[idx]) <= win) n++; else break;
    }
    portEXIT_CRITICAL(&RainIsr::mux);
    return n * cfg::RAIN_MM_PER_TIP * 3600000.0f / (float)win;
  }
};

// ============================================================================
// BAGIAN 4: AKTUATOR (lampu peringatan via relay, sirine via SSR)
// Pemetaan status -> aksi diatur di config: OUT_LAMP, OUT_SIREN
// ============================================================================
class Actuators {
public:
  void begin() {                    // pastikan OFF sebelum pin dijadikan output
    initPin(cfg::PIN_RELAY_LAMPU, cfg::LAMP_RELAY_ACTIVE_LOW);
    initPin(cfg::PIN_SSR_SIRINE,  cfg::SIREN_SSR_ACTIVE_LOW);
    lampOn = sirenOn = false;
  }
  void apply(FloodStatus status) {
    lampOn  = cfg::OUT_LAMP[status];
    sirenOn = cfg::ENABLE_SIREN && cfg::OUT_SIREN[status];
    drive(cfg::PIN_RELAY_LAMPU, cfg::LAMP_RELAY_ACTIVE_LOW, lampOn);
    drive(cfg::PIN_SSR_SIRINE,  cfg::SIREN_SSR_ACTIVE_LOW,  sirenOn);
  }
  bool isLampOn()  const { return lampOn; }
  bool isSirenOn() const { return sirenOn; }

private:
  bool lampOn = false, sirenOn = false;
  static void initPin(uint8_t pin, bool activeLow) {
    digitalWrite(pin, activeLow ? HIGH : LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, activeLow ? HIGH : LOW);
  }
  static void drive(uint8_t pin, bool activeLow, bool on) {
    digitalWrite(pin, (on != activeLow) ? HIGH : LOW);
  }
};

// ============================================================================
// BAGIAN 5: LCD 16x2 I2C (2 halaman bergantian)
// Halaman 1: tinggi air, curah hujan, status & skor
// Halaman 2: jarak sensor, status WiFi & Telegram
// ============================================================================
struct DisplayData {
  float levelCm = NAN, distCm = NAN;
  float rainMmh = 0, score = 0;
  FloodStatus status = STATUS_AMAN;
  bool sensorFail = false;
  bool wifiOk = false;
  const char* telegramState = "--";   // "OK" / "ERR" / "OFF"
};

class DisplayLCD {
public:
  void begin() {
    if (!cfg::ENABLE_LCD) return;
    Wire.begin(cfg::PIN_I2C_SDA, cfg::PIN_I2C_SCL);
    lcd.init();
    lcd.backlight();
    lcd.clear();
  }

  void message(const char* line1, const char* line2 = "") {
    if (!cfg::ENABLE_LCD) return;
    printLine(0, line1);
    printLine(1, line2);
  }

  void refresh(const DisplayData& d) {      // panggil sesering mungkin; laju dibatasi internal
    if (!cfg::ENABLE_LCD) return;
    uint32_t now = millis();
    if (now - lastRefresh < cfg::LCD_REFRESH_MS) return;
    lastRefresh = now;
    if (now - lastPage >= cfg::LCD_PAGE_MS) { page ^= 1; lastPage = now; }
    (page == 0) ? drawPage1(d) : drawPage2(d);
  }

private:
  LiquidCrystal_I2C lcd{cfg::LCD_I2C_ADDR, cfg::LCD_COLS, cfg::LCD_ROWS};
  uint32_t lastRefresh = 0, lastPage = 0;
  uint8_t page = 0;

  void printLine(uint8_t row, const char* text) {
    char buf[cfg::LCD_COLS + 1];
    snprintf(buf, sizeof(buf), "%-*.*s", cfg::LCD_COLS, cfg::LCD_COLS, text);
    lcd.setCursor(0, row);
    lcd.print(buf);
  }
  static void num(char* out, size_t n, const char* fmt, float v) {   // NAN -> "---"
    if (isnan(v)) snprintf(out, n, "---"); else snprintf(out, n, fmt, v);
  }

  void drawPage1(const DisplayData& d) {
    char l0[40], l1[40], a[8], h[8];
    if (d.sensorFail) {
      printLine(0, "!! SENSOR ERROR!");
      snprintf(l1, sizeof(l1), "Tahan:%s", cfg::STATUS_NAME[d.status]);
      printLine(1, l1);
      return;
    }
    num(a, sizeof(a), "%3.0f", d.levelCm);
    num(h, sizeof(h), "%4.1f", d.rainMmh);
    snprintf(l0, sizeof(l0), "Air:%scm H:%s", a, h);
    snprintf(l1, sizeof(l1), "%-7s Skor:%3.0f", cfg::STATUS_NAME[d.status], d.score);
    printLine(0, l0);
    printLine(1, l1);
  }

  void drawPage2(const DisplayData& d) {
    char l0[40], l1[40], a[8];
    num(a, sizeof(a), "%3.0f", d.distCm);
    snprintf(l0, sizeof(l0), "Jarak:%s cm", a);
    snprintf(l1, sizeof(l1), "WiFi:%s Tg:%s", d.wifiOk ? "OK" : "--", d.telegramState);
    printLine(0, l0);
    printLine(1, l1);
  }
};

// ============================================================================
// BAGIAN 6: TELEGRAM (hanya kirim notifikasi)
// 6.1 Daftar penerima (NVS)
// 6.2 Transport API Telegram
// 6.3 Pengirim broadcast (task terpisah)
// ============================================================================

// --- 6.1 Daftar penerima -----------------------------------------------------
class Recipients {
public:
  void load() {
    if (!mux) mux = xSemaphoreCreateMutex();
    prefs.begin("flood", false);
    String csv = prefs.getString("chats", "");
    lock();
    n = 0;
    int start = 0;
    while (start < (int)csv.length() && n < cfg::MAX_RECIPIENTS) {
      int comma = csv.indexOf(',', start);
      if (comma < 0) comma = (int)csv.length();
      String id = csv.substring(start, comma);
      id.trim();
      if (id.length()) list[n++] = id;
      start = comma + 1;
    }
    unlock();
  }

  bool contains(const String& chat) const {
    lock();
    const bool found = containsLocked(chat);
    unlock();
    return found;
  }

  bool add(const String& chat) {
    lock();
    bool ok = false;
    if (!containsLocked(chat) && n < cfg::MAX_RECIPIENTS) {
      list[n++] = chat;
      ok = true;
    }
    unlock();
    if (ok) save();
    return ok;
  }

  bool remove(const String& chat) {
    bool ok = false;
    lock();
    for (uint8_t i = 0; i < n; i++) {
      if (list[i] != chat) continue;
      for (uint8_t j = i; j + 1 < n; j++) list[j] = list[j + 1];
      list[--n] = "";
      ok = true;
      break;
    }
    unlock();
    if (ok) save();
    return ok;
  }

  uint8_t count() const { lock(); const uint8_t v = n; unlock(); return v; }
  bool full() const { lock(); const bool v = n >= cfg::MAX_RECIPIENTS; unlock(); return v; }

  String chatAt(uint8_t i) const {          // salinan aman untuk task lain
    String s;
    lock();
    if (i < n) s = list[i];
    unlock();
    return s;
  }

private:
  Preferences prefs;
  String list[cfg::MAX_RECIPIENTS];
  uint8_t n = 0;
  mutable SemaphoreHandle_t mux = nullptr;

  void lock() const { if (mux) xSemaphoreTake(mux, portMAX_DELAY); }
  void unlock() const { if (mux) xSemaphoreGive(mux); }

  bool containsLocked(const String& chat) const {
    for (uint8_t i = 0; i < n; i++) if (list[i] == chat) return true;
    return false;
  }

  void save() {
    String csv;
    lock();
    for (uint8_t i = 0; i < n; i++) {
      if (i) csv += ',';
      csv += list[i];
    }
    unlock();
    prefs.putString("chats", csv);
  }
};

// --- 6.2 Transport API Telegram ---------------------------------------------
class TelegramNotifier {
public:
  bool connectWiFi() {              // dipanggil saat boot (menunggu maks WIFI_CONNECT_TIMEOUT_MS)
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfg::WIFI_SSID, cfg::WIFI_PASSWORD);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < cfg::WIFI_CONNECT_TIMEOUT_MS) delay(250);
    lastReconnect = millis();
    return WiFi.status() == WL_CONNECTED;
  }

  bool wifiConnected() const { return WiFi.status() == WL_CONNECTED; }

  void maintain() {                 // WiFi reconnect saja (retry kirim oleh sender)
    uint32_t now = millis();
    if (!wifiConnected() && now - lastReconnect >= cfg::WIFI_RECONNECT_INTERVAL_MS) {
      lastReconnect = now;
      WiFi.reconnect();
    }
  }

  // --- Transport dasar (dipakai pengirim & langganan) ---
  bool sendTo(const String& chatId, const String& text) {
    if (!cfg::ENABLE_TELEGRAM) return false;
    String body = String("chat_id=") + chatId + "&text=" + urlEncode(text);
    return post("sendMessage", body);
  }

  bool getUpdates(const String& query, String& out,
                  uint32_t readTimeoutMs = cfg::TELEGRAM_POLL_TIMEOUT_MS) {
    if (!cfg::ENABLE_TELEGRAM) return false;
    String url = String("https://api.telegram.org/bot") + cfg::TELEGRAM_BOT_TOKEN + "/getUpdates?" + query;
    return get(url, out, readTimeoutMs);
  }

  const char* state() const {
    if (!cfg::ENABLE_TELEGRAM) return "OFF";
    return lastOk ? "OK" : "ERR";
  }

private:
  bool lastOk = true;
  uint32_t lastReconnect = 0;

  bool post(const String& method, const String& body) {
    if (!wifiConnected()) return false;
    WiFiClientSecure client;
    client.setInsecure();           // tanpa verifikasi sertifikat (praktis untuk ESP32)
    HTTPClient http;
    http.setConnectTimeout(cfg::TELEGRAM_TIMEOUT_MS);
    http.setTimeout(cfg::TELEGRAM_TIMEOUT_MS);

    String url = String("https://api.telegram.org/bot") + cfg::TELEGRAM_BOT_TOKEN + "/" + method;
    int code = -1;
    if (http.begin(client, url)) {
      http.addHeader("Content-Type", "application/x-www-form-urlencoded");
      code = http.POST(body);
      http.end();
    }
    lastOk = (code == 200);
    if (!lastOk) Serial.printf("[TELEGRAM] %s gagal (HTTP %d)\n", method.c_str(), code);
    return lastOk;
  }

  bool get(const String& url, String& out, uint32_t readTimeoutMs = cfg::TELEGRAM_TIMEOUT_MS) {
    if (!wifiConnected()) return false;
    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(readTimeoutMs);
    if (!http.begin(client, url)) return false;
    int code = http.GET();
    if (code == 200) out = http.getString();
    http.end();
    if (code != 200) Serial.printf("[TELEGRAM] GET gagal (HTTP %d)\n", code);
    return code == 200;
  }

  static String urlEncode(const String& s) {
    static const char* hex = "0123456789ABCDEF";
    String out;
    out.reserve(s.length() * 3);
    for (size_t i = 0; i < s.length(); i++) {
      uint8_t c = (uint8_t)s[i];
      if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
      else { out += '%'; out += hex[c >> 4]; out += hex[c & 0x0F]; }
    }
    return out;
  }
};

// --- 6.3 Pengirim broadcast (antrean + task, tidak memblokir loop sensor) ----
class TelegramSender {
public:
  void begin(TelegramNotifier* notifier, Recipients* recipients) {
    tg = notifier;
    rcpt = recipients;
    if (!cfg::ENABLE_TELEGRAM) return;
    queue = xQueueCreate(QUEUE_LEN, sizeof(char*));
    if (!queue) { Serial.println("[TELEGRAM] gagal membuat antrean kirim"); return; }
    xTaskCreatePinnedToCore(taskEntry, "tg-send", cfg::TELEGRAM_TASK_STACK, this, 1, nullptr, 0);
  }

  bool send(const String& text) {         // cepat: hanya masuk antrean
    if (!cfg::ENABLE_TELEGRAM || !queue) return false;
    char* copy = strdup(text.c_str());
    if (!copy) return false;
    if (xQueueSend(queue, &copy, 0) != pdTRUE) {       // penuh: buang yang terlama
      char* old = nullptr;
      if (xQueueReceive(queue, &old, 0) == pdTRUE) free(old);
      if (xQueueSend(queue, &copy, 0) != pdTRUE) { free(copy); return false; }
    }
    return true;
  }

private:
  static const uint8_t QUEUE_LEN = 4;
  TelegramNotifier* tg = nullptr;
  Recipients* rcpt = nullptr;
  QueueHandle_t queue = nullptr;

  static void taskEntry(void* arg) { static_cast<TelegramSender*>(arg)->run(); }

  void run() {
    for (;;) {
      char* msg = nullptr;
      if (xQueueReceive(queue, &msg, portMAX_DELAY) != pdTRUE || !msg) continue;
      broadcast(String(msg));
      free(msg);
    }
  }

  void broadcast(const String& text) {
    if (!rcpt || rcpt->count() == 0) return;
    for (uint8_t i = 0; i < rcpt->count(); i++) {
      bool ok = false;
      for (uint8_t attempt = 0; attempt < 2 && !ok; attempt++) {
        ok = tg->sendTo(rcpt->chatAt(i), text);
        if (!ok) vTaskDelay(pdMS_TO_TICKS(800));
      }
    }
  }
};

// ============================================================================
// BAGIAN 7: LANGGANAN TELEGRAM + KALIBRASI
// - Alat hanya MENGIRIM notifikasi; tidak ada menu/password di Telegram.
// - /start = daftar penerima, /stop = berhenti (khusus chat pribadi)
// - Ambang & kalibrasi diubah lewat Serial Monitor (BAGIAN 8).
// ============================================================================
namespace Thresholds {
  Preferences prefs;

  void clampValues() {                 // jaga 5 <= AS <= SB-5 <= 90
    if (cfg::TH_SIAGA_BAHAYA < 10.0f) cfg::TH_SIAGA_BAHAYA = 10.0f;
    if (cfg::TH_SIAGA_BAHAYA > 95.0f) cfg::TH_SIAGA_BAHAYA = 95.0f;
    if (cfg::TH_AMAN_SIAGA < 5.0f)    cfg::TH_AMAN_SIAGA   = 5.0f;
    const float maxAS = cfg::TH_SIAGA_BAHAYA - 5.0f;
    if (cfg::TH_AMAN_SIAGA > maxAS)   cfg::TH_AMAN_SIAGA   = maxAS;
  }

  void load() {
    prefs.begin("flood", false);
    cfg::TH_AMAN_SIAGA   = prefs.getFloat("thAS", cfg::TH_AMAN_SIAGA_DEFAULT);
    cfg::TH_SIAGA_BAHAYA = prefs.getFloat("thSB", cfg::TH_SIAGA_BAHAYA_DEFAULT);
    clampValues();
  }

  void save() {
    prefs.putFloat("thAS", cfg::TH_AMAN_SIAGA);
    prefs.putFloat("thSB", cfg::TH_SIAGA_BAHAYA);
  }

  void reset() {
    cfg::TH_AMAN_SIAGA   = cfg::TH_AMAN_SIAGA_DEFAULT;
    cfg::TH_SIAGA_BAHAYA = cfg::TH_SIAGA_BAHAYA_DEFAULT;
    clampValues();
  }
}

// --- Kalibrasi (NVS, diubah lewat Serial: CAL ...) ---------------------------
namespace Calibration {
  Preferences prefs;

  void clampValues() {
    if (cfg::SENSOR_HEIGHT_CM < 20.0f)   cfg::SENSOR_HEIGHT_CM = 20.0f;
    if (cfg::SENSOR_HEIGHT_CM > 1000.0f) cfg::SENSOR_HEIGHT_CM = 1000.0f;
    if (cfg::US_OFFSET_CM < -100.0f)     cfg::US_OFFSET_CM = -100.0f;
    if (cfg::US_OFFSET_CM > 100.0f)      cfg::US_OFFSET_CM = 100.0f;
    if (cfg::RAIN_MM_PER_TIP < 0.01f)    cfg::RAIN_MM_PER_TIP = 0.01f;
    if (cfg::RAIN_MM_PER_TIP > 10.0f)    cfg::RAIN_MM_PER_TIP = 10.0f;
  }

  void load() {
    prefs.begin("flood", false);
    cfg::SENSOR_HEIGHT_CM = prefs.getFloat("calHeight", cfg::SENSOR_HEIGHT_CM_DEFAULT);
    cfg::US_OFFSET_CM     = prefs.getFloat("calOffset", cfg::US_OFFSET_CM_DEFAULT);
    cfg::RAIN_MM_PER_TIP  = prefs.getFloat("calRainTip", cfg::RAIN_MM_PER_TIP_DEFAULT);
    clampValues();
  }

  void save() {
    prefs.putFloat("calHeight", cfg::SENSOR_HEIGHT_CM);
    prefs.putFloat("calOffset", cfg::US_OFFSET_CM);
    prefs.putFloat("calRainTip", cfg::RAIN_MM_PER_TIP);
  }

  void reset() {
    cfg::SENSOR_HEIGHT_CM = cfg::SENSOR_HEIGHT_CM_DEFAULT;
    cfg::US_OFFSET_CM     = cfg::US_OFFSET_CM_DEFAULT;
    cfg::RAIN_MM_PER_TIP  = cfg::RAIN_MM_PER_TIP_DEFAULT;
    save();
  }
}

// Info kondisi terkini untuk perintah Telegram /info (definisi di BAGIAN 9).
String buildInfoMessage();

// --- 7.2 Langganan notifikasi (polling /start, tanpa menu) --------------------
class TelegramSubscriber {
public:
  void begin(TelegramNotifier* notifier, Recipients* recipients) {
    tg = notifier;
    rcpt = recipients;
  }

  // Long polling di task terpisah (core 0): /start langsung diproses
  void start() {
    if (!cfg::ENABLE_TELEGRAM) return;
    xTaskCreatePinnedToCore(taskEntry, "tg-poll", cfg::TELEGRAM_TASK_STACK, this, 1, nullptr, 0);
  }

private:
  TelegramNotifier* tg = nullptr;
  Recipients* rcpt = nullptr;
  uint32_t offset = 0;
  bool offsetReady = false;

  static void taskEntry(void* arg) { static_cast<TelegramSubscriber*>(arg)->run(); }

  void run() {
    for (;;) {
      if (!tg->wifiConnected()) { vTaskDelay(pdMS_TO_TICKS(500)); continue; }
      if (!offsetReady) {
        if (!initOffset()) vTaskDelay(pdMS_TO_TICKS(2000));   // gagal: jangan spam API
        continue;
      }
      if (!pollOnce()) vTaskDelay(pdMS_TO_TICKS(3000));       // gagal: jeda sebelum ulang
    }
  }

  bool pollOnce() {
    String resp;
    String query = String("offset=") + String(offset) +
                   "&limit=10&timeout=" + String(cfg::TELEGRAM_LONG_POLL_TIMEOUT_S);
    if (!tg->getUpdates(query, resp)) return false;

#if ARDUINOJSON_VERSION_MAJOR >= 7
    JsonDocument doc;
#else
    DynamicJsonDocument doc(8192);
#endif
    if (deserializeJson(doc, resp)) return true;

    for (JsonObject upd : doc["result"].as<JsonArray>()) {
      const uint32_t id = upd["update_id"].as<uint32_t>();
      if (id >= offset) offset = id + 1;
      if (upd.containsKey("message")) handleMessage(upd["message"].as<JsonObject>());
    }
    return true;
  }

  static String chatIdOf(JsonObject chat) {
    return String(chat["id"].as<long long>());
  }

  bool initOffset() {                  // lewati perintah lama setelah reboot
    String resp;
    if (!tg->getUpdates("offset=-1&limit=1&timeout=0", resp, 5000)) return false;
#if ARDUINOJSON_VERSION_MAJOR >= 7
    JsonDocument doc;
#else
    DynamicJsonDocument doc(1024);
#endif
    if (deserializeJson(doc, resp)) return false;
    JsonArray arr = doc["result"].as<JsonArray>();
    offset = arr.size() ? arr[0]["update_id"].as<uint32_t>() + 1 : 0;
    offsetReady = true;
    return true;
  }

  static bool isCommand(const String& text, const char* cmd) {
    if (!text.startsWith(cmd)) return false;
    const size_t n = strlen(cmd);
    return text.length() == n || text[n] == '@' || text[n] == ' ';
  }

  void handleMessage(JsonObject msg) {
    if (msg["from"]["is_bot"].as<bool>()) return;
    const String chat = chatIdOf(msg["chat"].as<JsonObject>());
    String text = msg["text"] | "";
    text.trim();
    if (!text.length()) return;

    if (isCommand(text, "/start")) {
      if (rcpt->contains(chat)) {
        tg->sendTo(chat, "✅ Anda sudah terdaftar sebagai penerima notifikasi.");
        return;
      }
      if (rcpt->full()) {
        tg->sendTo(chat, "❌ Kuota penerima penuh. Hubungi admin alat.");
        return;
      }
      rcpt->add(chat);
      tg->sendTo(chat, "✅ Terdaftar sebagai penerima notifikasi banjir.\n"
                       "Kirim /info kapan saja untuk melihat kondisi terkini.");
      return;
    }

    if (isCommand(text, "/info") || isCommand(text, "/status")) {
      if (!rcpt->contains(chat)) {
        tg->sendTo(chat, "Kirim /start dulu untuk mendaftar, lalu /info.");
        return;
      }
      tg->sendTo(chat, buildInfoMessage());
      return;
    }

    if (isCommand(text, "/stop")) {
      if (chat.startsWith("-")) return;      // di grup, jangan hapus langganan grup
      if (rcpt->remove(chat))
        tg->sendTo(chat, "❌ Berhenti menerima notifikasi. Kirim /start untuk mendaftar lagi.");
      else
        tg->sendTo(chat, "Anda belum terdaftar. Kirim /start dulu.");
    }
  }
};

// ============================================================================
// BAGIAN 9: PROGRAM UTAMA
// ============================================================================
FuzzyMamdani      fuzzy;
WaterLevelSensor  waterSensor;
RainGauge         rainGauge;
Actuators         actuators;
DisplayLCD        lcdUi;
TelegramNotifier  telegram;
Recipients        recipients;
TelegramSender    telegramSender;
TelegramSubscriber telegramSub;
bool              gLog = true;        // log periodik ke Serial (LOG ON/OFF)

struct SystemState {
  FloodStatus active = STATUS_AMAN;   // status yang sedang berlaku
  bool     initialized = false;       // sudah ada pembacaan valid pertama?
  uint8_t  downCount = 0;             // siklus berturut-turut dengan status lebih rendah
  uint32_t lastNotifMs = 0;
  uint32_t lastUpdateMs = 0;          // waktu siklus terakhir (untuk /info)
  uint8_t  failCount = 0;             // gagal baca berturut-turut
  bool     sensorFailed = false;
  uint32_t lastSensorAlertMs = 0;
} st;

DisplayData view;                      // data untuk LCD

// Naik status: langsung. Turun status: harus stabil STATUS_DOWN_CONFIRM siklus.
bool updateStatus(FloodStatus candidate) {
  if (!st.initialized) {
    st.active = candidate; st.initialized = true; st.downCount = 0;
    return true;
  }
  if (candidate > st.active) {
    st.active = candidate; st.downCount = 0;
    return true;
  }
  if (candidate < st.active) {
    if (++st.downCount >= cfg::STATUS_DOWN_CONFIRM) {
      st.active = candidate; st.downCount = 0;
      return true;
    }
    return false;
  }
  st.downCount = 0;
  return false;
}

String buildStatusMessage(const WaterLevel& w, float rain, const FuzzyResult& r) {
  char buf[420];
  snprintf(buf, sizeof(buf),
           "%s STATUS: %s\n"
           "%s\n"
           "Lokasi       : %s\n"
           "Tinggi air   : %.0f cm\n"
           "Curah hujan  : %.1f mm/jam\n"
           "Skor fuzzy   : %.1f / 100\n"
           "Jarak sensor : %.0f cm\n\n"
           "%s",
           cfg::STATUS_ICON[st.active], cfg::STATUS_NAME[st.active],
           cfg::DEVICE_NAME, cfg::LOCATION_NAME,
           w.levelCm, rain, r.score, w.distCm,
           cfg::STATUS_ADVICE[st.active]);
  return String(buf);
}

// Info ringkas untuk perintah Telegram /info (memakai data siklus terakhir).
String buildInfoMessage() {
  if (st.lastUpdateMs == 0)
    return String("⏳ Data sensor belum tersedia. Coba lagi beberapa detik.");

  char age[28];
  const uint32_t sec = (millis() - st.lastUpdateMs) / 1000UL;
  if (sec < 2) snprintf(age, sizeof(age), "baru saja");
  else         snprintf(age, sizeof(age), "%lu detik lalu", (unsigned long)sec);

  char buf[560];
  if (view.sensorFail) {
    snprintf(buf, sizeof(buf),
             "📊 INFO %s\n"
             "%s\n"
             "Status       : %s %s\n"
             "Tinggi air   : --- (sensor gagal)\n"
             "Curah hujan  : %.1f mm/jam\n"
             "Skor fuzzy   : %.1f / 100\n"
             "Ambang       : AS %.0f | SB %.0f\n"
             "Lampu/Sirine : %s / %s\n"
             "Data         : %s",
             cfg::DEVICE_NAME, cfg::LOCATION_NAME,
             cfg::STATUS_ICON[st.active], cfg::STATUS_NAME[st.active],
             view.rainMmh, view.score,
             cfg::TH_AMAN_SIAGA, cfg::TH_SIAGA_BAHAYA,
             actuators.isLampOn() ? "ON" : "OFF",
             actuators.isSirenOn() ? "ON" : "OFF",
             age);
  } else {
    snprintf(buf, sizeof(buf),
             "📊 INFO %s\n"
             "%s\n"
             "Status       : %s %s\n"
             "Tinggi air   : %.0f cm\n"
             "Curah hujan  : %.1f mm/jam\n"
             "Skor fuzzy   : %.1f / 100\n"
             "Jarak sensor : %.0f cm\n"
             "Ambang       : AS %.0f | SB %.0f\n"
             "Lampu/Sirine : %s / %s\n"
             "Data         : %s",
             cfg::DEVICE_NAME, cfg::LOCATION_NAME,
             cfg::STATUS_ICON[st.active], cfg::STATUS_NAME[st.active],
             view.levelCm, view.rainMmh, view.score, view.distCm,
             cfg::TH_AMAN_SIAGA, cfg::TH_SIAGA_BAHAYA,
             actuators.isLampOn() ? "ON" : "OFF",
             actuators.isSirenOn() ? "ON" : "OFF",
             age);
  }
  return String(buf);
}

void sendNotification(const String& msg) {
  telegramSender.send(msg);           // broadcast ke semua penerima (antrean)
  st.lastNotifMs = millis();
}

// Satu siklus: baca -> fuzzy -> status -> output -> LCD -> Telegram
void runCycle() {
  const uint32_t now = millis();

  // 1) BACA SENSOR
  WaterLevel w = waterSensor.read();
  float rain = rainGauge.mmPerHour();

  if (!w.valid) {                                         // sensor gagal baca
    st.failCount++;
    if (gLog) Serial.printf("[SENSOR] gagal baca (%u/%u)\n", (unsigned)st.failCount, (unsigned)cfg::SENSOR_FAIL_CONFIRM);
    if (st.failCount < cfg::SENSOR_FAIL_CONFIRM) return;  // gangguan sesaat: abaikan, status tetap
    view.levelCm = NAN;  view.distCm = NAN;  view.rainMmh = rain;
    view.sensorFail = true;  view.status = st.active;
    st.lastUpdateMs = now;
    lcdUi.refresh(view);
    bool due = !st.sensorFailed ||
               (now - st.lastSensorAlertMs >= (uint32_t)cfg::SENSOR_FAIL_ALERT_MIN * 60000UL);
    if (due) {
      st.sensorFailed = true;
      st.lastSensorAlertMs = now;
      telegramSender.send(String("⚠️ ") + cfg::DEVICE_NAME + ": SENSOR ULTRASONIK GAGAL. "
                    "Status terakhir dipertahankan (" + cfg::STATUS_NAME[st.active] + "). Cek perangkat!");
    }
    return;
  }
  st.failCount = 0;
  if (st.sensorFailed) {                                  // sensor pulih
    st.sensorFailed = false;
    telegramSender.send(String("✅ ") + cfg::DEVICE_NAME + ": sensor ultrasonik kembali normal.");
  }
  view.sensorFail = false;
  view.levelCm = w.levelCm;  view.distCm = w.distCm;  view.rainMmh = rain;

  // 2) FUZZY MAMDANI
  FuzzyResult r = fuzzy.infer(w.levelCm, rain);

  // 3) STATUS (anti-flapping)
  bool changed = updateStatus(r.status);

  // 4) OUTPUT FISIK (sebelum Telegram agar tidak tertunda koneksi internet)
  actuators.apply(st.active);

  // 5) LCD
  view.score = r.score;
  view.status = st.active;
  lcdUi.refresh(view);
  st.lastUpdateMs = now;

  if (gLog)
    Serial.printf("[%lus] jarak=%.0fcm air=%.1fcm | hujan=%.1fmm/j | skor=%.1f | %s | sirine=%d lampu=%d\n",
                  now / 1000UL, w.distCm, w.levelCm, rain, r.score, cfg::STATUS_NAME[st.active],
                  actuators.isSirenOn(), actuators.isLampOn());

  // 6) TELEGRAM: saat status berubah, atau pengingat berkala
  bool onChange = changed && cfg::NOTIF_ON_CHANGE[st.active];
  bool reminder = !changed && cfg::NOTIF_REMINDER[st.active] &&
                  (now - st.lastNotifMs >= (uint32_t)cfg::TELEGRAM_REMINDER_MIN * 60000UL);
  if (onChange || reminder) sendNotification(buildStatusMessage(w, rain, r));
}

// ============================================================================
// BAGIAN 8: KONSOL SERIAL (semua pengaturan lewat Serial Monitor)
// Ketik HELP + Enter. Perubahan ambang/kalibrasi langsung disimpan ke NVS.
// ============================================================================
namespace Cli {
  char line[96];
  uint8_t len = 0;

  // ---------- utilitas ----------
  int splitArgs(const String& s, String out[], int max) {
    int n = 0, i = 0;
    const int total = (int)s.length();
    while (i < total && n < max) {
      while (i < total && s[i] == ' ') i++;
      const int start = i;
      while (i < total && s[i] != ' ') i++;
      if (i > start) out[n++] = s.substring(start, i);
    }
    return n;
  }

  bool parseNumber(const String& s, float& v) {
    if (!s.length()) return false;
    char* end = nullptr;
    v = strtof(s.c_str(), &end);
    return end && end != s.c_str() && *end == '\0';
  }

  bool validChatId(const String& s) {
    if (s.length() < 1 || s.length() > 20) return false;
    int i = (s[0] == '-') ? 1 : 0;
    if (i >= (int)s.length()) return false;
    for (; i < (int)s.length(); i++)
      if (s[i] < '0' || s[i] > '9') return false;
    return true;
  }

  void prompt() { Serial.print(F("\n> ")); }

  // ---------- tampilan ----------
  void printHelp() {
    Serial.println(F(
      "--- PERINTAH ---\n"
      "STATUS           baca sensor & tampilkan kondisi\n"
      "TH               tampilkan ambang fuzzy\n"
      "SET AS <n>       ambang Aman->Siaga\n"
      "SET SB <n>       ambang Siaga->Bahaya\n"
      "SET TH <as> <sb> atur keduanya\n"
      "PRESET 1|2|3     30/60, 35/65, 40/70\n"
      "RESET TH         ambang default 35/65\n"
      "CAL              info kalibrasi\n"
      "CAL DIST         ukur jarak sensor\n"
      "CAL EMPTY        jarak sekarang = air 0 cm\n"
      "CAL LEVEL <cm>   kalibrasi tinggi air diketahui\n"
      "CAL OFFSET <cm>  koreksi tinggi air (+/-)\n"
      "CAL RAIN <mm>    mm per jungkitan\n"
      "CAL RESET        kalibrasi default\n"
      "CHAT LIST        daftar penerima\n"
      "CHAT ADD <id>    tambah penerima\n"
      "CHAT DEL <id>    hapus penerima\n"
      "CHAT CLEAR       hapus semua penerima\n"
      "TEST             kirim notifikasi uji\n"
      "TG [chat_id]     uji kirim Telegram langsung + hasil\n"
      "TEST LAMP [s]    uji lampu (default 3 detik)\n"
      "TEST SIREN [s]   uji sirine (default 3 detik)\n"
      "WIFI             status WiFi\n"
      "LOG ON|OFF       log periodik\n"
      "SAVE             simpan ulang ke NVS\n"
      "REBOOT           restart ESP32\n"
      "----------------"));
  }

  void printVersion() {
    Serial.println(F("--- INFO ---"));
    Serial.printf("Perangkat : %s\n", cfg::DEVICE_NAME);
    Serial.printf("Lokasi    : %s\n", cfg::LOCATION_NAME);
    Serial.printf("Build     : %s %s\n", __DATE__, __TIME__);
    Serial.printf("Serial    : %lu baud\n", (unsigned long)cfg::SERIAL_BAUD);
  }

  void printThresholds() {
    Serial.printf("Ambang: Aman->Siaga=%.0f | Siaga->Bahaya=%.0f (default 35/65)\n",
                  cfg::TH_AMAN_SIAGA, cfg::TH_SIAGA_BAHAYA);
  }

  void printCalibration() {
    Serial.printf("Kalibrasi: jarak acuan=%.1f cm | offset=%.1f cm | hujan=%.2f mm/tip\n",
                  cfg::SENSOR_HEIGHT_CM, cfg::US_OFFSET_CM, cfg::RAIN_MM_PER_TIP);
    Serial.printf("Rumus    : tinggi air = %.1f - jarak_ukur + %.1f\n",
                  cfg::SENSOR_HEIGHT_CM, cfg::US_OFFSET_CM);
  }

  void printCalHelp() {
    Serial.println(F("  CAL DIST         ukur jarak sensor sekarang"));
    Serial.println(F("  CAL EMPTY        jarak sekarang = tinggi air 0"));
    Serial.println(F("  CAL LEVEL <cm>   kalibrasi dengan tinggi air diketahui"));
    Serial.println(F("  CAL OFFSET <cm>  koreksi tinggi air (+/-)"));
    Serial.println(F("  CAL RAIN <mm>    mm per jungkitan rain gauge"));
    Serial.println(F("  CAL RESET        kalibrasi default"));
  }

  void printChats() {
    const uint8_t n = recipients.count();
    Serial.printf("Penerima (%u/%u):\n", (unsigned)n, (unsigned)cfg::MAX_RECIPIENTS);
    if (!n) {
      Serial.println(F("  (kosong) - kirim /start ke bot, atau CHAT ADD <id>"));
      return;
    }
    for (uint8_t i = 0; i < n; i++)
      Serial.printf("  %2u. %s\n", (unsigned)(i + 1), recipients.chatAt(i).c_str());
  }

  void printStatus() {
    WaterLevel w = waterSensor.read();
    const float rain = rainGauge.mmPerHour();
    Serial.println(F("--- STATUS ---"));
    if (w.valid) {
      const FuzzyResult r = fuzzy.infer(w.levelCm, rain);
      Serial.printf("Jarak sensor : %.1f cm\n", w.distCm);
      Serial.printf("Tinggi air   : %.1f cm\n", w.levelCm);
      Serial.printf("Skor fuzzy   : %.1f / 100\n", r.score);
      Serial.printf("Status baca  : %s\n", cfg::STATUS_NAME[r.status]);
    } else {
      Serial.println(F("Jarak sensor : GAGAL (tidak ada echo)"));
      Serial.println(F("Tinggi air   : ---"));
    }
    Serial.printf("Curah hujan  : %.1f mm/jam\n", rain);
    Serial.printf("Status aktif : %s%s\n", cfg::STATUS_NAME[st.active],
                  st.sensorFailed ? " (sensor gagal)" : "");
    Serial.printf("Lampu/Sirine : %s / %s\n",
                  actuators.isLampOn() ? "ON" : "OFF",
                  actuators.isSirenOn() ? "ON" : "OFF");
    printThresholds();
    printCalibration();
    Serial.printf("Penerima     : %u\n", (unsigned)recipients.count());
    Serial.printf("WiFi         : %s\n", telegram.wifiConnected() ? "TERSAMBUNG" : "TERPUTUS");
    Serial.printf("Telegram     : %s\n", telegram.state());
  }

  void printWifi() {
    const bool ok = telegram.wifiConnected();
    Serial.printf("WiFi: %s\n", ok ? "TERSAMBUNG" : "TERPUTUS");
    if (ok) {
      Serial.printf("SSID : %s\n", WiFi.SSID().c_str());
      Serial.printf("IP   : %s\n", WiFi.localIP().toString().c_str());
      Serial.printf("RSSI : %d dBm\n", WiFi.RSSI());
    }
    Serial.printf("Telegram: %s\n", telegram.state());
  }

  // ---------- aksi ----------
  void applyThresholds(float as, float sb) {
    cfg::TH_AMAN_SIAGA   = as;
    cfg::TH_SIAGA_BAHAYA = sb;
    Thresholds::clampValues();
    Thresholds::save();
    Serial.printf("OK: AS=%.0f SB=%.0f (tersimpan)\n",
                  cfg::TH_AMAN_SIAGA, cfg::TH_SIAGA_BAHAYA);
    if (cfg::TH_AMAN_SIAGA != as || cfg::TH_SIAGA_BAHAYA != sb)
      Serial.println(F("Catatan: nilai disesuaikan agar 5 <= AS <= SB-5"));
  }

  void pulsePin(uint8_t pin, bool activeLow, uint32_t ms) {
    digitalWrite(pin, activeLow ? LOW : HIGH);
    delay(ms);
    digitalWrite(pin, activeLow ? HIGH : LOW);
  }

  void handleSet(const String& rest) {
    String a[3];
    const int n = splitArgs(rest, a, 3);
    String key = n ? a[0] : "";
    key.toUpperCase();
    float v1 = 0, v2 = 0;

    if (key == "AS" && n >= 2 && parseNumber(a[1], v1)) {
      applyThresholds(v1, cfg::TH_SIAGA_BAHAYA);
      return;
    }
    if (key == "SB" && n >= 2 && parseNumber(a[1], v1)) {
      applyThresholds(cfg::TH_AMAN_SIAGA, v1);
      return;
    }
    if (key == "TH" && n >= 3 && parseNumber(a[1], v1) && parseNumber(a[2], v2)) {
      applyThresholds(v1, v2);
      return;
    }
    Serial.println(F("Format: SET AS <n> | SET SB <n> | SET TH <as> <sb>"));
  }

  void handlePreset(const String& raw) {
    String a[2];
    const int n = splitArgs(raw, a, 2);
    String id = n >= 2 ? a[1] : "";
    id.toUpperCase();

    static const float preset[3][2] = { {30, 60}, {35, 65}, {40, 70} };
    int idx = -1;
    if (id == "1" || id == "SENSITIF" || id == "SENSITIVE") idx = 0;
    else if (id == "2" || id == "NORMAL") idx = 1;
    else if (id == "3" || id == "KONSERVATIF" || id == "CONSERVATIVE") idx = 2;

    if (idx < 0) {
      Serial.println(F("Format: PRESET 1|2|3 (30/60, 35/65, 40/70)"));
      return;
    }
    applyThresholds(preset[idx][0], preset[idx][1]);
  }

  void handleReset(const String& up) {
    if (up == "RESET" || up == "RESET TH") {
      applyThresholds(cfg::TH_AMAN_SIAGA_DEFAULT, cfg::TH_SIAGA_BAHAYA_DEFAULT);
      Serial.println(F("OK: ambang kembali ke default (tersimpan)"));
    } else {
      Serial.println(F("Format: RESET TH"));
    }
  }

  void handleCal(const String& raw) {
    String a[3];
    const int n = splitArgs(raw, a, 3);
    String sub = n >= 2 ? a[1] : "";
    sub.toUpperCase();

    if (n < 2 || sub == "INFO") {
      printCalibration();
      printCalHelp();
      return;
    }

    if (sub == "DIST" || sub == "READ") {
      WaterLevel w = waterSensor.read();
      if (!w.valid) {
        Serial.println(F("GAGAL: sensor tidak membaca echo. Cek wiring/sensor."));
        return;
      }
      Serial.printf("Jarak sensor : %.1f cm\nTinggi air   : %.1f cm (rumus sekarang)\n",
                    w.distCm, w.levelCm);
      Serial.println(F("Untuk kalibrasi: tempatkan air di posisi acuan, lalu CAL EMPTY."));
      return;
    }

    if (sub == "EMPTY" || sub == "ZERO") {
      WaterLevel w = waterSensor.read();
      if (!w.valid) {
        Serial.println(F("GAGAL: sensor tidak membaca echo. Cek wiring/sensor."));
        return;
      }
      cfg::SENSOR_HEIGHT_CM = w.distCm - cfg::US_OFFSET_CM;
      Calibration::clampValues();
      Calibration::save();
      Serial.printf("OK: jarak acuan=%.1f cm, tinggi air sekarang 0 cm (tersimpan)\n",
                    cfg::SENSOR_HEIGHT_CM);
      return;
    }

    if (sub == "LEVEL") {
      float level = 0;
      if (n < 3 || !parseNumber(a[2], level)) {
        Serial.println(F("Format: CAL LEVEL <cm> (contoh: CAL LEVEL 25)"));
        return;
      }
      WaterLevel w = waterSensor.read();
      if (!w.valid) {
        Serial.println(F("GAGAL: sensor tidak membaca echo. Cek wiring/sensor."));
        return;
      }
      cfg::SENSOR_HEIGHT_CM = w.distCm + level - cfg::US_OFFSET_CM;
      Calibration::clampValues();
      Calibration::save();
      Serial.printf("OK: jarak acuan=%.1f cm untuk tinggi air %.1f cm (tersimpan)\n",
                    cfg::SENSOR_HEIGHT_CM, level);
      return;
    }

    if (sub == "OFFSET") {
      float v = 0;
      if (n < 3 || !parseNumber(a[2], v)) {
        Serial.println(F("Format: CAL OFFSET <cm> (contoh: CAL OFFSET -2.5)"));
        return;
      }
      cfg::US_OFFSET_CM = v;
      Calibration::clampValues();
      Calibration::save();
      Serial.printf("OK: offset=%.1f cm (tersimpan)\n", cfg::US_OFFSET_CM);
      return;
    }

    if (sub == "RAIN") {
      float v = 0;
      if (n < 3 || !parseNumber(a[2], v)) {
        Serial.println(F("Format: CAL RAIN <mm> (default 0.2)"));
        return;
      }
      cfg::RAIN_MM_PER_TIP = v;
      Calibration::clampValues();
      Calibration::save();
      Serial.printf("OK: hujan=%.2f mm/jungkitan (tersimpan)\n", cfg::RAIN_MM_PER_TIP);
      return;
    }

    if (sub == "RESET") {
      Calibration::reset();
      Serial.printf("OK: kalibrasi default (acuan=%.0f offset=%.1f hujan=%.2f)\n",
                    cfg::SENSOR_HEIGHT_CM, cfg::US_OFFSET_CM, cfg::RAIN_MM_PER_TIP);
      return;
    }

    printCalHelp();
  }

  void handleChat(const String& raw) {
    String a[3];
    const int n = splitArgs(raw, a, 3);
    String sub = n >= 2 ? a[1] : "LIST";
    sub.toUpperCase();

    if (sub == "LIST") {
      printChats();
      return;
    }

    if (sub == "ADD") {
      if (n < 3 || !validChatId(a[2])) {
        Serial.println(F("Format: CHAT ADD <chat_id>"));
        return;
      }
      if (recipients.contains(a[2])) {
        Serial.println(F("Chat ID sudah terdaftar."));
        return;
      }
      if (!recipients.add(a[2])) {
        Serial.println(F("GAGAL: kuota penerima penuh."));
        return;
      }
      Serial.printf("OK: %s ditambahkan (total %u)\n",
                    a[2].c_str(), (unsigned)recipients.count());
      return;
    }

    if (sub == "DEL" || sub == "REMOVE") {
      if (n < 3 || !validChatId(a[2])) {
        Serial.println(F("Format: CHAT DEL <chat_id>"));
        return;
      }
      if (recipients.remove(a[2]))
        Serial.printf("OK: %s dihapus (sisa %u)\n", a[2].c_str(), (unsigned)recipients.count());
      else
        Serial.println(F("Chat ID tidak ditemukan."));
      return;
    }

    if (sub == "CLEAR") {
      while (recipients.count()) recipients.remove(recipients.chatAt(0));
      Serial.println(F("OK: semua penerima dihapus."));
      return;
    }

    Serial.println(F("Format: CHAT LIST | CHAT ADD <id> | CHAT DEL <id> | CHAT CLEAR"));
  }

  void testNotify() {
    const uint8_t n = recipients.count();
    if (!n) {
      Serial.println(F("Belum ada penerima. Kirim /start ke bot atau CHAT ADD <id>."));
      return;
    }
    if (!telegramSender.send(String("🔔 TES notifikasi dari ") + cfg::DEVICE_NAME)) {
      Serial.println(F("GAGAL: pengirim Telegram tidak aktif."));
      return;
    }
    Serial.printf("OK: notifikasi uji diantrekan ke %u penerima.\n", (unsigned)n);
  }

  void testTelegram(const String& target) {
    if (!cfg::ENABLE_TELEGRAM) {
      Serial.println(F("Telegram dimatikan (ENABLE_TELEGRAM=false)."));
      return;
    }
    if (!telegram.wifiConnected()) {
      Serial.println(F("GAGAL: WiFi belum tersambung."));
      return;
    }

    const String msg = String("🔔 TES pesan Telegram dari ") + cfg::DEVICE_NAME;

    if (target.length()) {                       // satu chat ID
      if (!validChatId(target)) {
        Serial.println(F("Format: TG [chat_id]"));
        return;
      }
      Serial.printf("Kirim ke %s ...\n", target.c_str());
      Serial.println(telegram.sendTo(target, msg)
                     ? "OK: pesan terkirim."
                     : "GAGAL: cek token bot / chat ID / koneksi.");
      return;
    }

    const uint8_t n = recipients.count();        // semua penerima
    if (!n) {
      Serial.println(F("Belum ada penerima. Kirim /start ke bot atau CHAT ADD <id>."));
      return;
    }
    Serial.printf("Uji kirim ke %u penerima...\n", (unsigned)n);
    uint8_t sent = 0;
    for (uint8_t i = 0; i < n; i++) {
      const String chat = recipients.chatAt(i);
      const bool ok = telegram.sendTo(chat, msg);
      Serial.printf("  %s : %s\n", chat.c_str(), ok ? "OK" : "GAGAL");
      if (ok) sent++;
      delay(300);                                // hindari rate limit Telegram
    }
    Serial.printf("Selesai: %u/%u terkirim.\n", (unsigned)sent, (unsigned)n);
  }

  void handleTest(const String& rest) {
    String a[2];
    const int n = splitArgs(rest, a, 2);
    String what = n ? a[0] : "";
    what.toUpperCase();

    uint32_t ms = 3000;
    if (n >= 2) {
      float sec = 0;
      if (parseNumber(a[1], sec) && sec > 0 && sec <= 60) ms = (uint32_t)(sec * 1000);
    }

    if (what == "LAMP" || what == "LAMPU") {
      Serial.printf("Lampu ON %lu ms...\n", (unsigned long)ms);
      pulsePin(cfg::PIN_RELAY_LAMPU, cfg::LAMP_RELAY_ACTIVE_LOW, ms);
      actuators.apply(st.active);
      Serial.println(F("Lampu OFF."));
      return;
    }
    if (what == "SIREN" || what == "SIRINE") {
      Serial.printf("Sirine ON %lu ms...\n", (unsigned long)ms);
      pulsePin(cfg::PIN_SSR_SIRINE, cfg::SIREN_SSR_ACTIVE_LOW, ms);
      actuators.apply(st.active);
      Serial.println(F("Sirine OFF."));
      return;
    }
    Serial.println(F("Format: TEST LAMP [detik] | TEST SIREN [detik]"));
  }

  // ---------- parser utama ----------
  void handle(const String& raw) {
    String s = raw;
    s.trim();
    if (!s.length()) return;

    String up = s;
    up.toUpperCase();

    if (up == "HELP" || up == "?") { printHelp(); return; }
    if (up == "STATUS") { printStatus(); return; }
    if (up == "TH") { printThresholds(); return; }
    if (up == "VER" || up == "VERSION") { printVersion(); return; }
    if (up == "WIFI") { printWifi(); return; }
    if (up == "SAVE") {
      Thresholds::save();
      Calibration::save();
      Serial.println(F("OK: ambang + kalibrasi disimpan ke NVS."));
      return;
    }
    if (up == "REBOOT" || up == "RESTART") {
      Serial.println(F("Rebooting..."));
      Serial.flush();
      delay(300);
      ESP.restart();
    }
    if (up == "LOG") { Serial.printf("Log periodik: %s\n", gLog ? "ON" : "OFF"); return; }
    if (up == "LOG ON")  { gLog = true;  Serial.println(F("Log periodik ON.")); return; }
    if (up == "LOG OFF") { gLog = false; Serial.println(F("Log periodik OFF.")); return; }

    if (up.startsWith("SET "))   { handleSet(s.substring(4)); return; }
    if (up.startsWith("PRESET")) { handlePreset(s); return; }
    if (up.startsWith("RESET"))  { handleReset(up); return; }
    if (up.startsWith("CAL"))    { handleCal(s); return; }
    if (up.startsWith("CHAT"))   { handleChat(s); return; }
    if (up == "TG" || up.startsWith("TG ")) {
      String a[2];
      splitArgs(s, a, 2);
      testTelegram(a[1]);
      return;
    }
    if (up == "TEST")            { testNotify(); return; }
    if (up.startsWith("TEST "))  { handleTest(s.substring(5)); return; }

    Serial.println(F("Perintah tidak dikenal. Ketik HELP."));
  }

  void begin() {
    Serial.println();
    Serial.println(F("=== KONSOL SERIAL ==="));
    printHelp();
    prompt();
  }

  void update() {
    while (Serial.available()) {
      const char c = (char)Serial.read();
      if (c == '\r') continue;
      if (c == '\n') {
        line[len] = '\0';
        String s(line);
        len = 0;
        if (s.length()) handle(s);
        prompt();
      } else if (len < sizeof(line) - 1) {
        line[len++] = c;
      }
    }
  }
}

void setup() {
  Serial.begin(cfg::SERIAL_BAUD);
  delay(200);
  Serial.println("\n=== Sistem Deteksi Banjir - Fuzzy Mamdani ===");

  Thresholds::load();                 // 0. ambang fuzzy dari NVS (default 35/65)
  Calibration::load();                // 0b. kalibrasi sensor dari NVS
  recipients.load();                  // 0c. daftar penerima dari NVS
  Serial.printf("Ambang fuzzy: Aman->Siaga=%.0f, Siaga->Bahaya=%.0f | Penerima: %u\n",
                cfg::TH_AMAN_SIAGA, cfg::TH_SIAGA_BAHAYA, (unsigned)recipients.count());
  Serial.printf("Kalibrasi: acuan=%.1f cm, offset=%.1f cm, hujan=%.2f mm/tip\n",
                cfg::SENSOR_HEIGHT_CM, cfg::US_OFFSET_CM, cfg::RAIN_MM_PER_TIP);

  actuators.begin();                  // 1. output dipastikan OFF
  lcdUi.begin();                      // 2. LCD
  lcdUi.message("DETEKSI BANJIR", "Fuzzy Mamdani");
  delay(1500);

  waterSensor.begin();                // 3. sensor
  rainGauge.begin();

  lcdUi.message("Konek WiFi...", cfg::WIFI_SSID);    // 4. jaringan
  bool wifiOk = telegram.connectWiFi();
  telegramSender.begin(&telegram, &recipients);      // broadcast penerima
  telegramSub.begin(&telegram, &recipients);
  telegramSub.start();                               // polling /start di task terpisah
  lcdUi.message(wifiOk ? "WiFi tersambung" : "WiFi GAGAL", wifiOk ? "" : "Lanjut offline");
  Serial.println(wifiOk ? "WiFi tersambung" : "WiFi gagal, sistem tetap berjalan offline");
  delay(1000);

  Cli::begin();                                      // semua pengaturan lewat Serial
}

void loop() {
  static uint32_t lastCycle = 0;
  static bool firstRun = true;

  Cli::update();                                       // perintah dari Serial Monitor
  telegram.maintain();                                 // WiFi reconnect

  const uint32_t now = millis();
  if (firstRun || now - lastCycle >= cfg::SAMPLE_INTERVAL_MS) {
    firstRun = false;
    lastCycle = now;
    runCycle();
  }

  view.wifiOk = telegram.wifiConnected();
  view.telegramState = telegram.state();
  lcdUi.refresh(view);                                 // rotasi halaman LCD

  delay(10);
}
