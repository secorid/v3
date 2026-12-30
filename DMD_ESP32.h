// =====================================================================
// DMD_ESP32.h - DMD32 wrapper + software dimming
// P10 pins: nOE=22, A=19, B=21, CLK=18, SCLK=2, DATA=23
// Scan interval dipercepat dari 300 us menjadi 150 us agar BR 3 dan 5
// tidak terlalu jarang mendapat pulsa (mengurangi flicker).
// =====================================================================
#pragma once
#include <Arduino.h>
#include <DMD32.h>
#include "fonts/SystemFont5x7.h"
#include "esp_timer.h"

#if __has_include(<esp_arduino_version.h>)
  #include <esp_arduino_version.h>
#endif
#ifndef ESP_ARDUINO_VERSION_MAJOR
  #define ESP_ARDUINO_VERSION_MAJOR 2
#endif

#if !defined(ARDUINO_ARCH_ESP32)
  #error "Pilih board ESP32 di Arduino IDE!"
#endif

#define GRAPHICS_OFF 0
#define GRAPHICS_ON  1
typedef int DMDGraphicsMode;

// Gunakan kontrol OE dari library DMD32. Pada DMD32 standar,
// OE_DMD_ROWS_OFF() membuat nOE LOW (LED mati).
#if defined(OE_DMD_ROWS_OFF)
  #define DMD_HAVE_DIM 1
  #define DMD_OE_OFF() OE_DMD_ROWS_OFF()
#elif defined(DMD_SOFT_BRIGHTNESS) && DMD_SOFT_BRIGHTNESS
  #ifndef DMD_OE_PIN
    #define DMD_OE_PIN 22
  #endif
  #define DMD_HAVE_DIM 1
  #define DMD_OE_OFF() digitalWrite(DMD_OE_PIN, LOW)
#else
  #define DMD_HAVE_DIM 0
#endif

class SoftDMD;
static SoftDMD* g_dmd = nullptr;
static hw_timer_t* g_dmdTimer = nullptr;
static volatile uint16_t g_dmdDuty = 255; // 0..255
static volatile uint16_t g_dmdAcc = 0;
static volatile bool g_dmdPaused = false;

class SoftDMD : public DMD {
 public:
  SoftDMD(byte panelsWide = 1, byte panelsHigh = 1) : DMD(panelsWide, panelsHigh) {}
  void begin();

  // Brightness dalam persen 0..100.
  void setBrightness(uint8_t level) {
    uint32_t p = level > 100 ? 100 : level;
    g_dmdDuty = (uint16_t)((p * 255UL) / 100UL);
  }

  void clearScreen(bool normal = true) { DMD::clearScreen(normal ? 1 : 0); }

  void setPixel(int x, int y, int mode = GRAPHICS_ON) {
    if (x < 0 || y < 0 || x >= 32 || y >= 16) return;
    DMD::drawLine(x, y, x, y, mode == GRAPHICS_OFF ? GRAPHICS_INVERSE : GRAPHICS_NORMAL);
  }

  void drawFilledBox(int x1, int y1, int x2, int y2, int mode = GRAPHICS_ON) {
    if (x1 > x2) { int t = x1; x1 = x2; x2 = t; }
    if (y1 > y2) { int t = y1; y1 = y2; y2 = t; }
    for (int x = x1; x <= x2; x++)
      DMD::drawLine(x, y1, x, y2, mode == GRAPHICS_OFF ? GRAPHICS_INVERSE : GRAPHICS_NORMAL);
  }

  void drawString(int x, int y, const String& s) {
    DMD::drawString(x, y, s.c_str(), (byte)s.length(), GRAPHICS_NORMAL);
  }
};

typedef SoftDMD DMDFrame;
typedef SoftDMD BaseDMD;
typedef SoftDMD SPIDMD;

// Dimming menggunakan pulse-density: setiap scan tetap dipanggil pada
// interval cepat, sebagian scan dilewati sesuai duty. Interval lebih cepat
// menaikkan frekuensi pulsa BR rendah agar flicker berkurang.
static void IRAM_ATTR dmdTriggerScan() {
  if (!g_dmd || g_dmdPaused) return;
#if DMD_HAVE_DIM
  uint16_t a = g_dmdAcc + g_dmdDuty;
  if (a >= 255) {
    g_dmdAcc = a - 255;
    g_dmd->scanDisplayBySPI();
  } else {
    g_dmdAcc = a;
    DMD_OE_OFF();
  }
#else
  g_dmd->scanDisplayBySPI();
#endif
}

inline void SoftDMD::begin() {
  g_dmd = this;
  DMD::clearScreen(1);
  if (g_dmdTimer) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  g_dmdTimer = timerBegin(1000000);
  timerAttachInterrupt(g_dmdTimer, &dmdTriggerScan);
  timerAlarm(g_dmdTimer, 150, true, 0); // 150 us (sebelumnya 300 us)
#else
  g_dmdTimer = timerBegin(0, 80, true);
  timerAttachInterrupt(g_dmdTimer, &dmdTriggerScan, true);
  timerAlarmWrite(g_dmdTimer, 150, true); // 150 us (sebelumnya 300 us)
  timerAlarmEnable(g_dmdTimer);
#endif
}

static inline void dmdScanPause() {
  g_dmdPaused = true;
  if (g_dmdTimer) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    timerStop(g_dmdTimer);
#else
    timerAlarmDisable(g_dmdTimer);
#endif
  }
  delay(5);
}

static inline void dmdScanResume() {
  if (g_dmdTimer) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    timerStart(g_dmdTimer);
#else
    timerAlarmEnable(g_dmdTimer);
#endif
  }
  g_dmdPaused = false;
}

// Buzzer helper
#define ESP_TONE_CH 0
static bool g_toneAttached = false;
static uint8_t g_tonePin = 0;
static esp_timer_handle_t g_toneStopTimer = nullptr;

static inline void espToneWrite(unsigned int freq) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(g_tonePin, freq);
#else
  ledcWriteTone(ESP_TONE_CH, freq);
#endif
}

static void espToneStopCb(void* arg) {
  (void)arg;
  if (g_toneAttached) espToneWrite(0);
}

static void espTone(uint8_t pin, unsigned int freq, unsigned long durMs = 0) {
  if (!g_toneAttached) {
    g_tonePin = pin;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(pin, 2000, 10);
#else
    ledcSetup(ESP_TONE_CH, 2000, 10);
    ledcAttachPin(pin, ESP_TONE_CH);
#endif
    esp_timer_create_args_t args = {};
    args.callback = &espToneStopCb;
    args.name = "tone_stop";
    esp_timer_create(&args, &g_toneStopTimer);
    g_toneAttached = true;
  }
  esp_timer_stop(g_toneStopTimer);
  espToneWrite(freq);
  if (durMs > 0) esp_timer_start_once(g_toneStopTimer, (uint64_t)durMs * 1000ULL);
}

static void espNoTone(uint8_t pin) {
  (void)pin;
  if (!g_toneAttached) return;
  esp_timer_stop(g_toneStopTimer);
  espToneWrite(0);
}
