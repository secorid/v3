// ===== VERSI ESP32 - BRIGHTNESS SOFTWARE DIMMING AKTIF =====ss
// Memakai library DMD32 + pembungkus DMD_ESP32.h.
// Pin panel P10: nOE=22, A=19, B=21, CLK=18, SCLK=2, DATA=23.
// Aktifkan dimming pada wrapper jika DMD32 tidak menyediakan OE_DMD_ROWS_OFF.
#define DMD_SOFT_BRIGHTNESS 1
#define DMD_OE_PIN 22
#include "DMD_ESP32.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
//#include <fonts/Arial_Black_16.h>
#include "bignum.h"        // font besar untuk mode Americano / TEN2 / TEN3 / BAD / PICKLE

SoftDMD dmd(1,1);

// =====================================
// PIN
// =====================================
// ESP32: pilih GPIO yang aman & punya pull-up internal (32, 33, 25, 26).
// Pin P10 (DMD32) = 22, 19, 21, 18, 2, 23 -> tidak bentrok dengan pin di bawah.
//
// TOMBOL_AKTIF_LOW:
//   1 = remote AKTIF LOW  (ditekan = 0V, idle = 3,3V)
//   0 = remote AKTIF HIGH (ditekan = 3,3V, idle = 0V)
// Remote yang digunakan: ACTIVE HIGH, dengan pull-down internal ESP32.
// GPIO ESP32 hanya boleh menerima maksimum 3,3V.
#define TOMBOL_AKTIF_LOW 0

int tambahKiri  = 32;   // tombol A
int tambahKanan = 33;   // tombol B
int kurangKiri  = 25;   // tombol C
int kurangKanan = 26;   // tombol D
int buzzer      = 4;    // buzzer pasif (dulu A0)

// Mengembalikan HIGH jika tombol ditekan, apa pun polaritas remote-nya.
// Ada filter derau: tombol dianggap ditekan hanya kalau 3 pembacaan
// berturut-turut (selang 770 us, sengaja tidak sama dengan periode scan
// panel 300 us) semuanya "ditekan". Ini menahan sentakan palsu dari kabel
// tombol yang melayang / terkena derau SPI panel P10.
#define TOMBOL_SELANG_US 770
inline bool bacaTombol(int pin) {
#if TOMBOL_AKTIF_LOW
  const int AKTIF = LOW;
#else
  const int AKTIF = HIGH;
#endif
  if (digitalRead(pin) != AKTIF) return false;
  delayMicroseconds(TOMBOL_SELANG_US);
  if (digitalRead(pin) != AKTIF) return false;
  delayMicroseconds(TOMBOL_SELANG_US);
  return (digitalRead(pin) == AKTIF);
}

// =====================================
// MODE
// 9 mode skor + STOPWATCH pada menu paling bawah
// =====================================
enum Mode { MENU, GLD1, GLD2, GLD3, ADVT, AM16, AM21, AM24, BAD, PICKLE };

// Alias nama lama supaya seluruh logic program yang sudah ada tetap compile.
// Nama mode lama dipertahankan sebagai alias kompatibilitas.
// ADVT tetap mode deuce/advantage, terpisah dari TEG3.
#define TENIS GLD1
#define TEN2  GLD2
#define TEN3  ADVT

Mode currentMode = MENU;
int menuIndex = 0;
const int JUMLAH_MENU = 10;

// =====================================
// STATE LOGO AWAL (power on)
// true  = layar masih menampilkan logo SECOR, menunggu tombol
// false = sudah lewat logo, program berjalan normal
// =====================================
bool diLogoAwal = true;

// Animasi logo SECOR standby: dot tengah -> expand -> hold -> collapse
uint32_t logoStandbyLastMs = 0;
int logoStandbyStage = 0;

// =====================================
// GLD1IS
// =====================================
int tenisPointKiri  = 0;
int tenisPointKanan = 0;
// TEG3: false = skor GAME besar, true = skor POIN (tanpa flip-flop).
bool gld3ShowPoint = false;
int tenisGameKiri   = 0;
int tenisGameKanan  = 0;

// ===============================
// UNDO GAME WIN TENIS (tanpa mode history)
// Cukup simpan poin lawan sesaat sebelum hilang
// karena reset 0-0 akibat game win.
// sisaMenangUntukUndo:
//   0 = tidak ada game win yang bisa dibatalkan
//   1 = kiri baru saja menang game
//   2 = kanan baru saja menang game
// ===============================
int savedLawanSaatKiriMenang  = 0;
int savedLawanSaatKananMenang = 0;
int sisaMenangUntukUndo = 0;

// =====================================
// AMERICANO
// =====================================
int scoreKiri  = 0;
int scoreKanan = 0;
int lastKiri   = -1;
int lastKanan  = -1;

// Target total untuk mode Americano
// AM16 = 16, AM21 = 21, AM24 = 24
int americanoTarget = 21;

// =====================================
// GLD13 - Tenis dengan aturan DEUCE / ADVANTAGE (model turnamen)
// Poin disimpan 0-3 (0/15/30/40). Saat 40-40 (deuce), poin tidak
// bertambah lagi; dipakai flag ten3Adv untuk status advantage:
//   0 = tidak ada advantage (deuce biasa / normal)
//   1 = kiri sedang advantage
//   2 = kanan sedang advantage
// Game/set bawah pakai variabel terpisah dari mode Tenis biasa
// supaya tidak tabrakan saat pindah mode.
// =====================================
int ten3PointKiri  = 0;
int ten3PointKanan = 0;
int ten3GameKiri   = 0;
int ten3GameKanan  = 0;
int ten3Adv        = 0;   // 0=none, 1=kiri advantage, 2=kanan advantage

// =====================================
// BAD (Badminton) & PICKLE (Pickleball)
// Tampilan sama seperti AM21 (bignum, tanpa bar service),
// tapi hitungan bebas 0-99 per sisi, tanpa animasi "GAME"/match point.
// =====================================
int badPoinKiri  = 0;
int badPoinKanan = 0;
int pklPoinKiri  = 0;
int pklPoinKanan = 0;

//============================ revisi 13
//set brigthness
//lihat level brightness
//=============================
int brightnessLevels[5] = {3, 5, 10, 20, 35};
int brightnessIndex     = 0;   // mulai dari 70, sesuai setBrightness(70) di setup()

// =====================================
// GLD1 / GLD2 TARGET SETTING
// A+C (pin 2+4) ATAU B+D (pin 3+5)
// 0=NORM, 1=TOT4, 2=TOT5, 3=TAR3, 4=TAR4, 5=TAR5
// =====================================
byte gldTargetSetting = 0;
bool gldTargetActive = false;
bool gldTargetFlipState = false;
unsigned long gldTargetLastFlip = 0;
#define GLD_TARGET_FLIP_INTERVAL 500

// =====================================
// MODE EDIT LINE 2 (koreksi skor set/game Tenis)
// Toggle lewat kombo 2+5. Jarang dipakai, hanya untuk
// jaga-jaga kalau ada salah pencet skor game/set.
// =====================================
bool modeEditLine2 = false;
unsigned long editLine2LastActivity = 0;
unsigned long editLine2LastBeep     = 0;
#define EDIT_LINE2_TIMEOUT_MS   8000   // auto-keluar kalau 8 detik tidak ada tombol ditekan
#define EDIT_LINE2_BEEP_MS      1500   // beep pengingat tiap 1.5 detik selama mode aktif

// =====================================
// MODE TEN2
// Hitungan poin & game/set SAMA PERSIS dengan mode Tenis biasa
// (pakai variabel & fungsi yang sama: tenisPointKiri/Kanan,
// tenisGameKiri/Kanan, tambahPointTenisKiri, dst).
// Bedanya cuma di tampilan: pakai font bignum, full layar,
// gantian slide 1 (skor poin) <-> slide 2 (skor game/set).
// =====================================
bool ten2SlideGame          = false;  // false = slide poin, true = slide game/set
unsigned long ten2LastSlide = 0;

// Setelah tombol +/- ditekan:
// +1/-1 -> SCORE POIN -> SCORE GAME -> POIN -> GAME -> ...
bool ten2PointPreview = false;
unsigned long ten2PointPreviewStart = 0;

#define TEN2_SLIDE_INTERVAL_MS 2500
#define TEN2_POINT_PREVIEW_MS 1000


// =====================================
// BUTTON STATE
// Modul remote 4 channel = AKTIF HIGH (3,3V saat ditekan, 0V saat idle).
// Jadi state "belum ditekan" sekarang adalah LOW, bukan HIGH lagi.
// =====================================
bool lTK  = LOW;
bool lTKa = LOW;
bool lKK  = LOW;
bool lKKa = LOW;

// Remote ACTIVE HIGH: A/B tekan singkat = tambah, tahan lama = kurang.
// C/D remote tidak dipakai untuk mengurangi skor; tombol kurang dari web tetap aktif.
#define REMOTE_LONG_PRESS_MS 800
bool remoteAWasDown = false;
bool remoteBWasDown = false;
unsigned long remoteAPressStart = 0;
unsigned long remoteBPressStart = 0;


// =====================================
// TIMER
// =====================================
unsigned long lastDot = 0;
bool dotState = true;

// =====================================
// EFEK +1 / -1
// =====================================
bool showEfek        = false;
String efekText      = "";
int efekSisi         = 0;
unsigned long efekTimer = 0;
#define EFEK_DURASI 600

// =====================================
// MATCH POINT AMERICANO (16 / 21 / 24)
// =====================================
bool matchPoint        = false;
unsigned long lastFlip = 0;
bool flipState         = false;
#define FLIP_INTERVAL 500

void tampilTenis();
void tampilGld3();
void updateGld3DisplayAfterPoint(int oldGameKiri, int oldGameKanan);
void handleGld3Display();
void tampilAmericano();
int getAmericanoTarget();
void mulaiAmericanoMatchPoint();
void tampilTen2();
void tampilGldTargetScore();
void handleGldTarget();
bool cekGldTarget();
void ubahGldTargetSetting();
void tampilTen3();
void tampilBad();
void tampilPickle();

// =====================================
// SOUND
// =====================================
void bunyiPlus()  { espTone(buzzer, 600, 80); }//5000, 80)
void bunyiMinus() { espTone(buzzer, 3000, 120); }

void bunyiReset() {
  for (int i = 0; i < 2; i++) {
    espTone(buzzer, 1500, 100);
    delay(150);
  }
}

void bunyiSelect() { espTone(buzzer, 4000, 120); }

//logo score big
// =====================================
// BITMAP HURUF "SECOR" (dobel tinggi = full frame)
// =====================================
// =====================================
// BITMAP HURUF "SECOR"
// S, E, C, O = 5 lebar | R = 6 lebar
// =====================================
const byte fontS[7] = {
  0b11111,
  0b11000,
  0b11000,
  0b11111,
  0b00011,
  0b00011,
  0b11111
};

const byte fontE[7] = {
  0b11111,
  0b11000,
  0b11000,
  0b11111,
  0b11000,
  0b11000,
  0b11111
};

const byte fontC[7] = {
  0b11111,
  0b11000,
  0b11000,
  0b11000,
  0b11000,
  0b11000,
  0b11111
};

const byte fontO[7] = {
  0b11111,
  0b11011,
  0b11011,
  0b11011,
  0b11011,
  0b11011,
  0b11111
};

const byte fontR[7] = {
  0b111110,
  0b110011,
  0b110011,
  0b111110,
  0b111100,
  0b110110,
  0b110011
};

// =====================================
// BITMAP HURUF "GAME"
// G, A, M, E = 7 lebar (font khusus, terpisah dari fontE 5-lebar milik SECOR)
// =====================================
const byte fontG[7] = {
  0b1111110,
  0b1100110,
  0b1100000,
  0b1101110,
  0b1100110,
  0b1100110,
  0b1111110
};

const byte fontA[7] = {
  0b1111111,
  0b1100011,
  0b1100011,
  0b1111111,
  0b1100011,
  0b1100011,
  0b1100011
};

const byte fontM[7] = {
  0b0100010,
  0b0110110,
  0b0101010,
  0b0101010,
  0b0100010,
  0b0100010,
  0b0100010
};

const byte fontE7[7] = {
  0b0111111,
  0b0110000,
  0b0110000,
  0b0111110,
  0b0110000,
  0b0110000,
  0b0111111
};

// M versi 9-lebar (pola sama seperti fontM 7-lebar, ditambah 1 kolom kosong di kiri & kanan)
// M versi 9-lebar, kaki tebal 2px (menyamai ketebalan A), diagonal tengah 1px
// CATATAN ESP32: pola 9-bit asli tidak muat di tipe byte (compiler ESP32 menolaknya).
// Di Uno nilai itu otomatis terpotong ke 8 bit, dan tampilan itulah yang selama ini terlihat
// (kolom paling kiri kosong, kaki kiri & kanan sama-sama 2px). Di sini ditulis langsung
// dalam 8 bit supaya hasil di layar tetap SAMA dengan versi Uno.
const byte fontM9[7] = {
  0b11000011,
  0b11100111,
  0b11111111,
  0b11011011,
  0b11000011,
  0b11000011,
  0b11000011
};

// lebarHuruf: berapa bit/kolom yang dipakai untuk huruf ini (5 atau 6)

//animasi sapu
//===============
// lebarHuruf: berapa bit/kolom huruf ini (5 atau 6)
// maxRow: gambar cuma sampai baris ke-berapa (0 = belum ada, 7 = penuh)
void drawLetterBig(const byte* letter, int lebarHuruf, int xOffset, int yOffset, int maxRow) {
  for (int row = 0; row < maxRow; row++) {
    for (int col = 0; col < lebarHuruf; col++) {
      bool on = (letter[row] >> (lebarHuruf - 1 - col)) & 0x01;
      if (on) {
        dmd.setPixel(xOffset + col, yOffset + row * 2,     GRAPHICS_ON);
        dmd.setPixel(xOffset + col, yOffset + row * 2 + 1, GRAPHICS_ON);
      }
    }
  }
}

void tampilSecorSapu() {
  const byte* huruf[5]  = { fontS, fontE, fontC, fontO, fontR };
  int lebarPerHuruf[5]  = { 5,     5,     5,     5,     6    };
  int gap = 1;

  int totalLebar = 0;
  for (int i = 0; i < 5; i++) totalLebar += lebarPerHuruf[i];
  totalLebar += gap * 4;

  int startX = (32 - totalLebar) / 2;
  int startY = 1;

  // animasi sapu: maxRow dari 1 sampai 7 (baris bitmap asli sebelum digandakan)
  for (int maxRow = 1; maxRow <= 7; maxRow++) {
    dmd.clearScreen();

    int x = startX;
    for (int i = 0; i < 5; i++) {
      drawLetterBig(huruf[i], lebarPerHuruf[i], x, startY, maxRow);
      x += lebarPerHuruf[i] + gap;
    }

    delay(120);   // kecepatan sapu, kecilkan biar lebih cepat, besarkan biar lebih pelan
  }
}


// Animasi standby non-blocking: titik tengah, berkembang simetris menjadi SECOR,
// diam sejenak, lalu mengecil kembali dan berulang selama menunggu remote.
void updateLogoStandby() {
  const uint32_t interval = 180;
  if (millis() - logoStandbyLastMs < interval) return;
  logoStandbyLastMs = millis();
  logoStandbyStage++;
  if (logoStandbyStage > 15) logoStandbyStage = 0;

  const byte* huruf[5] = { fontS, fontE, fontC, fontO, fontR };
  int lebar[5] = { 5, 5, 5, 5, 6 };
  int xAwal = 1; // SECOR total 30 kolom
  int yAwal = 1;
  const int urutanRow[7] = { 3, 2, 4, 1, 5, 0, 6 };

  int jumlahRow = 0;
  if (logoStandbyStage <= 7) jumlahRow = logoStandbyStage;
  else if (logoStandbyStage <= 8) jumlahRow = 7;
  else if (logoStandbyStage <= 15) jumlahRow = 16 - logoStandbyStage;

  dmd.clearScreen();
  if (jumlahRow == 0) {
    dmd.setPixel(16, 7, GRAPHICS_ON);
    return;
  }
  int x = xAwal;
  for (int h = 0; h < 5; h++) {
    for (int n = 0; n < jumlahRow; n++) {
      int row = urutanRow[n];
      for (int col = 0; col < lebar[h]; col++) {
        bool on = (huruf[h][row] >> (lebar[h] - 1 - col)) & 0x01;
        if (on) {
          dmd.setPixel(x + col, yAwal + row * 2, GRAPHICS_ON);
          dmd.setPixel(x + col, yAwal + row * 2 + 1, GRAPHICS_ON);
        }
      }
    }
    x += lebar[h] + 1;
  }
}

// =====================================
// TAMPILAN STATIS "GAME" (tanpa animasi sapu)
// dipakai untuk flip-flop di mode Americano saat poin 21
// =====================================
void tampilGameBig() {
  dmd.clearScreen();

  const byte* huruf[4]  = { fontG, fontA, fontM9, fontE7 };
  int lebarPerHuruf[4]  = { 7,     7,     9,      7     };
  int gap = 0;   // gap dibuat 0 karena M sudah 9-bit, kalau gap>=1 total lebar akan melebihi 32 kolom

  int totalLebar = 0;
  for (int i = 0; i < 4; i++) totalLebar += lebarPerHuruf[i];
  totalLebar += gap * 3;

  int startX = (32 - totalLebar) / 2;
  int startY = 1;

  int x = startX;
  for (int i = 0; i < 4; i++) {
    drawLetterBig(huruf[i], lebarPerHuruf[i], x, startY, 7);
    x += lebarPerHuruf[i] + gap;
  }
}

// =====================================
// STARTUP ANIMASI (dipakai saat RESET UNIVERSAL di dalam mode Tenis/Americano)
// layar kosong 5s -> scroll SECOR -> otomatis lanjut (clear layar)
// TIDAK diubah, supaya reset di tengah permainan tetap otomatis seperti biasa
// =====================================
void startupAnim() {
  dmd.clearScreen();
  //delay(5000);
  delay(1000);

//sudah animasi secor
//==============
tampilSecorSapu();   // animasi menyapu atas ke bawah
  delay(3000);          // tulisan full tetap diam sejenak setelah selesai disapu

  dmd.clearScreen();
}

// =====================================
// LOGO AWAL SAAT POWER ON
// Sama seperti startupAnim(), tapi di akhir logo TIDAK di-clear.
// Logo dibiarkan menyala terus sampai user menekan salah satu
// dari 4 tombol remote (baru pindah ke tampilan menu).
// =====================================
// =====================================
// BATERAI (tampil dulu sebelum logo SECOR)
// Baterai 3,7V (3,0V kosong - 4,2V penuh) dibaca lewat pembagi tegangan
// 2:1 (R1 = R2, mis. 100k/100k) ke GPIO34 (ADC1, input-only).
// Ubah BATERAI_AKTIF jadi 0 kalau belum dipasang -> langsung ke logo SECOR.
// =====================================
#define BATERAI_AKTIF       1
#define BATERAI_PIN         34      // ADC1_CH6
#define BATERAI_RASIO       2.0f    // (R1 + R2) / R2
#define BATERAI_TAMPIL_MS   2500    // lama layar baterai tampil

float bacaVoltBaterai() {
  uint32_t total = 0;
  for (int i = 0; i < 16; i++) {            // rata-rata 16 kali, kurangi derau
    total += analogReadMilliVolts(BATERAI_PIN);
    delay(2);
  }
  return (total / 16.0f) * BATERAI_RASIO / 1000.0f;   // volt
}

int persenBaterai(float v) {
  // perkiraan kurva Li-ion 1 sel (tidak linier)
  const float tv[] = {4.95, 4.80, 4.65, 4.50, 4.35,  4.20, 4.00, 3.80, 3.50};//const float tv[] = {4.20, 4.10, 4.00, 3.90, 3.80, 3.70, 3.60, 3.50, 3.30};
  const int   tp[] = { 100,   90,   80,   65,   50,   35,   20,   10,    0};
  if (v >= tv[0]) return 100;
  if (v <= tv[8]) return 0;
  for (int i = 0; i < 8; i++) {
    if (v <= tv[i] && v > tv[i + 1]) {
      return (int)(tp[i + 1] + (tp[i] - tp[i + 1]) * (v - tv[i + 1]) / (tv[i] - tv[i + 1]));
    }
  }
  return 0;
}

// Ikon baterai 26x7 di atas, angka persen di bawah (32x16)
void gambarBaterai(int persen, bool ada) {
  dmd.clearScreen();
  dmd.drawFilledBox(2, 0, 27, 6, GRAPHICS_ON);     // badan
  dmd.drawFilledBox(3, 1, 26, 5, GRAPHICS_OFF);    // rongga
  dmd.drawFilledBox(28, 2, 29, 4, GRAPHICS_ON);    // kutub

  int isi = ada ? (24 * persen + 50) / 100 : 0;    // lebar isi 0..24 px
  if (ada && persen > 0 && isi < 1) isi = 1;
  if (isi > 0) dmd.drawFilledBox(3, 1, 2 + isi, 5, GRAPHICS_ON);

  String t = ada ? String(persen) + "%" : String("---");
  dmd.selectFont(SystemFont5x7);
  int x = (32 - (int)t.length() * 6) / 2;
  if (x < 0) x = 0;
  dmd.drawString(x, 8, t);
}

void tampilLogoBaterai() {
  float v = bacaVoltBaterai();
  bool ada = (v > 2.0f);        // di bawah 2V = baterai / pembagi tidak terpasang
  gambarBaterai(persenBaterai(v), ada);
  delay(BATERAI_TAMPIL_MS);
}

// =====================================
// LAYAR AWAL: baterai dulu, lalu logo SECOR (menunggu tombol).
// Dipanggil saat power-on DAN saat kombo C+D dari dalam mode game,
// jadi urutannya selalu sama: BATERAI -> LOGO SECOR.
// =====================================
void tampilLogoAwal() {
  logoStandbyStage = 0;
  logoStandbyLastMs = millis();
  dmd.clearScreen();
#if BATERAI_AKTIF
  tampilLogoBaterai();
  dmd.clearScreen();
  delay(300);
#else
  delay(2000);
#endif
  tampilSecorSapu();   // animasi menyapu atas ke bawah
  // sengaja TIDAK delay(3000) + clearScreen() di sini,
  // logo dibiarkan menyala menunggu tombol ditekan (lihat loop())
}

// =====================================
// RESET UNIVERSAL (pin 2+3 bersamaan)
// berlaku semua mode kecuali MENU
// =====================================
void resetUniversal() {
  showEfek   = false;
  matchPoint = false;
  flipState  = false;
  espNoTone(buzzer);

  bunyiReset();
  startupAnim();

  if (currentMode == GLD1 || currentMode == GLD3) {
    gldTargetActive = false;
    gldTargetFlipState = false;
    espNoTone(buzzer);
    tenisPointKiri  = 0;
    tenisPointKanan = 0;
    tenisGameKiri   = 0;
    tenisGameKanan  = 0;
    sisaMenangUntukUndo = 0;   // reset flag undo juga
    gld3ShowPoint = false;
    dmd.selectFont(SystemFont5x7);
    if (currentMode == GLD3) tampilGld3();
    else tampilTenis();

  } else if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {
    scoreKiri  = 0;
    scoreKanan = 0;
    matchPoint = false;
    americanoTarget = getAmericanoTarget();
    tampilAmericano();  // pakai bignum, tanpa selectFont

  } else if (currentMode == GLD2) {
    gldTargetActive = false;
    gldTargetFlipState = false;
    espNoTone(buzzer);
    tenisPointKiri  = 0;
    tenisPointKanan = 0;
    tenisGameKiri   = 0;
    tenisGameKanan  = 0;
    sisaMenangUntukUndo = 0;
    ten2SlideGame = false;
    ten2LastSlide = millis();
    ten2PointPreview = false;
    ten2PointPreviewStart = 0;
    tampilTen2();

  } else if (currentMode == ADVT) {
    ten3PointKiri  = 0;
    ten3PointKanan = 0;
    ten3GameKiri   = 0;
    ten3GameKanan  = 0;
    ten3Adv        = 0;
    dmd.selectFont(SystemFont5x7);
    tampilTen3();

  } else if (currentMode == BAD) {
    badPoinKiri  = 0;
    badPoinKanan = 0;
    tampilBad();

  } else if (currentMode == PICKLE) {
    pklPoinKiri  = 0;
    pklPoinKanan = 0;
    tampilPickle();
  }
}

// =====================================
// EFEK +1 / -1 (pakai SystemFont5x7)
// =====================================
void mulaiEfek(String txt, int sisi) {
  efekText  = txt;
  efekSisi  = sisi;
  showEfek  = true;
  efekTimer = millis();

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();

  if (sisi == 0) {
    dmd.drawString(1, 4, txt);
  } else {
    int pos = 32 - txt.length() * 6;
    dmd.drawString(pos, 4, txt);
  }
}

void cekEfekSelesai() {
  if (showEfek && millis() - efekTimer > EFEK_DURASI) {
    showEfek = false;
    if (currentMode == GLD1) {
      dmd.selectFont(SystemFont5x7);
      tampilTenis();
    }
    if (currentMode == GLD3) {
      dmd.selectFont(SystemFont5x7);
      tampilGld3();
    }
    if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {
      tampilAmericano();  // kembali ke bignum
    }
    if (currentMode == GLD2) {
      // Animasi +1/-1 selesai -> SELALU mulai dari SCORE POIN.
      // Jangan biarkan timer flip-flop berjalan saat transisi ini.
      ten2SlideGame = false;
      ten2PointPreview = true;
      ten2PointPreviewStart = millis();
      ten2LastSlide = millis();

      drawTen2PointScore(
        nilaiPointTenis(tenisPointKiri),
        nilaiPointTenis(tenisPointKanan)
      );
      drawServiceSideTen2();
    }

    // Setelah efek +1/-1 selesai, baru cek TARGET GLD.
    // Target membaca SCORE BESAR / GAME, bukan poin tenis.
    if ((currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3) &&
        gldTargetSetting != 0 &&
        cekGldTarget()) {
      mulaiGldTargetAnimation();
    }
    if (currentMode == ADVT) {
      dmd.selectFont(SystemFont5x7);
      tampilTen3();
    }
    if (currentMode == BAD) {
      tampilBad();
    }
    if (currentMode == PICKLE) {
      tampilPickle();
    }
  }
}

// =====================================
// KURSOR MENU CUSTOM - PIXEL TEBAL
// Tidak memakai karakter ">" dari font.
// Kursor dibuat dari pixel sehingga bagian X=3 dan X=4
// benar-benar beririsan/berdempetan dan terlihat lebih tebal.
// y = posisi baris menu (0 atau 8).
// =====================================
void drawMenuCursor(int x, int y) {
  // Bentuk > tebal, lebar sekitar 4 pixel, tinggi 6 pixel.
  // Dua pixel pada bagian tertentu dibuat berdempetan
  // agar ujung dan garis kursor terlihat lebih tebal.

  // Bagian atas
  dmd.setPixel(x + 0, y + 0, GRAPHICS_ON);
  dmd.setPixel(x + 1, y + 0, GRAPHICS_ON);

  dmd.setPixel(x + 1, y + 1, GRAPHICS_ON);
  dmd.setPixel(x + 2, y + 1, GRAPHICS_ON);

  dmd.setPixel(x + 2, y + 2, GRAPHICS_ON);
  dmd.setPixel(x + 3, y + 2, GRAPHICS_ON);

  // Bagian bawah
  dmd.setPixel(x + 2, y + 3, GRAPHICS_ON);
  dmd.setPixel(x + 3, y + 3, GRAPHICS_ON);

  dmd.setPixel(x + 1, y + 4, GRAPHICS_ON);
  dmd.setPixel(x + 2, y + 4, GRAPHICS_ON);

  dmd.setPixel(x + 0, y + 5, GRAPHICS_ON);
  dmd.setPixel(x + 1, y + 5, GRAPHICS_ON);
}

// =====================================
// MENU (SystemFont5x7)
// 9 item: mode skor + STOPWATCH di bagian paling bawah
// Layar cuma cukup 2 baris, jadi menu digeser (window) biar
// item yang sedang dipilih selalu kelihatan.
// =====================================
void tampilMenu() {
  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();

  const int xText = 7;   // tulisan dimulai setelah kursor
  const int xCursor = 1; // kursor mulai X=2

  const char* items[JUMLAH_MENU] = {
    "TEG1", "TEG2", "TEG3", "ADVT", "AM16",
    "AM21", "AM24", "BAD", "PICK", "STOP"
  };

  // Window 2 baris yang mengikuti menuIndex.
  int top = menuIndex - 1;
  if (top < 0) top = 0;
  if (top > JUMLAH_MENU - 2) top = JUMLAH_MENU - 2;

  for (int i = 0; i < 2; i++) {
    int idx = top + i;

    // Tulisan menu tetap font SystemFont5x7.
    dmd.drawString(xText, i * 8, String(items[idx]));

    // Hanya item aktif yang mendapat kursor pixel custom.
    if (idx == menuIndex) {
      drawMenuCursor(xCursor, i * 8);
    }
  }
}

// =====================================
// GLD1IS DISPLAY (SystemFont5x7)
// =====================================
String konversiPoint(int p) {
  // Setting target hanya membaca skor GAME/SET besar,
  // tidak mengubah tampilan skor poin tenis.
  if (p == 0) return "0";
  if (p == 1) return "15";
  if (p == 2) return "30";
  if (p == 3) return "40";
  return "0";
}

// =====================================
// TEG3: seperti TEG2, tetapi TANPA flip-flop.
// Awal/game selesai: skor GAME besar.
// Setelah tambah/kurang poin: skor POIN kecil (0/15/30/40).
// Pada 40-40 tetap menampilkan poin sampai game benar-benar berubah.
// =====================================
void tampilGld3() {
  if (showEfek) return;
  dmd.clearScreen();
  if (gld3ShowPoint) {
    drawTen2PointScore(nilaiPointTenis(tenisPointKiri), nilaiPointTenis(tenisPointKanan));
    drawServiceSideTen2();
  } else {
    drawTen2GameScore(tenisGameKiri, tenisGameKanan);
  }
}

void updateGld3DisplayAfterPoint(int oldGameKiri, int oldGameKanan) {
  if (currentMode != GLD3) return;
  bool gameBerubah = (tenisGameKiri != oldGameKiri || tenisGameKanan != oldGameKanan);
  gld3ShowPoint = !gameBerubah;
}

void handleGld3Display() {
  // Sengaja kosong: TEG3 tidak memakai timer atau flip-flop otomatis.
}

// =====================================
// BIGNUM KHUSUS GLD1 - GAME SCORE BAWAH
// Digit 0-9: lebar 6 pixel, tinggi 8 pixel, garis lebih tebal.
// Baris Y=7 dikosongkan sebagai gap 1 pixel; angka di Y=8..15.
// =====================================
const uint8_t gld1Digit6x8[10][8] PROGMEM = {
  {0b111111,0b111111,0b110011,0b110011,0b110011,0b110011,0b111111,0b111111}, // 0
  {0b001100,0b001100,0b011100,0b001100,0b001100,0b001100,0b001100,0b001100}, // 1
  {0b111111,0b111111,0b000011,0b000011,0b111111,0b110000,0b111111,0b111111}, // 2
  {0b111111,0b111111,0b000011,0b001111,0b001111,0b000011,0b111111,0b111111}, // 3
  {0b110011,0b110011,0b110011,0b111111,0b111111,0b000011,0b000011,0b000011}, // 4
  {0b111111,0b111111,0b110000,0b111111,0b111111,0b000011,0b111111,0b111111}, // 5
  {0b111111,0b111111,0b110000,0b111111,0b111111,0b110011,0b111111,0b111111}, // 6
  {0b111111,0b111111,0b000011,0b000110,0b001100,0b001100,0b001100,0b001100}, // 7
  {0b111111,0b111111,0b110011,0b111111,0b111111,0b110011,0b111111,0b111111}, // 8
  {0b111111,0b111111,0b110011,0b111111,0b111111,0b000011,0b111111,0b111111}  // 9
};

void drawGld1Digit6x8(int digit, int x, int y) {
  if (digit < 0) digit = 0;
  if (digit > 9) digit = 9;

  for (int row = 0; row < 8; row++) {
    uint8_t bits = pgm_read_byte(&gld1Digit6x8[digit][row]);
    for (int col = 0; col < 6; col++) {
      if (bits & (1 << (5 - col))) {
        dmd.setPixel(x + col, y + row, GRAPHICS_ON);
      }
    }
  }
}

void drawGld1GameScoreBig(int kiri, int kanan) {
  // Angka 6x8 di Y=8..15; baris Y=7 tetap kosong sebagai gap 1 pixel.
  // Komposisi dipusatkan: digit kiri, strip, digit kanan.
  const int y = 8;
  const int xKiri = 6;
  const int xDash = 14;
  const int xKanan = 19;

  drawGld1Digit6x8(kiri, xKiri, y);
  for (int x = xDash; x < xDash + 3; x++) {
    dmd.setPixel(x, y + 4, GRAPHICS_ON);
  }
  drawGld1Digit6x8(kanan, xKanan, y);
}

void tampilTenis() {
  if (showEfek) return;

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();

  String kiri  = konversiPoint(tenisPointKiri);
  String kanan = konversiPoint(tenisPointKanan);

  dmd.drawString(1, 0, kiri);
  int posKanan = 32 - kanan.length() * 6;
  dmd.drawString(posKanan, 0, kanan);

  if (currentMode == GLD1) {
    // GLD1 saja: bignum tinggi 8 pixel, dengan gap 1 pixel di atasnya.
    drawGld1GameScoreBig(tenisGameKiri, tenisGameKanan);
  } else {
    // GLD3 tetap mempertahankan tampilan skor bawah sebelumnya.
    String gKiri  = String(tenisGameKiri);
    String gKanan = String(tenisGameKanan);

    int dashWidth  = 4;
    int gapSebelum = 1;
    int gapSesudah = 2;
    int lebarKiri  = gKiri.length() * 6;
    int lebarDash  = dashWidth + gapSebelum + gapSesudah;
    int lebarKanan = gKanan.length() * 6;
    int totalLebar = lebarKiri + lebarDash + lebarKanan;

    int geserKanan = 1;
    int startPos = ((32 - totalLebar) / 2) + geserKanan;
    int posKiriGame  = startPos;
    int posDash      = posKiriGame + lebarKiri + gapSebelum;
    int posKananGame = posDash + dashWidth + gapSesudah;

    dmd.drawString(posKiriGame, 8, gKiri);
    dmd.drawString(posKananGame, 8, gKanan);

    int dashY = 11;
    for (int x = posDash; x < posDash + dashWidth; x++) {
      dmd.setPixel(x, dashY, GRAPHICS_ON);
    }
  }
// bar tenis 7 juli

drawServiceSide();

}

// =====================================
// MODE TEN3 - TENIS DENGAN DEUCE / ADVANTAGE (model turnamen)
// Tampilan sama persis dengan mode TEN biasa (font kecil, baris
// poin di atas, baris game/set di bawah, bar service di bawah).
// Bedanya cuma di ATURAN: begitu 40-40 (deuce), pemenang poin
// berikutnya jadi "AD" (advantage). Kalau sisi yang sedang AD
// menang poin lagi -> menang game. Kalau lawannya yang menang
// poin -> balik ke deuce (40-40) lagi, dst.
// =====================================
String konversiPointTen3(int p) {
  if (p == 0) return "0";
  if (p == 1) return "15";
  if (p == 2) return "30";
  if (p == 3) return "40";
  return "0";
}

// bar service khusus TEN3 (variabel poin sendiri, gaya sama seperti TEN biasa)
void drawServiceSideTen3() {
  drawBar4x2(0, 14, GRAPHICS_OFF);
  drawBar4x2(28, 14, GRAPHICS_OFF);

  bool kanan =
      (ten3PointKiri == ten3PointKanan) ||
      (ten3PointKiri == 2 && ten3PointKanan == 0) ||   // 30-0
      (ten3PointKiri == 3 && ten3PointKanan == 1) ||   // 40-15
      (ten3PointKiri == 0 && ten3PointKanan == 2) ||   // 0-30
      (ten3PointKiri == 1 && ten3PointKanan == 3);     // 15-40

  if (kanan)
    drawBar4x2(28, 14, GRAPHICS_ON);
  else
    drawBar4x2(0, 14, GRAPHICS_ON);
}

void tampilTen3() {
  if (showEfek) return;

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();

  String kiri, kanan;
  if (ten3Adv == 1) {
    kiri  = "AD";
    kanan = "40";
  } else if (ten3Adv == 2) {
    kiri  = "40";
    kanan = "AD";
  } else {
    kiri  = konversiPointTen3(ten3PointKiri);
    kanan = konversiPointTen3(ten3PointKanan);
  }

  dmd.drawString(1, 0, kiri);
  int posKanan = 32 - kanan.length() * 6;
  dmd.drawString(posKanan, 0, kanan);

  // ================================
  // GAME SCORE BAWAH (kiri - kanan), sama gaya seperti TEN biasa
  // ================================
  String gKiri  = String(ten3GameKiri);
  String gKanan = String(ten3GameKanan);

  int dashWidth  = 4;
  int gapSebelum = 1;
  int gapSesudah = 2;

  int lebarKiri  = gKiri.length()  * 6;
  int lebarDash  = dashWidth + gapSebelum + gapSesudah;
  int lebarKanan = gKanan.length() * 6;
  int totalLebar = lebarKiri + lebarDash + lebarKanan;

  int geserKanan = 1;
  int startPos = ((32 - totalLebar) / 2) + geserKanan;

  int posKiriGame  = startPos;
  int posDash      = posKiriGame + lebarKiri + gapSebelum;
  int posKananGame = posDash + dashWidth + gapSesudah;

  dmd.drawString(posKiriGame,  8, gKiri);
  dmd.drawString(posKananGame, 8, gKanan);

  int dashY = 11;
  for (int x = posDash; x < posDash + dashWidth; x++) {
    dmd.setPixel(x, dashY, GRAPHICS_ON);
  }

  drawServiceSideTen3();
}

// TAMBAH POIN TEN3 (kiri) - dengan logika deuce/advantage
void tambahPointTen3Kiri() {
  bunyiPlus();

  if (ten3Adv == 2) {
    // kanan sedang advantage, kiri menang poin -> balik ke deuce
    ten3Adv = 0;
  } else if (ten3PointKiri == 3 && ten3PointKanan == 3) {
    // deuce (40-40)
    if (ten3Adv == 1) {
      // kiri sudah AD, menang poin lagi -> menang game
      ten3GameKiri++;
      ten3PointKiri  = 0;
      ten3PointKanan = 0;
      ten3Adv = 0;
    } else {
      ten3Adv = 1;   // kiri jadi advantage
    }
  } else if (ten3PointKiri == 3) {
    // kiri sudah 40, kanan belum 40 -> menang game
    ten3GameKiri++;
    ten3PointKiri  = 0;
    ten3PointKanan = 0;
    ten3Adv = 0;
  } else {
    ten3PointKiri++;
  }

  mulaiEfek("+1", 0);
}

// TAMBAH POIN TEN3 (kanan) - mirror dari kiri
void tambahPointTen3Kanan() {
  bunyiPlus();

  if (ten3Adv == 1) {
    ten3Adv = 0;
  } else if (ten3PointKanan == 3 && ten3PointKiri == 3) {
    if (ten3Adv == 2) {
      ten3GameKanan++;
      ten3PointKiri  = 0;
      ten3PointKanan = 0;
      ten3Adv = 0;
    } else {
      ten3Adv = 2;
    }
  } else if (ten3PointKanan == 3) {
    ten3GameKanan++;
    ten3PointKiri  = 0;
    ten3PointKanan = 0;
    ten3Adv = 0;
  } else {
    ten3PointKanan++;
  }

  mulaiEfek("+1", 1);
}

// KURANG POIN TEN3 (kiri) - undo sederhana:
// kalau lagi advantage, lepas dulu advantage-nya (balik ke deuce).
// kalau tidak, kurangi poin normal; kalau poin 0, kurangi game.
void kurangPointTen3Kiri() {
  if (ten3Adv == 1) {
    ten3Adv = 0;
    bunyiMinus();
    mulaiEfek("-1", 0);
  } else if (ten3PointKiri > 0) {
    ten3PointKiri--;
    bunyiMinus();
    mulaiEfek("-1", 0);
  } else if (ten3GameKiri > 0) {
    ten3GameKiri--;
    bunyiMinus();
    mulaiEfek("-1", 0);
  }
}

void kurangPointTen3Kanan() {
  if (ten3Adv == 2) {
    ten3Adv = 0;
    bunyiMinus();
    mulaiEfek("-1", 1);
  } else if (ten3PointKanan > 0) {
    ten3PointKanan--;
    bunyiMinus();
    mulaiEfek("-1", 1);
  } else if (ten3GameKanan > 0) {
    ten3GameKanan--;
    bunyiMinus();
    mulaiEfek("-1", 1);
  }
}

// =====================================
// MODE TEN2 - TAMPILAN BIGNUM 2 SLIDE (poin <-> game/set)
// Pakai skor & fungsi yang sama dengan mode Tenis biasa,
// cuma cara gambarnya beda (bignum, full layar, gantian).
// =====================================

// konversi poin internal (0/1/2/3) ke angka asli (0/15/30/40)
// dipakai khusus buat ditampilkan di bignum (drawBigScore butuh angka, bukan String)
int nilaiPointTenis(int p) {
  if (p == 0) return 0;
  if (p == 1) return 15;
  if (p == 2) return 30;
  if (p == 3) return 40;
  return 0;
}

// =====================================
// DIGIT "0" VERSI SEMPIT (6 kolom, bukan 7) - KHUSUS SLIDE 1 (poin) TEN2
// Cuma stroke kanan digit "0" yang dipangkas 1 kolom (jadi 1px, bukan 2px),
// biar momen "40-30" dkk tidak mepet. bignum.h TIDAK diubah — jadi Americano
// dan slide 2 (game/set) TEN2 tetap pakai digit "0" normal 7 kolom.
// =====================================
const uint8_t digit0Sempit[13] PROGMEM = {
  0b11111100,
  0b11111100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11001100,
  0b11111100,
  0b11111100
};

// lebar digit khusus perhitungan spacing slide 1 TEN2: "0" = 6, selain itu 7 (DIGIT_W)
uint8_t lebarDigitTen2(int d) {
  return (d == 0) ? 6 : DIGIT_W;
}

// gambar 1 digit untuk slide 1 TEN2; num==0 pakai bitmap sempit, selain itu pakai bigDigit standar
void drawDigitTen2(int num, int x, int y) {
  const uint8_t* pattern = (num == 0) ? digit0Sempit : bigDigit[num];

  for (uint8_t row = 0; row < DIGIT_H; row++) {
    uint8_t bits = pgm_read_byte(&pattern[row]);
    for (uint8_t col = 0; col < 8; col++) {
      if ((bits >> (7 - col)) & 1)
        dmd.setPixel(x + col, y + row, GRAPHICS_ON);
    }
  }
}

// versi drawBigScore khusus slide 1 TEN2, sadar lebar per-digit (buat digit "0" sempit)
// =====================================
// TITIK TENGAH TEN2 - FIXED 2x3 PIXEL
// Panel P10 = 32x16
// X = 15..16, Y = 6..8
// =====================================
void drawTen2CenterDot() {
  for (int x = 15; x <= 16; x++) {
    for (int y = 6; y <= 8; y++) {
      dmd.setPixel(x, y, GRAPHICS_ON);
    }
  }
}

// =====================================
// SCORE TEN2 SLIDE 1
//
// ATURAN POSISI:
// 1. 0 kiri  -> mulai X=4 (4 bit kosong dari kiri)
// 2. 0 kanan -> mulai X=21 (4 bit kosong dari kanan,
//    dengan lebar area digit 7 bit)
// 3. 15/30/40 terhadap sesama skor tetap memakai
//    perhitungan/posisi kode lama.
// 4. Titik tengah selalu FIX 2x3 pixel:
//    X=15..16, Y=6..8.
// =====================================
void drawTen2PointScore(int kiri, int kanan) {
  dmd.clearScreen();

  uint8_t dK  = (kiri  >= 10) ? 2 : 1;
  uint8_t dKn = (kanan >= 10) ? 2 : 1;
  const uint8_t dotW = 3;
  const int y = 1;

  // =====================================================
  // KASUS KHUSUS: 0 - 0
  // =====================================================
  if (kiri == 0 && kanan == 0) {
    drawDigitTen2(0, 4, y);     // 4 bit kosong dari kiri
    drawTen2CenterDot();        // titik FIX 2x3
    drawDigitTen2(0, 22, y);    // khusus 0-0: 4 bit kosong dari kanan (0, 21, y); 
    return;
  }

  // =====================================================
  // KASUS KHUSUS: 0 DI KIRI
  // Contoh: 0-15, 0-30, 0-40
  // =====================================================
  if (kiri == 0 && kanan != 0) {
    drawDigitTen2(0, 4, y);     // 0 kiri mulai X=4

    drawTen2CenterDot();        // titik FIX 2x3

    // Skor kanan diletakkan setelah titik tengah.
    // Posisi digit non-zero tetap memakai lebar digit TEN2.
    int xKanan = 18;

    if (dKn == 2) {
      int d1 = kanan / 10;
      int d2 = kanan % 10;
      int gapKanan = ((kanan % 10) == 0) ? 1 : 0;

      drawDigitTen2(d1, xKanan, y);
      xKanan += lebarDigitTen2(d1) + gapKanan;
      drawDigitTen2(d2, xKanan, y);
    } else {
      drawDigitTen2(kanan, xKanan, y);
    }

    return;
  }

  // =====================================================
  // KASUS KHUSUS: 0 DI KANAN
  // Contoh: 15-0, 30-0, 40-0
  // =====================================================
  if (kanan == 0 && kiri != 0) {

    // Skor kiri tetap mengikuti layout TEN2.
    // Untuk 15/30/40 posisi kiri tetap di area kiri.
    int xKiri;

    if (kiri == 15) {
      xKiri = 0;//xKiri = 4;   // khusus 15-0, geser 15 ke kiri agar tidak menabrak titik
    } else {
      xKiri = 0;
    }

    if (dK == 2) {
      int d1 = kiri / 10;
      int d2 = kiri % 10;
      int gapKiri = ((kiri % 10) == 0) ? 1 : 0;

      drawDigitTen2(d1, xKiri, y);
      xKiri += lebarDigitTen2(d1) + gapKiri;
      drawDigitTen2(d2, xKiri, y);
    } else {
      drawDigitTen2(kiri, xKiri, y);
    }

    drawTen2CenterDot();        // titik FIX 2x3
    drawDigitTen2(0, 22, y);     // 4 bit kosong dari kanan

    return;
  }

  // =====================================================
  // NORMAL
  // 15-15, 30-15, 40-30, dst.
  // KODE LAMA DIPERTAHANKAN.
  // =====================================================

  int gapKiri  = (dK == 2 && (kiri % 10) == 0) ? 1 : 0;
  int gapKanan = (dKn == 2 && (kanan % 10) == 0) ? 1 : 0;

  int lebarKiri =
      (dK == 2)
      ? lebarDigitTen2(kiri / 10)
        + gapKiri
        + lebarDigitTen2(kiri % 10)
      : lebarDigitTen2(kiri);

  int lebarKanan =
      (dKn == 2)
      ? lebarDigitTen2(kanan / 10)
        + gapKanan
        + lebarDigitTen2(kanan % 10)
      : lebarDigitTen2(kanan);

  int total  = lebarKiri + dotW + lebarKanan;
  int startX = (32 - total) / 2;

  // ===== KIRI =====
  int xKiri = startX;

  if (dK == 2) {
    int d1 = kiri / 10;
    int d2 = kiri % 10;

    drawDigitTen2(d1, xKiri, y);
    xKiri += lebarDigitTen2(d1) + gapKiri;
    drawDigitTen2(d2, xKiri, y);
  } else {
    drawDigitTen2(kiri, xKiri, y);
  }

  // ===== TITIK TENGAH FIX =====
  drawTen2CenterDot();

  // ===== KANAN =====
  // Posisi normal kode lama tetap dihitung dari titik/score kiri.
  // Untuk skor normal (bukan kasus 0 khusus), layout lama tidak berubah.
  // Jika skor kiri bukan 0, beri 1 bit kosong
  // setelah titik tengah sebelum angka kanan.
  // Khusus 15-15, 30-15, 40-15, dst.
  int xKanan = startX + lebarKiri + dotW + 1;

  if (dKn == 2) {
    int d1 = kanan / 10;
    int d2 = kanan % 10;

    drawDigitTen2(d1, xKanan, y);
    xKanan += lebarDigitTen2(d1) + gapKanan;
    drawDigitTen2(d2, xKanan, y);
  } else {
    drawDigitTen2(kanan, xKanan, y);
  }
}

// =====================================
// GAMBAR STRIP TENGAH (8x2) - PEMISAH SLIDE 2 TEN2
// Sengaja beda dari titik (slide 1) biar orang gampang bedain
// lagi lihat skor poin atau skor game/set.
// =====================================
void drawStripTen2(int x, int y) {
  for (int dx = 0; dx < 8; dx++) {
    dmd.setPixel(x + dx, y,     GRAPHICS_ON);
    dmd.setPixel(x + dx, y + 1, GRAPHICS_ON);
  }
}

// versi drawBigScore khusus slide 2 TEN2 (skor game/set): digit standar
// (bukan digit "0" sempit), pemisah tengah strip 8x2 (bukan titik)
void drawTen2GameScore(int kiri, int kanan) {
  dmd.clearScreen();

  uint8_t dK  = (kiri  >= 10) ? 2 : 1;
  uint8_t dKn = (kanan >= 10) ? 2 : 1;
  const uint8_t stripW  = 8;
  const uint8_t gapStrip = 2;   // jarak sebelum & sesudah strip: <2bit><strip8x2><2bit>

  int lebarKiri  = dK  * DIGIT_W;
  int lebarKanan = dKn * DIGIT_W;

  int total  = lebarKiri + gapStrip + stripW + gapStrip + lebarKanan;
  int startX = (32 - total) / 2;
  int y = 1;

  // ===== KIRI =====
  int xKiri = startX;
  if (dK == 2) {
    drawBigDigit(dmd, kiri / 10, xKiri, y);
    xKiri += DIGIT_W;
    drawBigDigit(dmd, kiri % 10, xKiri, y);
    xKiri += DIGIT_W;
  } else {
    drawBigDigit(dmd, kiri, xKiri, y);
    xKiri += DIGIT_W;
  }

  // ===== STRIP TENGAH (posisi tengah layar secara vertikal) =====
  int stripX = xKiri + gapStrip;
  int stripY = 7;
  drawStripTen2(stripX, stripY);

  // ===== KANAN =====
  int xKanan = stripX + stripW + gapStrip;
  if (dKn == 2) {
    drawBigDigit(dmd, kanan / 10, xKanan, y);
    xKanan += DIGIT_W;
    drawBigDigit(dmd, kanan % 10, xKanan, y);
  } else {
    drawBigDigit(dmd, kanan, xKanan, y);
  }
}

void tampilTen2() {
  if (showEfek) return;

  if (!ten2SlideGame) {
    // Slide poin: 0/15/30/40 + indikator service
    drawTen2PointScore(nilaiPointTenis(tenisPointKiri), nilaiPointTenis(tenisPointKanan));
    drawServiceSideTen2();
  } else {
    // Slide game/set: skor besar + strip 8x2
    drawTen2GameScore(tenisGameKiri, tenisGameKanan);
  }
}

// =====================================
// GLD12: URUTAN TAMPILAN
// Tekan +/- -> POIN dulu -> GAME/SET besar -> flip-flop terus.
// Setiap ada input baru, urutan di-reset lagi ke POIN.
// =====================================
void mulaiTen2PointPreview() {
  // Setiap input baru selalu mulai dari SLIDE POIN
  showEfek = false;
  ten2SlideGame = false;
  ten2PointPreview = true;
  ten2PointPreviewStart = millis();
  ten2LastSlide = millis();

  drawTen2PointScore(
    nilaiPointTenis(tenisPointKiri),
    nilaiPointTenis(tenisPointKanan)
  );
  drawServiceSideTen2();
}

void handleTen2PointPreview() {
  if (!ten2PointPreview) return;

  // Setelah 1 detik, pindah ke score GAME/SET
  if (millis() - ten2PointPreviewStart >= TEN2_POINT_PREVIEW_MS) {
    ten2PointPreview = false;
    ten2SlideGame = true;
    ten2LastSlide = millis();

    drawTen2GameScore(tenisGameKiri, tenisGameKanan);
  }
}

// =====================================
// GLD12 FLIP-FLOP
// Setelah preview poin 1 detik:
// GAME -> POIN -> GAME -> POIN terus-menerus.
// Setiap input baru selalu reset ke POIN.
// =====================================
void handleTen2Slide() {

  // =====================================================
  // JANGAN melakukan flip-flop selama animasi +1/-1.
  // cekEfekSelesai() yang akan memulai preview poin.
  // =====================================================
  if (showEfek) {
    return;
  }

  // =====================================================
  // PREVIEW SCORE POIN
  // Setelah animasi selesai, tampil poin selama 1 detik.
  // =====================================================
  if (ten2PointPreview) {

    if (millis() - ten2PointPreviewStart >= TEN2_POINT_PREVIEW_MS) {

      ten2PointPreview = false;

      // Setelah poin -> langsung GAME/SET besar
      ten2SlideGame = true;
      ten2LastSlide = millis();

      drawTen2GameScore(tenisGameKiri, tenisGameKanan);
    }

    return;
  }

  // =====================================================
  // FLIP-FLOP NORMAL
  // GAME -> POIN -> GAME -> POIN ...
  // =====================================================
  if (millis() - ten2LastSlide >= TEN2_SLIDE_INTERVAL_MS) {

    ten2LastSlide = millis();
    ten2SlideGame = !ten2SlideGame;

    if (ten2SlideGame) {

      // SLIDE 2: GAME/SET BESAR
      drawTen2GameScore(
        tenisGameKiri,
        tenisGameKanan
      );

    } else {

      // SLIDE 1: SCORE POIN
      drawTen2PointScore(
        nilaiPointTenis(tenisPointKiri),
        nilaiPointTenis(tenisPointKanan)
      );

      drawServiceSideTen2();
    }
  }
}

// =====================================
// TAMBAH POIN TENIS
// =====================================
void tambahPointTenisKiri() {
  int oldGameKiri = tenisGameKiri;
  int oldGameKanan = tenisGameKanan;
  bunyiPlus();

  if (tenisPointKiri < 3) {
    tenisPointKiri++;
    sisaMenangUntukUndo = 0;
  } else {
    savedLawanSaatKiriMenang = tenisPointKanan;
    tenisGameKiri++;
    tenisPointKiri = 0;
    tenisPointKanan = 0;
    sisaMenangUntukUndo = 1;
  }

  updateGld3DisplayAfterPoint(oldGameKiri, oldGameKanan);
  mulaiEfek("+1", 0);
}

void tambahPointTenisKanan() {
  int oldGameKiri = tenisGameKiri;
  int oldGameKanan = tenisGameKanan;
  bunyiPlus();

  if (tenisPointKanan < 3) {
    tenisPointKanan++;
    sisaMenangUntukUndo = 0;
  } else {
    savedLawanSaatKananMenang = tenisPointKiri;
    tenisGameKanan++;
    tenisPointKiri = 0;
    tenisPointKanan = 0;
    sisaMenangUntukUndo = 2;
  }

  updateGld3DisplayAfterPoint(oldGameKiri, oldGameKanan);
  mulaiEfek("+1", 1);
}

void kurangPointTenisKiri() {
  int oldGameKiri = tenisGameKiri;
  int oldGameKanan = tenisGameKanan;
  if (tenisPointKiri > 0) {
    tenisPointKiri--;
    bunyiMinus();
    mulaiEfek("-1", 0);
  } else if (tenisGameKiri > 0) {
    tenisGameKiri--;
    if (sisaMenangUntukUndo == 1) {
      tenisPointKiri = 3;
      tenisPointKanan = savedLawanSaatKiriMenang;
      sisaMenangUntukUndo = 0;
    }
    bunyiMinus();
    mulaiEfek("-1", 0);
  }
  updateGld3DisplayAfterPoint(oldGameKiri, oldGameKanan);
}

void kurangPointTenisKanan() {
  int oldGameKiri = tenisGameKiri;
  int oldGameKanan = tenisGameKanan;
  if (tenisPointKanan > 0) {
    tenisPointKanan--;
    bunyiMinus();
    mulaiEfek("-1", 1);
  } else if (tenisGameKanan > 0) {
    tenisGameKanan--;
    if (sisaMenangUntukUndo == 2) {
      tenisPointKanan = 3;
      tenisPointKiri = savedLawanSaatKananMenang;
      sisaMenangUntukUndo = 0;
    }
    bunyiMinus();
    mulaiEfek("-1", 1);
  }
  updateGld3DisplayAfterPoint(oldGameKiri, oldGameKanan);
}

// =====================================
// KOREKSI LINE 2 (skor set/game baris bawah)
// Shortcut kombinasi tombol khusus mode Tenis, tidak memakai
// mulaiEfek() supaya tidak mengganggu alur efek +1/-1 poin normal;
// cukup update angka lalu gambar ulang layar Tenis.
// 2+4 = Line2 kiri +   | 3+4 = Line2 kanan +
// 2+5 = Line2 kiri -   | 3+5 = Line2 kanan -
// =====================================
void tambahLine2Kiri() {
  tenisGameKiri++;
  bunyiPlus();
  if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
  else tampilTenis();
}

void tambahLine2Kanan() {
  tenisGameKanan++;
  bunyiPlus();
  if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
  else tampilTenis();
}

void kurangLine2Kiri() {
  if (tenisGameKiri > 0) {
    tenisGameKiri--;
    bunyiMinus();
    if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
    else tampilTenis();
  }
}

void kurangLine2Kanan() {
  if (tenisGameKanan > 0) {
    tenisGameKanan--;
    bunyiMinus();
    if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
    else tampilTenis();
  }
}

void drawBar4x2(int x, int y, DMDGraphicsMode mode)
{
  for (int dx = 0; dx < 4; dx++) {
    dmd.setPixel(x + dx, y, mode);
    dmd.setPixel(x + dx, y + 1, mode);
  }
}


//// bar tenis 12 juli 11.51
// =====================================
// INDIKATOR SERVICE
// Skor sama  -> kanan
// Skor beda  -> kiri
// =====================================
void drawServiceSide()
{
  // Hapus indikator lama
drawBar4x2(0, 14, GRAPHICS_OFF);
drawBar4x2(28, 14, GRAPHICS_OFF);


  bool kanan =
      // Skor sama
      (tenisPointKiri == tenisPointKanan) ||

      // Kondisi khusus
      (tenisPointKiri == 2 && tenisPointKanan == 0) ||   // 30-0
      (tenisPointKiri == 3 && tenisPointKanan == 1) ||   // 40-15
      (tenisPointKiri == 0 && tenisPointKanan == 2) ||   // 0-30
      (tenisPointKiri == 1 && tenisPointKanan == 3);     // 15-40

if (kanan)
    drawBar4x2(28, 14, GRAPHICS_ON);
else
    drawBar4x2(0, 14, GRAPHICS_ON);

}

// =====================================
// INDIKATOR SERVICE - VERSI TEN2 (bar 8x1, bukan 4x2)
// Dipisah dari drawServiceSide() supaya mode Tenis lama
// (font kecil) tetap pakai bar 4x2 seperti sebelumnya.
// Cuma 1 baris pixel (y=15) biar tidak mepet sama digit bignum.
// =====================================
void drawBar8x1(int x, int y, DMDGraphicsMode mode)
{
  for (int dx = 0; dx < 8; dx++) {
    dmd.setPixel(x + dx, y, mode);
  }
}

void drawServiceSideTen2()
{
  // Hapus indikator lama
  drawBar8x1(0,  15, GRAPHICS_OFF);
  drawBar8x1(24, 15, GRAPHICS_OFF);

  bool kanan =
      (tenisPointKiri == tenisPointKanan) ||
      (tenisPointKiri == 2 && tenisPointKanan == 0) ||   // 30-0
      (tenisPointKiri == 3 && tenisPointKanan == 1) ||   // 40-15
      (tenisPointKiri == 0 && tenisPointKanan == 2) ||   // 0-30
      (tenisPointKiri == 1 && tenisPointKanan == 3);     // 15-40

  if (kanan)
    drawBar8x1(24, 15, GRAPHICS_ON);
  else
    drawBar8x1(0,  15, GRAPHICS_ON);
}

// =====================================
// BAR INDIKATOR AMERICANO
// =====================================
bool barKanan(int total)
{
  switch (total)
  {
    case 0:
    case 2:
    case 4:
    case 5:
    case 7:
    case 9:
    case 10:
    case 12:
    case 14:
    case 15:
    case 17:
    case 19:
    case 20:
      return true;
  }
  return false;
}

byte panjangBar(int total)
{
    if (total <= 0) return 0;
    if (total >= 20) return 10;

    return (total + 1) / 2;
}

int getAmericanoTarget() {
  if (currentMode == AM16) return 16;
  if (currentMode == AM24) return 24;
  return 21;
}

void mulaiAmericanoMatchPoint() {
  showEfek   = false;
  matchPoint = true;
  flipState  = false;
  lastFlip   = millis();
  espNoTone(buzzer);
  drawAmericanoSmallScore(scoreKiri, scoreKanan);
  drawAmericanoBar();
}

void drawAmericanoBar()
{
    int total = scoreKiri + scoreKanan;

    // Hapus bar kiri
    for (byte x = 0; x <= 9; x++)
    {
        dmd.setPixel(x, 15, GRAPHICS_OFF);
    }

    // Hapus bar kanan
    for (byte x = 22; x <= 31; x++)
    {
        dmd.setPixel(x, 15, GRAPHICS_OFF);
    }

    if (total >= getAmericanoTarget())
        return;

    if (barKanan(total))
    {
        // Bar kanan penuh (10 LED)
        for (byte x = 22; x <= 31; x++)
        {
            dmd.setPixel(x, 15, GRAPHICS_ON);
        }
    }
    else
    {
        // Bar kiri penuh (10 LED)
        for (byte x = 0; x <= 9; x++)
        {
            dmd.setPixel(x, 15, GRAPHICS_ON);
        }
    }
}

// =====================================
// AM21 SCORE KHUSUS 0-9
//
// Untuk skor 0-9 di kedua sisi:
// - titik tengah FIX tetap 2x3: X=15..16, Y=6..8
// - angka kiri X=4
// - angka kanan X=21
//
// Jika salah satu skor menjadi 10-21:
// - titik tengah tetap FIX di tengah
// - skor 2 digit kiri rata kiri (X=0)
// - skor 2 digit kanan rata kanan (X=18)
// - sisi yang masih 1 digit tetap memakai skema 0-9.
// Hasilnya proporsional tanpa menggeser titik tengah.
// =====================================
void drawAmericanoSmallScore(int kiri, int kanan) {
  dmd.clearScreen();

  const int y = 1;

  // =====================================================
  // AM21 - LAYOUT MANUAL, BUKAN ALIGN CENTER TOTAL
  //
  // Desain 0-21 HARUS sama persis dengan 0-20
  // Desain 21-0 HARUS sama persis dengan 20-0
  //
  // 0-20 / 0-21:
  //   0  kiri : X=4
  //   dot     : X=14..15  (khusus sisi kanan 20/21)
  //   20/21   : X=17 dan X=25
  //
  // 20-0 / 21-0:
  //   20/21 kiri : X=0 dan X=8
  //   dot        : X=17..18
  //   0 kanan    : X=22
  //
  // TIDAK ADA perhitungan totalLebar / startX untuk
  // 0-20, 0-21, 20-0, 21-0.
  // =====================================================

  // =====================================================
  // CASE 0-20 DAN 0-21
  // =====================================================
  if (kiri == 0 && (kanan == 20 || kanan == 21)) {

    // 0 kiri - posisi tetap seperti 0-20
    drawBigDigit(dmd, 0, 4, y);

    // Dot 2x3 - posisi desain 0-20
    for (int yy = 6; yy <= 8; yy++) {
      dmd.setPixel(14, yy, GRAPHICS_ON);
      dmd.setPixel(15, yy, GRAPHICS_ON);
    }

    // 20 / 21 - posisi TETAP, tidak di-center ulang
    drawBigDigit(dmd, kanan / 10, 17, y);
    drawBigDigit(dmd, kanan % 10, 25, y);

    return;
  }

  // =====================================================
  // CASE 20-0 DAN 21-0
  // =====================================================
  if ((kiri == 20 || kiri == 21) && kanan == 0) {

    // 20 / 21 kiri - posisi sama persis dengan 20-0
    drawBigDigit(dmd, kiri / 10, 0, y);
    drawBigDigit(dmd, kiri % 10, 8, y);

    // Dot 2x3 - posisi sama persis dengan 20-0
    for (int yy = 6; yy <= 8; yy++) {
      dmd.setPixel(17, yy, GRAPHICS_ON);
      dmd.setPixel(18, yy, GRAPHICS_ON);
    }

    // 0 kanan - posisi sama persis dengan 20-0
    drawBigDigit(dmd, 0, 22, y);

    return;
  }

  // =====================================================
  // CASE KHUSUS 20-1
  // Angka 20 kiri diberi 1 bit space antara 2 dan 0.
  // Titik 2x3 mulai X=17 (X=17..18).
  // Angka 1 kanan tetap pada posisi sisi kanan.
  // =====================================================
  if (kiri == 20 && kanan == 1) {

    // 20 kiri: beri 1 bit gap antara 2 dan 0
    drawBigDigit(dmd, 2, 0, y);
    drawBigDigit(dmd, 0, 8, y);

    // Titik 2x3 mulai X=17
    for (int yy = 6; yy <= 8; yy++) {
      dmd.setPixel(17, yy, GRAPHICS_ON);
      dmd.setPixel(18, yy, GRAPHICS_ON);
    }

    // 1 kanan
    drawBigDigit(dmd, 1, 21, y);

    return;
  }

  // =====================================================
  // CASE LAIN - PERTAHANKAN LAYOUT YANG SUDAH PAS
  // =====================================================
  bool kiri2  = (kiri >= 10);
  bool kanan2 = (kanan >= 10);

  // Dot normal
  int dotX = 15;

  if (kiri == 0 && kanan == 20) {
    dotX = 14;
  }
  else if (kiri == 20 && kanan == 0) {
    dotX = 17;
  }
  else if (kiri == 1 && kanan == 20) {
    // Khusus 1-20: geser dot 1 bit ke kiri.
    // Sebelumnya X=15..16 -> sekarang X=14..15.
    dotX = 14;
  }

  for (int yy = 6; yy <= 8; yy++) {
    dmd.setPixel(dotX, yy, GRAPHICS_ON);
    dmd.setPixel(dotX + 1, yy, GRAPHICS_ON);
  }

  // KIRI
  if (!kiri2) {
    drawBigDigit(dmd, kiri, 4, y);
  } else {
    drawBigDigit(dmd, kiri / 10, 0, y);

    int xSatuan = (kiri == 20 && kanan == 0) ? 8 : 7;
    drawBigDigit(dmd, kiri % 10, xSatuan, y);
  }

  // KANAN
  if (!kanan2) {
    drawBigDigit(dmd, kanan, 21, y);
  } else {
    int xPuluhan = (kiri == 0 && kanan == 20) ? 17 : 18;

    // Khusus 1-20: beri 1 bit space antara angka 2 dan 0.
    // Dot tetap mulai X=15 (2x3 pixel).
    if (kiri == 1 && kanan == 20) {
      xPuluhan = 17;
    }

    drawBigDigit(dmd, kanan / 10, xPuluhan, y);
    drawBigDigit(dmd, kanan % 10, 25, y);
  }
}

// =====================================
// DISPLAY AMERICANO
// Target mengikuti mode: AM16=16, AM21=21, AM24=24.
// Layout angka tetap memakai layout AM21 yang sama.
// =====================================
// 0-9  -> layout khusus 4 bit dari titik tengah
// 10-21 -> 2 digit rata ke sisi luar, titik tengah tetap center
// Campuran 1 digit + 2 digit tetap memakai posisi masing-masing.
// =====================================
void tampilAmericano() {
  if (showEfek)   return;
  if (matchPoint) return;

  // SEMUA kombinasi AM21 memakai layout custom di atas.
  // Ini penting untuk kombinasi 1 digit vs 2 digit:
  // 5-10, 10-5, 10-21, 21-10, dst.
  // Jangan kembali ke drawBigScore(), karena dot akan ikut berubah posisi.
  drawAmericanoSmallScore(scoreKiri, scoreKanan);

  drawAmericanoBar();
}

// =====================================
// MATCH POINT FLIP
// false = skor bignum, true = tulisan "GAME"
// =====================================
void handleMatchPoint() {
  if (millis() - lastFlip < FLIP_INTERVAL) return;

  lastFlip  = millis();
  flipState = !flipState;

  if (!flipState) {
    // tampil skor AM21 dengan layout MANUAL.
    // Jangan pakai drawBigScore() karena 0-21 / 21-0 akan
    // kembali ke align-center-total.
    drawAmericanoSmallScore(scoreKiri, scoreKanan);
    drawAmericanoBar();

    espNoTone(buzzer);

  } else {
    // tampil tulisan "GAME"- game selesai! americano21
    tampilGameBig();
    espTone(buzzer, 150);//4000
  }
}

// =====================================
// MODE BAD (Badminton) - seperti AM21 tapi TANPA bar service
// dan TANPA animasi "GAME"/match point. Hitungan bebas 0-99.
// Pakai bignum V2 (digit 6x12, lebih kecil dari AM21/TEN2) supaya
// skor 2 digit lawan 2 digit (99-99) tidak mepet. Dot tengah tetap
// pakai ukuran yang sama seperti bignum biasa.
// =====================================
void tampilBad() {
  if (showEfek) return;
  drawSmallScore(dmd, badPoinKiri, badPoinKanan);
}

void tambahBadKiri() {
  bunyiPlus();
  if (badPoinKiri < 99) badPoinKiri++;
  mulaiEfek("+1", 0);
}

void tambahBadKanan() {
  bunyiPlus();
  if (badPoinKanan < 99) badPoinKanan++;
  mulaiEfek("+1", 1);
}

void kurangBadKiri() {
  if (badPoinKiri > 0) {
    badPoinKiri--;
    bunyiMinus();
    mulaiEfek("-1", 0);
  }
}

void kurangBadKanan() {
  if (badPoinKanan > 0) {
    badPoinKanan--;
    bunyiMinus();
    mulaiEfek("-1", 1);
  }
}

// =====================================
// MODE PICKLE (Pickleball) - sama seperti BAD, variabel terpisah
// supaya skor tidak tercampur saat bolak-balik pindah mode.
// Sama-sama pakai bignum V2 (6x12) seperti BAD.
// =====================================
void tampilPickle() {
  if (showEfek) return;
  drawSmallScore(dmd, pklPoinKiri, pklPoinKanan);
}

void tambahPickleKiri() {
  bunyiPlus();
  if (pklPoinKiri < 99) pklPoinKiri++;
  mulaiEfek("+1", 0);
}

void tambahPickleKanan() {
  bunyiPlus();
  if (pklPoinKanan < 99) pklPoinKanan++;
  mulaiEfek("+1", 1);
}

void kurangPickleKiri() {
  if (pklPoinKiri > 0) {
    pklPoinKiri--;
    bunyiMinus();
    mulaiEfek("-1", 0);
  }
}

void kurangPickleKanan() {
  if (pklPoinKanan > 0) {
    pklPoinKanan--;
    bunyiMinus();
    mulaiEfek("-1", 1);
  }
}

// =====================================
// TEG1 / TEG2 / TEG3 TARGET SETTING
// 0=NORM, 1=TOT4, 2=TOT5, 3=TAR3, 4=TAR4, 5=TAR5
// Skor yang dibaca adalah GAME/SET besar.
// =====================================
bool cekGldTarget() {
  int totalSkor = tenisGameKiri + tenisGameKanan;

  // TOT = jumlah skor kedua pemain tepat mencapai angka target.
  if (gldTargetSetting == 1) return totalSkor == 4; // TOT4
  if (gldTargetSetting == 2) return totalSkor == 5; // TOT5

  // TAR = pemain yang lebih dulu mencapai target.
  // Jika kedua pemain sudah mencapai target, tidak dianggap pemenang pertama.
  int target = 0;
  if (gldTargetSetting == 3) target = 3;       // TAR3
  else if (gldTargetSetting == 4) target = 4;  // TAR4
  else if (gldTargetSetting == 5) target = 5;  // TAR5

  if (target > 0) {
    bool kiriDuluan  = (tenisGameKiri >= target && tenisGameKanan < target);
    bool kananDuluan = (tenisGameKanan >= target && tenisGameKiri < target);
    return kiriDuluan || kananDuluan;
  }

  // NORM: tidak ada animasi target.
  return false;
}

void tampilGldTargetScore() {
  dmd.clearScreen();

  // TARGET GLD selalu menampilkan SCORE BESAR GAME/SET.
  // Gunakan layout score besar yang sama dengan GLD2.
  drawTen2GameScore(tenisGameKiri, tenisGameKanan);
}

void mulaiGldTargetAnimation() {
  gldTargetActive = true;
  gldTargetFlipState = true;
  gldTargetLastFlip = millis();

  // GAME terlebih dahulu
  tampilGameBig();
  espTone(buzzer, 150);
}

void handleGldTarget() {
  if (!gldTargetActive) return;
  if (millis() - gldTargetLastFlip < GLD_TARGET_FLIP_INTERVAL) return;

  gldTargetLastFlip = millis();
  gldTargetFlipState = !gldTargetFlipState;

  if (gldTargetFlipState) {
    tampilGameBig();
    espTone(buzzer, 150);
  } else {
    tampilGldTargetScore();
    espNoTone(buzzer);
  }
}

void ubahGldTargetSetting() {
  // Siklus satu tombol: NORM -> TOT4 -> TOT5 -> TAR3 -> TAR4 -> TAR5 -> NORM.
  gldTargetSetting++;
  if (gldTargetSetting > 5) gldTargetSetting = 0;

  gldTargetActive = false;
  gldTargetFlipState = false;
  espNoTone(buzzer);
  bunyiSelect();

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();

  // NORM digeser 2 bit/pixel ke kiri dari posisi tengah sebelumnya.
  // Label lainnya tetap di posisi tengah.
  switch (gldTargetSetting) {
    case 0: dmd.drawString(4, 4, "NORM"); break;
    case 1: dmd.drawString(4, 4, "TOT4"); break;
    case 2: dmd.drawString(4, 4, "TOT5"); break;
    case 3: dmd.drawString(4, 4, "TAR3"); break;
    case 4: dmd.drawString(4, 4, "TAR4"); break;
    case 5: dmd.drawString(4, 4, "TAR5"); break;
  }

  delay(800);

  if (currentMode == GLD1) {
    dmd.selectFont(SystemFont5x7);
    tampilTenis();
  } else if (currentMode == GLD2) {
    tampilTen2();
  } else if (currentMode == GLD3) {
    tampilGld3();
  }
}


// =====================================
// NEXT PLAYER - 2 BARIS RUNNING TEXT
// Kontrol melalui WiFi lokal SECOR-LOCAL.
// Shortcut remote: tahan tombol D selama 3 detik.
// =====================================
const char* SECOR_AP_SSID = "SECOR-LOCAL";
const char* SECOR_AP_PASS = "12345678"; // boleh diganti, minimal 8 karakter

WebServer secorServer(80);
Preferences secorPrefs;

String nextPlayerA = "A:ANDI-RIKO";
String nextPlayerB = "B:BUDI-RUDI";
String playerRoster[10] = {"ANDI", "RIKO", "BUDI", "RUDI", "Pemain 5", "Pemain 6", "Pemain 7", "Pemain 8", "Pemain 9", "Pemain 10"};
String pendingRoster[10];
bool rosterSavePending = false;

bool nextPlayerActive = false;
int nextPlayerX = 32;
unsigned long nextPlayerLastScroll = 0;
const unsigned long NEXT_PLAYER_SCROLL_MS = 90;

// State deteksi tekan lama tombol D.
// Tekan singkat tetap menjalankan fungsi D lama.
bool dHoldTracking = false;
bool dLongHandled = false;
unsigned long dHoldStart = 0;

// Tombol C: tahan 3 detik = reset skor 00-00.
// Tekan singkat C tidak menjalankan aksi; C+D tetap dipakai untuk BACK menu.
bool cHoldTracking = false;
bool cLongHandled = false;
unsigned long cHoldStart = 0;
const unsigned long C_LONG_PRESS_MS = 3000;

// Perintah tombol virtual dari dashboard web: 0=tidak ada, 1=A, 2=B, 3=C, 4=D.
volatile int webButtonPending = 0;
// Web only: any dashboard key can wake SECOR from logo standby into MENU.
volatile bool webStartupMenuPending = false;

// Aksi dari dashboard web (reset, menu, BR, SET, stopwatch)
volatile int webActionPending = 0;
enum WebActionCode {
  WEB_NONE = 0, WEB_RESET, WEB_MENU, WEB_BR, WEB_SET,
  WEB_SW_ENTER, WEB_SW_START, WEB_SW_STOP, WEB_SW_RESET, WEB_SW_EXIT,
  WEB_EDIT
};
void prosesAksiWeb();   // isinya ada di dekat loop()
void aksiEditRemote();

// Antrean penyimpanan nama dari web; penulisan NVS dilakukan di loop utama.
volatile bool nextPlayerSavePending = false;
String nextPlayerPendingA = "";
String nextPlayerPendingB = "";

String htmlEscape(String value) {
  value.replace("&", "&amp;");
  value.replace("<", "&lt;");
  value.replace(">", "&gt;");
  value.replace("\"", "&quot;");
  value.replace("'", "&#39;");
  return value;
}

void restoreSECORDisplay() {
  if (currentMode == MENU) {
    tampilMenu();
  } else if (currentMode == GLD1 || currentMode == GLD3) {
    dmd.selectFont(SystemFont5x7);
    tampilTenis();
  } else if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {
    tampilAmericano();
  } else if (currentMode == GLD2) {
    tampilTen2();
  } else if (currentMode == ADVT) {
    dmd.selectFont(SystemFont5x7);
    tampilTen3();
  } else if (currentMode == BAD) {
    tampilBad();
  } else if (currentMode == PICKLE) {
    tampilPickle();
  }
}

void toggleNextPlayer() {
  nextPlayerActive = !nextPlayerActive;

  if (nextPlayerActive) {
    nextPlayerX = 32;
    nextPlayerLastScroll = 0;
    dmd.selectFont(SystemFont5x7);
    espTone(buzzer, 1800, 100);
  } else {
    espTone(buzzer, 900, 100);
    restoreSECORDisplay();
  }
}

// Shortcut tombol D: baca kondisi GPIO D secara langsung (aktif HIGH).
// Tombol D fisik HANYA untuk shortcut running text, tidak untuk kurang skor.
// Pengurangan skor kanan tetap bisa dari tombol B tahan lama dan tombol web.
void prosesShortcutD(bool tombolDitekan) {
  // Tombol D hanya untuk running text. Jangan ubah event decKa,
  // karena decKa adalah event B tahan lama untuk mengurangi skor kanan.

  if (tombolDitekan) {
    if (!dHoldTracking) {
      dHoldTracking = true;
      dHoldStart = millis();
      dLongHandled = false;
    }

    if (!dLongHandled && millis() - dHoldStart >= 3000) {
      toggleNextPlayer();
      dLongHandled = true;
    }
  } else if (dHoldTracking) {
    // Lepas D sebelum 2 detik: tidak melakukan aksi skor.
    dHoldTracking = false;
    dLongHandled = false;
  }
}

// Dipanggil terus dari loop. Kedua baris memakai posisi X dan kecepatan sama.
void handleNextPlayerScroll() {
  if (!nextPlayerActive) return;

  unsigned long now = millis();
  if (now - nextPlayerLastScroll >= NEXT_PLAYER_SCROLL_MS) {
    nextPlayerLastScroll = now;
    nextPlayerX--;

    int maxLen = max((int)nextPlayerA.length(), (int)nextPlayerB.length());
    int totalWidth = maxLen * 6;

    if (nextPlayerX < -totalWidth) {
      nextPlayerX = 32;
    }
  }

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();
  dmd.drawString(nextPlayerX, 0, nextPlayerA);
  dmd.drawString(nextPlayerX, 8, nextPlayerB);
}

void prosesSimpanNextPlayer() {
  // Jalankan aksi dari dashboard web (reset, menu, BR, SET, stopwatch)
  prosesAksiWeb();

  if (!nextPlayerSavePending) return;

  // Salin data antrean lalu kosongkan flag sebelum operasi flash.
  String saveA = nextPlayerPendingA;
  String saveB = nextPlayerPendingB;
  bool saveRoster = rosterSavePending;
  rosterSavePending = false;
  nextPlayerSavePending = false;

  Serial.println("[NVS] Mulai simpan nama NEXT PLAYER...");

  dmdScanPause();      // hentikan scan panel supaya tidak bentrok dengan tulis flash

  size_t savedA = secorPrefs.putString("lineA", saveA);
  size_t savedB = secorPrefs.putString("lineB", saveB);
  if (saveRoster) {
    for (int i = 0; i < 10; i++) {
      playerRoster[i] = pendingRoster[i];
      secorPrefs.putString((String("p") + String(i)).c_str(), playerRoster[i]);
    }
  }

  dmdScanResume();     // nyalakan lagi scan panel

  Serial.printf("[NVS] hasil TEAM A=%u, TEAM B=%u\n", (unsigned)savedA, (unsigned)savedB);
  if (savedA == 0 || savedB == 0) {
    Serial.println("[NVS] GAGAL menyimpan nama.");
    return;
  }

  nextPlayerA = saveA;
  nextPlayerB = saveB;
  Serial.println("[NVS] BERHASIL menyimpan nama:");
  Serial.println(nextPlayerA);
  Serial.println(nextPlayerB);
}

// =====================================
// SECOR LIVE SCORE API - READ ONLY
// Tidak mengubah logika skor atau kontrol yang sudah ada.
// =====================================
String secorJsonEscape(const String &input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); i++) {
    char c = input[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if ((uint8_t)c >= 0x20) out += c;
  }
  return out;
}

String getSECORModeName() {
  switch (currentMode) {
    case MENU:   return "MENU";
    case GLD1:   return "GLD1";
    case GLD2:   return "GLD2";
    case GLD3:   return "GLD3";
    case ADVT:   return "ADVT";
    case AM16:   return "AM16";
    case AM21:   return "AM21";
    case AM24:   return "AM24";
    case BAD:    return "BADMINTON";
    case PICKLE: return "PICKLEBALL";
    default:     return "UNKNOWN";
  }
}

String getSECORScoreJSON() {
  int kiri = 0, kanan = 0;
  int gameKiri = 0, gameKanan = 0;
  String detail = "";

  if (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3) {
    kiri = nilaiPointTenis(tenisPointKiri);
    kanan = nilaiPointTenis(tenisPointKanan);
    gameKiri = tenisGameKiri;
    gameKanan = tenisGameKanan;
    if (currentMode == GLD3 && !gld3ShowPoint) {
      kiri = tenisGameKiri;
      kanan = tenisGameKanan;
      detail = "GAME";
    } else {
      detail = "POINT";
    }
  } else if (currentMode == ADVT) {
    kiri = nilaiPointTenis(ten3PointKiri);
    kanan = nilaiPointTenis(ten3PointKanan);
    gameKiri = ten3GameKiri;
    gameKanan = ten3GameKanan;
    if (ten3Adv == 1) detail = "ADVANTAGE TEAM A";
    else if (ten3Adv == 2) detail = "ADVANTAGE TEAM B";
    else detail = "DEUCE / NORMAL";
  } else if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {
    kiri = scoreKiri;
    kanan = scoreKanan;
    detail = "TARGET " + String(americanoTarget);
  } else if (currentMode == BAD) {
    kiri = badPoinKiri;
    kanan = badPoinKanan;
    detail = "BADMINTON";
  } else if (currentMode == PICKLE) {
    kiri = pklPoinKiri;
    kanan = pklPoinKanan;
    detail = "PICKLEBALL";
  } else {
    detail = diLogoAwal ? "STANDBY" : "PILIH MODE";
  }

  String json;
  json.reserve(256);
  json = "{";
  json += "\"mode\":\"" + getSECORModeName() + "\",";
  json += "\"left\":" + String(kiri) + ",";
  json += "\"right\":" + String(kanan) + ",";
  json += "\"gameLeft\":" + String(gameKiri) + ",";
  json += "\"gameRight\":" + String(gameKanan) + ",";
  json += "\"detail\":\"" + secorJsonEscape(detail) + "\",";
  json += "\"teamA\":\"" + secorJsonEscape(nextPlayerA) + "\",";
  json += "\"teamB\":\"" + secorJsonEscape(nextPlayerB) + "\",";
  json += "\"menu\":" + String(currentMode == MENU ? "true" : "false");
  json += "}";
  return json;
}

void setupSECORWeb() {
  // Aktifkan access point sedini mungkin dan pastikan IP tetap.
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  delay(100);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1),
                    IPAddress(192, 168, 4, 1),
                    IPAddress(255, 255, 255, 0));
  bool apOK = WiFi.softAP(SECOR_AP_SSID, SECOR_AP_PASS, 1, false, 4);
  delay(300);
  Serial.println();
  Serial.println("===== SECOR LOCAL WIFI =====");
  Serial.print("AP status: "); Serial.println(apOK ? "BERHASIL" : "GAGAL");
  Serial.print("SSID: "); Serial.println(SECOR_AP_SSID);
  Serial.print("IP: "); Serial.println(WiFi.softAPIP());

  secorPrefs.begin("secor-next", false);
  nextPlayerA = secorPrefs.getString("lineA", nextPlayerA);
  nextPlayerB = secorPrefs.getString("lineB", nextPlayerB);
  nextPlayerA.toUpperCase();
  nextPlayerB.toUpperCase();
  for (int i = 0; i < 10; i++) {
    playerRoster[i] = secorPrefs.getString((String("p") + String(i)).c_str(), playerRoster[i]);
    playerRoster[i].toUpperCase();
  }

  secorServer.on("/", HTTP_GET, []() {
    String page = R"rawliteral(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SECOR</title>
<style>
body{font-family:Arial;background:#101820;color:white;text-align:center;padding:14px}
.card{max-width:420px;margin:auto;background:#1b2833;padding:18px;border-radius:16px}
h2{margin:4px 0 8px}
h3{margin:18px 0 8px;font-size:13px;color:#9fb3c0;letter-spacing:1px;border-top:1px solid #2c3e4c;padding-top:12px}
input{box-sizing:border-box;width:100%;padding:14px;margin:8px 0;border:0;border-radius:9px;font-size:16px}
button{padding:14px;border:0;border-radius:9px;font-size:16px;font-weight:bold;color:white;background:#34495e;border:2px solid #6c8496}
button:active{background:#16a085;transform:scale(.97)}
.g2{display:grid;grid-template-columns:repeat(2,1fr);gap:10px}
.g3{display:grid;grid-template-columns:repeat(3,1fr);gap:8px}
.big button{min-height:60px;font-size:22px}
.red{background:#b03a2e!important;border-color:#e57368!important}
.blue{background:#2874a6!important;border-color:#5dade2!important}
.green{background:#1e8449!important;border-color:#58d68d!important}
.save{background:#16a085;width:100%;margin-top:6px}
.wide{grid-column:span 2}
small{color:#b8c5ce}
.liveScore{background:#07131c;border:1px solid #16a085;border-radius:14px;padding:15px;margin:15px 0}
.liveHeader{display:flex;justify-content:space-between;font-size:13px;font-weight:bold;color:#58d68d}
.teamNames,.scoreNumbers{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.teamNames{margin-top:18px;color:#b8c5ce;font-size:12px;overflow-wrap:anywhere}
.scoreNumbers{grid-template-columns:1fr auto 1fr;align-items:center;margin:5px 0}
.scoreNumbers .liveNum{font-size:clamp(48px,15vw,76px);font-weight:900;color:white;min-width:0}
.scoreDash{font-size:35px;color:#16a085}
#liveDetail{color:#58d68d;font-size:13px}
#liveConnection{display:block;margin:8px}
.liveLink{display:block;margin-top:12px;padding:12px;background:#2874a6;color:white;border-radius:8px;text-decoration:none;font-weight:bold}
</style></head><body><div class="card">
<h2>SECOR</h2>

<div class="liveScore">
  <div class="liveHeader"><span id="liveMode">MENUNGGU DATA</span><span>● LIVE</span></div>
  <div class="teamNames"><div id="liveTeamA">TEAM A</div><div id="liveTeamB">TEAM B</div></div>
  <div class="scoreNumbers"><div class="liveNum" id="liveLeft">0</div><div class="scoreDash">:</div><div class="liveNum" id="liveRight">0</div></div>
  <div id="liveDetail">SCORE REAL-TIME</div>
  <small id="liveConnection">Menghubungkan...</small>
  <a href="/live" class="liveLink">BUKA TAMPILAN SKOR BESAR</a>
</div>

<div class="g2 big">
<button class="green" onclick="pressKey('A')">A +</button>
<button class="green" onclick="pressKey('B')">B +</button>
<button class="red" onclick="pressKey('C')">A −</button>
<button class="red" onclick="pressKey('D')">B −</button>
<button class="blue wide" onclick="pressKey('ENTER')">ENTER / PILIH</button>
</div>
<p><small>A + tambah skor A, A − kurangi skor A. B + tambah skor B, B − kurangi skor B. ENTER untuk memilih menu.</small></p>

<h3>KONTROL</h3>
<div class="g2">
<button class="red" onclick="resetScore()">RESET SKOR<br><small>A + B</small></button>
<button class="blue" onclick="sendCmd('menu')">BACK MENU<br><small>C + D</small></button>
<button onclick="sendCmd('br')">BR<br><small>ganti kecerahan</small></button>
<button onclick="sendCmd('set')">SET<br><small>TAR3 → TOT4 → NORM</small></button>
<button class="blue wide" onclick="sendCmd('edit')">EDIT / OK<br><small>Khusus mode tenis: tekan sekali EDIT, tekan lagi OK</small></button>
</div>

<h3>STOPWATCH (B + D)</h3>
<div class="g3">
<button class="blue" onclick="sendCmd('swin')">MASUK</button>
<button class="green" onclick="sendCmd('swstart')">START</button>
<button class="red" onclick="sendCmd('swstop')">STOP</button>
<button onclick="sendCmd('swreset')">RESET</button>
<button class="wide" onclick="sendCmd('swout')">KELUAR</button>
</div>

<p id="cmdStatus"><small>Siap.</small></p>

<h3>DAFTAR PEMAIN (10 KOTAK)</h3>
<form id="nameForm">
<div class="g2">
<input id="p0" maxlength="18" value="%P0%" placeholder="Pemain 1">
<input id="p1" maxlength="18" value="%P1%" placeholder="Pemain 2">
<input id="p2" maxlength="18" value="%P2%" placeholder="Pemain 3">
<input id="p3" maxlength="18" value="%P3%" placeholder="Pemain 4">
<input id="p4" maxlength="18" value="%P4%" placeholder="Pemain 5">
<input id="p5" maxlength="18" value="%P5%" placeholder="Pemain 6">
<input id="p6" maxlength="18" value="%P6%" placeholder="Pemain 7">
<input id="p7" maxlength="18" value="%P7%" placeholder="Pemain 8">
<input id="p8" maxlength="18" value="%P8%" placeholder="Pemain 9">
<input id="p9" maxlength="18" value="%P9%" placeholder="Pemain 10">
</div>
<h3>PILIH PASANGAN TIM</h3>
<label>TEAM A</label><div class="g2"><select id="a1"></select><select id="a2"></select></div>
<label>TEAM B</label><div class="g2"><select id="b1"></select><select id="b2"></select></div>
<div id="teamPreview" style="padding:12px;margin-top:10px;background:#101820;border-radius:9px;font-weight:bold">A:ANDI-RIKO<br>B:BUDI-RUDI</div>
<button class="save" type="submit">SIMPAN PEMAIN & TIM</button>
</form>
<p id="saveStatus"><small>Isi daftar 10 pemain, lalu pilih 4 nama berbeda untuk kedua tim. Nama pemain tidak boleh dipakai dua kali.</small></p>
<div class="g2">
<button class="blue" onclick="location.href='/start'">TAMPILKAN</button>
<button class="red" onclick="location.href='/stop'">KEMBALI SKOR</button>
</div>
<p><small>Remote fisik: tahan D 3 detik = running text.</small></p>
<p><small>WiFi: SECOR-LOCAL | 192.168.4.1</small></p>

<script>
function show(t){document.getElementById('cmdStatus').innerHTML='<small>'+t+'</small>';}
function pressKey(k){
  fetch('/button?key='+k,{method:'POST'}).then(r=>r.text()).then(show).catch(()=>show('Gagal kirim tombol'));
}
function sendCmd(c){
  fetch('/action?cmd='+c,{method:'POST'}).then(r=>r.text()).then(show).catch(()=>show('Gagal kirim perintah'));
}
function resetScore(){ if(confirm('Reset skor ke 0?')) sendCmd('reset'); }
function rosterValues(){ return Array.from({length:10},(_,i)=>document.getElementById('p'+i).value.trim() || ('PEMAIN '+(i+1))); }
function refreshRoster(){
  const names=rosterValues();
  ['a1','a2','b1','b2'].forEach((id,idx)=>{
    const el=document.getElementById(id), old=el.dataset.ready ? el.value : String(idx);
    el.innerHTML='';
    names.forEach((n,i)=>{const o=document.createElement('option');o.value=i;o.textContent=(i+1)+'. '+n;el.appendChild(o);});
    el.value=old; el.dataset.ready='1';
  });
  updateTeamPreview();
}
function getSelectedPlayerNames(){
 const n=rosterValues();
 return ['a1','a2','b1','b2'].map(id => n[+document.getElementById(id).value] || '');
}
function validateFourPlayers(showMessage){
 const names=getSelectedPlayerNames();
 const normalized=names.map(v=>v.trim().toUpperCase());
 const valid=normalized.every(v=>v.length>0) && new Set(normalized).size===4;
 const status=document.getElementById('saveStatus');
 if(!valid && showMessage){
   status.innerHTML='<small style="color:#ff8b80">Pemain tidak boleh sama. Pilih 4 nama yang berbeda untuk Team A dan Team B.</small>';
 }
 return valid;
}
function updateTeamPreview(){
 const n=rosterValues();
 const ids=['a1','a2','b1','b2'];
 const vals=ids.map(id=>n[+document.getElementById(id).value]||'');
 document.getElementById('teamPreview').innerHTML='A:'+vals[0]+'-'+vals[1]+'<br>B:'+vals[2]+'-'+vals[3];
 validateFourPlayers(false);
}
document.querySelectorAll('#nameForm input').forEach(el=>el.addEventListener('input',function(){
  const start=this.selectionStart, end=this.selectionEnd;
  this.value=this.value.toUpperCase();
  if(start!==null && end!==null) this.setSelectionRange(start,end);
  refreshRoster();
}));
['a1','a2','b1','b2'].forEach(id=>document.getElementById(id).addEventListener('change',updateTeamPreview));
refreshRoster();
document.getElementById('nameForm').addEventListener('submit',function(e){
  e.preventDefault();
  const n=rosterValues();
  const a='A:'+n[+document.getElementById('a1').value]+'-'+n[+document.getElementById('a2').value];
  const b='B:'+n[+document.getElementById('b1').value]+'-'+n[+document.getElementById('b2').value];
  const status=document.getElementById('saveStatus');
  if(!validateFourPlayers(true)) return;
  const params=new URLSearchParams({a:a,b:b,roster:n.join('|'),
    a1:document.getElementById('a1').value,a2:document.getElementById('a2').value,
    b1:document.getElementById('b1').value,b2:document.getElementById('b2').value});
  status.innerHTML='<small>Menyimpan...</small>';
  fetch('/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:params.toString()})
    .then(async r=>{const t=await r.text();if(!r.ok)throw new Error(t);return t;})
    .then(t=>{status.innerHTML='<small>'+t+'</small>';})
    .catch(err=>{status.innerHTML='<small>Gagal menyimpan: '+err.message+'</small>';});
});

async function updateLiveScore(){
  try{
    const response = await fetch('/score?t=' + Date.now(), {cache:'no-store'});
    if(!response.ok) throw new Error('HTTP error');
    const s = await response.json();
    document.getElementById('liveMode').textContent = s.mode;
    document.getElementById('liveLeft').textContent = s.left;
    document.getElementById('liveRight').textContent = s.right;
    document.getElementById('liveDetail').textContent =
      s.detail + ' | GAME ' + s.gameLeft + ' - ' + s.gameRight;
    document.getElementById('liveTeamA').textContent = s.teamA || 'TEAM A';
    document.getElementById('liveTeamB').textContent = s.teamB || 'TEAM B';
    document.getElementById('liveConnection').textContent = 'TERHUBUNG • UPDATE REAL-TIME';
  }catch(e){
    document.getElementById('liveConnection').textContent = 'KONEKSI TERPUTUS';
  }
}
updateLiveScore();
setInterval(updateLiveScore, 250);
</script>
</div></body></html>
)rawliteral";

    page.replace("%LINEA%", htmlEscape(nextPlayerA));
    page.replace("%LINEB%", htmlEscape(nextPlayerB));
    for (int i = 0; i < 10; i++) page.replace(String("%P") + String(i) + "%", htmlEscape(playerRoster[i]));
    secorServer.send(200, "text/html; charset=utf-8", page);
  });

  // =====================================
  // LIVE SCORE API - dibaca oleh dashboard dan halaman /live
  // =====================================
  secorServer.on("/score", HTTP_GET, []() {
    secorServer.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
    secorServer.sendHeader("Pragma", "no-cache");
    secorServer.send(200, "application/json; charset=utf-8", getSECORScoreJSON());
  });

  // =====================================
  // HALAMAN SKOR BESAR /live
  // =====================================
  secorServer.on("/live", HTTP_GET, []() {
    String page = R"rawliteral(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SECOR LIVE SCORE</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#08121b;color:white;font-family:Arial;text-align:center}
.header{padding:18px;background:#142635}
.header h2{margin:0;font-size:clamp(18px,4vw,30px)}
.status{color:#58d68d;font-size:13px;margin-top:8px}
.mode{margin:25px 0 10px;color:#58d68d;font-weight:bold;letter-spacing:2px}
.teams{display:grid;grid-template-columns:1fr 1fr;gap:10px;padding:10px}
.teams div{color:#b8c5ce;font-size:clamp(12px,3vw,20px);font-weight:bold;overflow-wrap:anywhere}
.score{display:grid;grid-template-columns:1fr auto 1fr;align-items:center;padding:10px}
.number{font-size:clamp(90px,25vw,220px);font-weight:900;line-height:1.1;overflow:hidden}
.separator{font-size:clamp(35px,8vw,80px);color:#16a085}
.detail{color:#58d68d;font-size:clamp(14px,3vw,24px);margin:15px}
.connection{color:#9fb3c0;font-size:12px}
.back{display:inline-block;margin:25px;padding:12px 25px;background:#2874a6;color:white;text-decoration:none;border-radius:8px}
</style></head><body>
<div class="header"><h2>SECOR DIGITAL SCOREBOARD</h2><div class="status">● LIVE SCORE</div></div>
<div class="mode" id="mode">CONNECTING...</div>
<div class="teams"><div id="teamA">TEAM A</div><div id="teamB">TEAM B</div></div>
<div class="score"><div class="number" id="left">0</div><div class="separator">:</div><div class="number" id="right">0</div></div>
<div class="detail" id="detail">MENUNGGU SKOR</div>
<div class="connection" id="connection">Menghubungkan ESP32...</div>
<a class="back" href="/">KEMBALI DASHBOARD</a>
<script>
async function refreshScore(){
  try{
    const r=await fetch('/score?t='+Date.now(),{cache:'no-store'});
    if(!r.ok) throw new Error('HTTP error');
    const s=await r.json();
    document.getElementById('mode').textContent=s.mode;
    document.getElementById('left').textContent=s.left;
    document.getElementById('right').textContent=s.right;
    document.getElementById('teamA').textContent=s.teamA||'TEAM A';
    document.getElementById('teamB').textContent=s.teamB||'TEAM B';
    document.getElementById('detail').textContent=s.detail+' | GAME '+s.gameLeft+' - '+s.gameRight;
    document.getElementById('connection').textContent='CONNECTED • REAL-TIME';
  }catch(e){document.getElementById('connection').textContent='KONEKSI TERPUTUS';}
}
refreshScore();
setInterval(refreshScore,250);
</script></body></html>
)rawliteral";
    secorServer.send(200, "text/html; charset=utf-8", page);
  });

  // Tombol virtual A/B/C/D mengirim satu event ke logika tombol utama.
  secorServer.on("/button", HTTP_POST, []() {
    if (!secorServer.hasArg("key")) {
      secorServer.send(400, "text/plain", "Tombol tidak ditemukan");
      return;
    }
    String key = secorServer.arg("key");
    key.toUpperCase();
    // Saat startup, tombol web apa pun langsung membuka menu awal.
    // Tidak mengubah perilaku tombol remote fisik.
    if (diLogoAwal) webStartupMenuPending = true;
    if      (key == "A") webButtonPending = 1;
    else if (key == "B") webButtonPending = 2;
    else if (key == "C") webButtonPending = 3;
    else if (key == "D") webButtonPending = 4;
    else if (key == "ENTER") webButtonPending = 5;
    else {
      secorServer.send(400, "text/plain", "Tombol tidak valid");
      return;
    }
    secorServer.send(200, "text/plain", "Tombol " + key + " dikirim");
  });

  // Aksi: reset, menu, BR, SET, stopwatch. Hanya menaruh ke antrean;
  // dijalankan dari loop() lewat prosesAksiWeb().
  secorServer.on("/action", HTTP_POST, []() {
    if (!secorServer.hasArg("cmd")) {
      secorServer.send(400, "text/plain", "Perintah kosong");
      return;
    }
    String c = secorServer.arg("cmd");
    c.toLowerCase();

    int a = WEB_NONE;
    if      (c == "reset")   a = WEB_RESET;
    else if (c == "menu")    a = WEB_MENU;
    else if (c == "br")      a = WEB_BR;
    else if (c == "set")     a = WEB_SET;
    else if (c == "edit")    a = WEB_EDIT;
    else if (c == "swin")    a = WEB_SW_ENTER;
    else if (c == "swstart") a = WEB_SW_START;
    else if (c == "swstop")  a = WEB_SW_STOP;
    else if (c == "swreset") a = WEB_SW_RESET;
    else if (c == "swout")   a = WEB_SW_EXIT;

    if (a == WEB_NONE) {
      secorServer.send(400, "text/plain", "Perintah tidak dikenal");
      return;
    }
    webActionPending = a;
    secorServer.send(200, "text/plain", "OK: " + c);
  });

  secorServer.on("/save", HTTP_POST, []() {
    String newA = secorServer.hasArg("a") ? secorServer.arg("a") : nextPlayerA;
    String newB = secorServer.hasArg("b") ? secorServer.arg("b") : nextPlayerB;

    newA.trim();
    newB.trim();
    newA.toUpperCase();
    newB.toUpperCase();
    if (newA.length() > 80) newA = newA.substring(0, 80);
    if (newB.length() > 80) newB = newB.substring(0, 80);

    // Siapkan roster sementara terlebih dahulu untuk validasi empat pemain.
    String candidateRoster[10];
    for (int i = 0; i < 10; i++) candidateRoster[i] = playerRoster[i];
    bool hasRoster = secorServer.hasArg("roster");
    if (hasRoster) {
      String raw = secorServer.arg("roster");
      int pos = 0;
      for (int i = 0; i < 10; i++) {
        int sep = raw.indexOf('|', pos);
        String item = (sep >= 0) ? raw.substring(pos, sep) : raw.substring(pos);
        item.trim(); item.toUpperCase();
        if (item.length() > 18) item = item.substring(0,18);
        candidateRoster[i] = item.length() ? item : (String("PEMAIN ") + String(i+1));
        pos = (sep >= 0) ? sep + 1 : raw.length();
      }
    }

    // Validasi di ESP32 juga: empat slot harus menunjuk nama yang berbeda.
    const char* keys[4] = {"a1", "a2", "b1", "b2"};
    int selected[4];
    for (int i = 0; i < 4; i++) {
      if (!secorServer.hasArg(keys[i])) {
        secorServer.send(400, "text/plain; charset=utf-8", "Pilih empat pemain terlebih dahulu.");
        return;
      }
      selected[i] = secorServer.arg(keys[i]).toInt();
      if (selected[i] < 0 || selected[i] >= 10) {
        secorServer.send(400, "text/plain; charset=utf-8", "Pilihan pemain tidak valid.");
        return;
      }
    }
    for (int i = 0; i < 4; i++) {
      for (int j = i + 1; j < 4; j++) {
        if (candidateRoster[selected[i]].equalsIgnoreCase(candidateRoster[selected[j]])) {
          secorServer.send(400, "text/plain; charset=utf-8", "Nama pemain tidak boleh sama di empat slot Team A dan Team B.");
          return;
        }
      }
    }

    newA = String("A:") + candidateRoster[selected[0]] + "-" + candidateRoster[selected[1]];
    newB = String("B:") + candidateRoster[selected[2]] + "-" + candidateRoster[selected[3]];

    // Callback HTTP hanya menaruh data ke antrean; NVS ditulis dari loop().
    nextPlayerPendingA = newA;
    nextPlayerPendingB = newB;
    if (hasRoster) {
      for (int i = 0; i < 10; i++) pendingRoster[i] = candidateRoster[i];
      rosterSavePending = true;
    }
    nextPlayerSavePending = true;

    Serial.println("[WEB] Permintaan simpan diterima, menunggu proses loop.");
    secorServer.send(202, "text/plain; charset=utf-8",
                     "Nama diterima. ESP32 sedang menyimpan; tunggu 1-2 detik lalu periksa hasilnya.");
  });

  secorServer.on("/start", HTTP_GET, []() {
    if (!nextPlayerActive) toggleNextPlayer();
    secorServer.sendHeader("Location", "/");
    secorServer.send(303, "text/plain", "NEXT PLAYER");
  });

  secorServer.on("/stop", HTTP_GET, []() {
    if (nextPlayerActive) toggleNextPlayer();
    secorServer.sendHeader("Location", "/");
    secorServer.send(303, "text/plain", "Kembali ke skor");
  });

  secorServer.begin();

  Serial.println("Dashboard: http://192.168.4.1");
}

// =====================================
// SETUP
// =====================================
void setup() {
  Serial.begin(115200);

  // WiFi dinyalakan paling awal agar SSID langsung muncul saat ESP32 boot.
  setupSECORWeb();

  // Modul remote 4 channel ACTIVE HIGH: ditekan = 3,3V, idle = 0V.
  // Gunakan INPUT_PULLDOWN agar pin tetap LOW saat output receiver idle.
#if TOMBOL_AKTIF_LOW
  pinMode(tambahKiri,  INPUT_PULLUP);
  pinMode(tambahKanan, INPUT_PULLUP);
  pinMode(kurangKiri,  INPUT_PULLUP);
  pinMode(kurangKanan, INPUT_PULLUP);
#else
  pinMode(tambahKiri,  INPUT_PULLDOWN);
  pinMode(tambahKanan, INPUT_PULLDOWN);
  pinMode(kurangKiri,  INPUT_PULLDOWN);
  pinMode(kurangKanan, INPUT_PULLDOWN);
#endif
  pinMode(buzzer, OUTPUT);

  dmd.setBrightness(3);
  dmd.selectFont(SystemFont5x7);
  dmd.begin();

  // Indikator baterai tampil lebih dulu, lalu logo SECOR.
  // Logo tetap menyala (stuck) sampai tombol remote ditekan.
  tampilLogoAwal();

  // Dashboard WiFi sudah aktif sejak awal setup.
}
// =============================
//set brightness
// ============================
// =====================================
// GANTI BRIGHTNESS (level hardware 3-5-10-20-35, tampilan persen 10-14-29-57-100)
// =====================================
void ubahBrightness() {
  brightnessIndex++;
  if (brightnessIndex > 4) brightnessIndex = 0;

  int level = brightnessLevels[brightnessIndex];
  dmd.setBrightness(level);
  bunyiSelect();

  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();
  // Persentase tampilan khusus: level 3 ditampilkan 10%, level 35 = 100%.
  const int persenLevel[5] = {10, 25, 50, 75, 100};
  int persen = persenLevel[brightnessIndex];
  String txt = "BR" + String(persen) ;//String txt = "BR" + String(persen) + "%";
  int pos = (32 - txt.length() * 6) / 2;
  dmd.drawString(pos, 4, txt);
  delay(800);

  // balik ke tampilan mode yang sedang aktif
  if (currentMode == MENU) {
    tampilMenu();
  } else if (currentMode == GLD1 || currentMode == GLD3) {
    dmd.selectFont(SystemFont5x7);
    tampilTenis();
  } else if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {
    tampilAmericano();
  } else if (currentMode == GLD2) {
    tampilTen2();
  } else if (currentMode == ADVT) {
    dmd.selectFont(SystemFont5x7);
    tampilTen3();
  } else if (currentMode == BAD) {
    tampilBad();
  } else if (currentMode == PICKLE) {
    tampilPickle();
  }
}



// =====================================
// LOOP
// =====================================

// =====================================
// STOPWATCH GLOBAL - B + D
// B + D bersamaan = masuk stopwatch dari semua mode
// A = START / RESUME
// B = STOP
// C = RESET
// =====================================
bool stopwatchBDActive = false;
bool stopwatchBDRunning = false;
unsigned long stopwatchBDStartMillis = 0;
unsigned long stopwatchBDElapsed = 0;

bool stopwatchBDComboLatched = false;
bool stopwatchBLast = LOW;
bool stopwatchDLast = LOW;
bool stopwatchALast = LOW;
bool stopwatchCLast = LOW;

// =====================================
// STOPWATCH DISPLAY - UPDATE MINIMAL
// Tidak clear seluruh panel.
// Hanya menggambar digit yang berubah.
// =====================================
void drawStopwatchDigit(int digit, int x) {
  // Bersihkan hanya kotak digit 6x12, bukan seluruh panel.
  dmd.drawFilledBox(x, 2, x + 5, 13, GRAPHICS_OFF);
  drawSmallDigit(dmd, digit, x, 2);
}

void tampilStopwatchBD() {
  unsigned long totalDetik = stopwatchBDElapsed / 1000UL;
  unsigned int menit = (totalDetik / 60UL) % 100;
  byte detik = totalDetik % 60;

  // Posisi tetap:
  // menit : X=1,8
  // titik : X=15,16
  // detik : X=18,25
  //
  // Digambar tanpa clearScreen() supaya tidak menyebabkan
  // kedipan seluruh panel.
  drawStopwatchDigit((menit / 10) % 10, 1);
  drawStopwatchDigit(menit % 10, 8);

  dmd.setPixel(15, 5, GRAPHICS_ON);
  dmd.setPixel(16, 5, GRAPHICS_ON);
  dmd.setPixel(15, 9, GRAPHICS_ON);
  dmd.setPixel(16, 9, GRAPHICS_ON);

  drawStopwatchDigit((detik / 10) % 10, 18);
  drawStopwatchDigit(detik % 10, 25);
}

void startStopwatchBD() {
  if (!stopwatchBDRunning) {
    stopwatchBDStartMillis = millis() - stopwatchBDElapsed;
    stopwatchBDRunning = true;
  }
  tampilStopwatchBD();
}

void stopStopwatchBD() {
  if (stopwatchBDRunning) {
    stopwatchBDElapsed = millis() - stopwatchBDStartMillis;
    stopwatchBDRunning = false;
  }
  tampilStopwatchBD();
}

void resetStopwatchBD() {
  stopwatchBDRunning = false;
  stopwatchBDElapsed = 0;
  tampilStopwatchBD();
}

void keluarStopwatchBD() {
  stopwatchBDRunning = false;
  stopwatchBDActive  = false;
  stopwatchBDElapsed = 0;

  espNoTone(buzzer);

  // Kembali ke tampilan mode yang sedang dipakai
  // (MENU/GLD1/GLD2/ADVT/AM/BAD/PICK).
  dmd.clearScreen();
  restoreSECORDisplay();
}

// B+D = masuk stopwatch
// D saja = keluar stopwatch
// A = START/RESUME
// B = STOP
// C = RESET
void cekStopwatchBD() {
  bool a = (bacaTombol(tambahKiri) == HIGH);
  bool b = (bacaTombol(tambahKanan) == HIGH);
  bool c = (bacaTombol(kurangKiri) == HIGH);
  bool d = (bacaTombol(kurangKanan) == HIGH);

  // =================================================
  // SAAT BELUM DI DALAM STOPWATCH
  // B + D bersamaan = masuk stopwatch
  // =================================================
  if (!stopwatchBDActive) {
    if (b && d && !stopwatchBDComboLatched) {
      stopwatchBDComboLatched = true;

      stopwatchBDActive = true;
      stopwatchBDRunning = false;
      stopwatchBDElapsed = 0;
      stopwatchBDStartMillis = millis();

      dmd.clearScreen();
      dmd.selectFont(SystemFont5x7);
      dmd.drawString(5, 4, "STOP");
      espTone(buzzer, 1500, 100);
      delay(500);
      dmd.clearScreen();
      tampilStopwatchBD();
    }

    if (!(b && d)) {
      stopwatchBDComboLatched = false;
    }

    stopwatchBLast = b;
    stopwatchDLast = d;
    stopwatchALast = a;
    stopwatchCLast = c;
    return;
  }

  // =================================================
  // SAAT SUDAH DI DALAM STOPWATCH
  // D SAJA = KELUAR
  // B+D tidak dianggap sebagai keluar
  // =================================================
  if (d && !b && !stopwatchDLast) {
    keluarStopwatchBD();
    stopwatchDLast = d;
    stopwatchBLast = b;
    stopwatchALast = a;
    stopwatchCLast = c;
    return;
  }

  // A = START / RESUME
  if (a && !stopwatchALast) {
    startStopwatchBD();
  }

  // B = STOP
  if (b && !stopwatchBLast) {
    stopStopwatchBD();
  }

  // C = RESET
  if (c && !stopwatchCLast) {
    resetStopwatchBD();
  }

  stopwatchBLast = b;
  stopwatchDLast = d;
  stopwatchALast = a;
  stopwatchCLast = c;

  if (stopwatchBDRunning) {
    stopwatchBDElapsed = millis() - stopwatchBDStartMillis;

    // Update tampilan hanya ketika nilai detik berubah.
    // Tidak ada clearScreen() selama stopwatch berjalan.
    static unsigned long lastDisplayedSecond = 0xFFFFFFFFUL;
    unsigned long currentSecond = stopwatchBDElapsed / 1000UL;

    if (currentSecond != lastDisplayedSecond) {
      lastDisplayedSecond = currentSecond;
      tampilStopwatchBD();
    }
  }
}
//xxxxxxxxxxxxxxxxxxxxxx
void prosesAksiWeb() {
  // Saat stopwatch aktif, tombol virtual A/B/C/D dipakai seperti remote fisik:
  // A = START, B = STOP, C = RESET waktu, D = KELUAR.
  // Sekaligus mencegah tombol "tertahan" lalu menambah skor setelah keluar.
  if (stopwatchBDActive && webButtonPending != 0) {
    int k = webButtonPending;
    webButtonPending = 0;
    if      (k == 1) startStopwatchBD();
    else if (k == 2) stopStopwatchBD();
    else if (k == 3) resetStopwatchBD();
    else if (k == 4) keluarStopwatchBD();
  }

  int a = webActionPending;
  if (a == WEB_NONE) return;
  webActionPending = WEB_NONE;

  switch (a) {

    // ---------- RESET SKOR (setara A + B) ----------
    case WEB_RESET:
      if (currentMode != MENU && !diLogoAwal && !stopwatchBDActive) {
        modeEditLine2 = false;
        resetUniversal();
        lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      }
      break;

    // ---------- BACK MENU ----------
    case WEB_MENU:
      nextPlayerActive   = false;
      modeEditLine2      = false;
      gldTargetActive    = false;
      gldTargetFlipState = false;
      showEfek           = false;
      matchPoint         = false;
      flipState          = false;
      ten2PointPreview   = false;
      diLogoAwal         = false;
      stopwatchBDRunning = false;
      stopwatchBDActive  = false;
      stopwatchBDElapsed = 0;
      espNoTone(buzzer);

      currentMode = MENU;
      menuIndex   = 0;
      dmd.selectFont(SystemFont5x7);
      dmd.clearScreen();
      tampilMenu();
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      break;

    // ---------- EDIT / OK (khusus mode tenis GLD1, GLD2, GLD3) ----------
    case WEB_EDIT:
      if (!stopwatchBDActive && !diLogoAwal) {
        aksiEditRemote(); // tekan pertama EDIT, tekan kedua OK
      } else {
        espTone(buzzer, 700, 100);
      }
      break;

    // ---------- BR: ganti kecerahan (next sendiri, setara B + C) ----------
    case WEB_BR:
      ubahBrightness();
      if (stopwatchBDActive) {
        dmd.clearScreen();
        tampilStopwatchBD();
      }
      break;

    // ---------- SET: NORM -> TOT4 -> TOT5 -> TAR3 -> TAR4 -> TAR5 ----------
    // Hanya jalan di GLD1 dan GLD2, sama seperti kombo di remote.
    case WEB_SET:
      if (!stopwatchBDActive && (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3)) {
        ubahGldTargetSetting();
      }
      break;

    // ---------- STOPWATCH ----------
    case WEB_SW_ENTER:
      if (!stopwatchBDActive) {
        stopwatchBDActive      = true;
        stopwatchBDRunning     = false;
        stopwatchBDElapsed     = 0;
        stopwatchBDStartMillis = millis();
      }
      dmd.clearScreen();
      tampilStopwatchBD();
      break;

    case WEB_SW_START:
      if (!stopwatchBDActive) {
        stopwatchBDActive  = true;
        stopwatchBDElapsed = 0;
        dmd.clearScreen();
      }
      startStopwatchBD();
      break;

    case WEB_SW_STOP:
      if (stopwatchBDActive) stopStopwatchBD();
      break;

    case WEB_SW_RESET:
      if (stopwatchBDActive) resetStopwatchBD();
      break;

    case WEB_SW_EXIT:
      if (stopwatchBDActive) keluarStopwatchBD();
      break;
  }
}
// =====================================
// KOMBINASI REMOTE SECOR - PRIORITAS UTAMA
// A+B = SCORE / SET TARGET TEG1-TEG2-TEG3
// B+C = BRIGHTNESS
// A+D = EDIT (mode tenis)
// C+D = BACK ke layar startup: baterai -> logo SECOR menunggu tombol
// B+D = STOPWATCH (ditangani cekStopwatchBD)
// D tahan 3 detik = NEXT PLAYER
// =====================================
bool comboRemoteBusy = false;

void tungguSemuaRemoteLepas() {
  while (bacaTombol(tambahKiri) || bacaTombol(tambahKanan) ||
         bacaTombol(kurangKiri) || bacaTombol(kurangKanan)) {
    secorServer.handleClient();
    delay(5);
  }
  delay(180);
  lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
  remoteAWasDown = false;
  remoteBWasDown = false;
}

// Logo lampu asli dari SECOR_FULL_CODE_TEG_TARGET_RESET - Copy.ino.
// Koordinat pixel dipertahankan persis seperti desain sumber.
void tampilLogoLampuAsli() {
  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();
for (int x = 14; x <= 17; x++) {
  dmd.setPixel(x, 3, GRAPHICS_ON);
}

dmd.setPixel(13, 4, GRAPHICS_ON);
dmd.setPixel(18, 4, GRAPHICS_ON);

for (int y = 5; y <= 8; y++) {
  dmd.setPixel(12, y, GRAPHICS_ON);
  dmd.setPixel(19, y, GRAPHICS_ON);
}

dmd.setPixel(13, 9, GRAPHICS_ON);
dmd.setPixel(18, 9, GRAPHICS_ON);

for (int x = 14; x <= 17; x++) {
  dmd.setPixel(x, 10, GRAPHICS_ON);
  dmd.setPixel(x, 11, GRAPHICS_ON);
}

dmd.setPixel(14, 12, GRAPHICS_ON);
dmd.setPixel(17, 12, GRAPHICS_ON);

for (int x = 15; x <= 16; x++) {
  dmd.setPixel(x, 13, GRAPHICS_ON);
}
}

// Ikon PLAY bitmap-style untuk kombinasi A+B (SCORE), panel P10 32x16.
// Bingkai dibuat pixel-per-pixel dan segitiga Play di tengah.
void tampilBitmapPlay32x16() {
  dmd.clearScreen();
  // Bingkai rounded sederhana, 2 pixel tebal, area x=3..28 y=1..14.
  for (int x = 7; x <= 24; x++) {
    dmd.setPixel(x, 1, GRAPHICS_ON); dmd.setPixel(x, 2, GRAPHICS_ON);
    dmd.setPixel(x, 13, GRAPHICS_ON); dmd.setPixel(x, 14, GRAPHICS_ON);
  }
  for (int y = 4; y <= 11; y++) {
    dmd.setPixel(3, y, GRAPHICS_ON); dmd.setPixel(4, y, GRAPHICS_ON);
    dmd.setPixel(27, y, GRAPHICS_ON); dmd.setPixel(28, y, GRAPHICS_ON);
  }
  // Sudut bingkai dibuat bertingkat agar tampak rounded pada resolusi kecil.
  for (int x = 5; x <= 6; x++) { dmd.setPixel(x, 3, GRAPHICS_ON); dmd.setPixel(x, 12, GRAPHICS_ON); }
  for (int x = 25; x <= 26; x++) { dmd.setPixel(x, 3, GRAPHICS_ON); dmd.setPixel(x, 12, GRAPHICS_ON); }
  for (int x = 7; x <= 24; x++) { dmd.setPixel(x, 3, GRAPHICS_ON); dmd.setPixel(x, 12, GRAPHICS_ON); }
  // Segitiga Play menghadap kanan, pixel padat.
  for (int y = 5; y <= 10; y++) {
    int lebar = (y <= 7) ? (y - 4) * 2 : (11 - y) * 2;
    if (lebar < 2) lebar = 2;
    int xAwal = 12;
    for (int x = xAwal; x < xAwal + lebar; x++) dmd.setPixel(x, y, GRAPHICS_ON);
  }
  dmd.setPixel(18, 7, GRAPHICS_ON); dmd.setPixel(19, 7, GRAPHICS_ON);
  dmd.setPixel(18, 8, GRAPHICS_ON); dmd.setPixel(19, 8, GRAPHICS_ON);
}

void tampilDeteksiCombo(const char* teks) {
  dmd.clearScreen();
  if (strcmp(teks, "SCORE") == 0) {
    tampilBitmapPlay32x16();
  } else {
    dmd.selectFont(SystemFont5x7);
    int lebar = (int)strlen(teks) * 6;
    int x = (32 - lebar) / 2;
    if (x < 0) x = 0;
    dmd.drawString(x, 4, teks);
  }
  espTone(buzzer, 2200, 70);
  delay(650);
}

void aksiBackMenuRemote() {
  // C + D kembali ke layar awal persis seperti saat pertama kali ESP32 menyala:
  // indikator baterai -> animasi/logo SECOR -> diam menunggu tombol ditekan.
  nextPlayerActive = false;
  modeEditLine2 = false;
  gldTargetActive = false;
  gldTargetFlipState = false;
  showEfek = false;
  matchPoint = false;
  flipState = false;
  ten2PointPreview = false;
  stopwatchBDRunning = false;
  stopwatchBDActive = false;
  stopwatchBDElapsed = 0;
  cHoldTracking = false;
  cLongHandled = false;
  dHoldTracking = false;
  dLongHandled = false;
  espNoTone(buzzer);
  currentMode = MENU;
  menuIndex = 0;
  diLogoAwal = true;
  tampilLogoAwal();
}

void aksiEditRemote() {
  if (!(currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3)) {
    espTone(buzzer, 700, 100);
    restoreSECORDisplay();
    return;
  }
  modeEditLine2 = !modeEditLine2;
  espNoTone(buzzer);
  dmd.selectFont(SystemFont5x7);
  dmd.clearScreen();
  if (modeEditLine2) {
    dmd.drawString(4, 4, "EDIT");
    espTone(buzzer, 4000, 100);
    delay(150);
    espTone(buzzer, 4000, 100);
    editLine2LastActivity = millis();
    editLine2LastBeep = millis();
  } else {
    dmd.drawString(9, 4, "OK");
    espTone(buzzer, 3000, 150);
  }
  delay(450);
  restoreSECORDisplay();
}

bool prosesKombinasiRemote() {
  bool a = bacaTombol(tambahKiri);
  bool b = bacaTombol(tambahKanan);
  bool c = bacaTombol(kurangKiri);
  bool d = bacaTombol(kurangKanan);

  // Hanya pasangan tepat; kombinasi tiga/empat tombol diabaikan.
  if ((int)a + (int)b + (int)c + (int)d != 2) return false;

  if (a && b) {
    tampilDeteksiCombo("SCORE");
    if (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3) {
      ubahGldTargetSetting();
    } else {
      espTone(buzzer, 700, 100);
      restoreSECORDisplay();
    }
  } else if (b && c) {
    tampilLogoLampuAsli();
    espTone(buzzer, 2200, 70);
    delay(650);
    ubahBrightness();
  } else if (a && d) {
    tampilDeteksiCombo("EDIT");
    aksiEditRemote();
  } else if (c && d) {
    tampilDeteksiCombo("BACK");
    aksiBackMenuRemote();
  } else {
    return false; // A+C tidak dipakai; B+D ditangani stopwatch
  }

  tungguSemuaRemoteLepas();
  return true;
}

//xxxxxxxxxxxxxxxxx
void loop() {
  secorServer.handleClient();
  prosesSimpanNextPlayer();

  // Bangunkan menu dari dashboard web saja.
  // A+, A-, B+, B-, maupun ENTER akan masuk ke MENU awal,
  // tanpa menjalankan aksi skor pada tekanan pertama.
  if (webStartupMenuPending && diLogoAwal) {
    webStartupMenuPending = false;
    diLogoAwal = false;
    nextPlayerActive = false;
    currentMode = MENU;
    menuIndex = 0;
    bunyiSelect();
    dmd.selectFont(SystemFont5x7);
    dmd.clearScreen();
    tampilMenu();
    webButtonPending = 0;
    lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
    delay(150);
    return;
  }
  webStartupMenuPending = false;

  // Kombinasi A+B, B+C, A+D, C+D diprioritaskan sebelum tombol tunggal.
  // B+D khusus stopwatch dan ditangani oleh cekStopwatchBD().
  if (!stopwatchBDActive && !nextPlayerActive && prosesKombinasiRemote()) {
    return;
  }

  cekStopwatchBD();

  // Saat stopwatch aktif, tombol A/B/C dikendalikan stopwatch.
  // D hanya digunakan untuk keluar dari kombinasi B+D.
  if (stopwatchBDActive) {
    handleNextPlayerScroll();
      return;
  }


  // A/B fisik diproses berdasarkan lama tekan:
  // tekan < 800 ms = tambah, tahan >= 800 ms = kurang.
  // Event dikirim saat tombol dilepas agar satu tekanan hanya menghasilkan satu aksi.
  bool rawA = bacaTombol(tambahKiri);
  bool rawB = bacaTombol(tambahKanan);
  bool kK   = bacaTombol(kurangKiri);   // C fisik: reset / kembali ke logo
  bool kKa  = bacaTombol(kurangKanan);  // D fisik: shortcut running text
  bool tK = LOW, tKa = LOW;

  // Tombol C: tahan 3 detik = reset skor 00-00.
  // Reset dieksekusi satu kali saat ambang 3 detik tercapai, tidak menunggu dilepas.
  // Tekan singkat C tidak melakukan aksi; C+D sudah ditangani sebagai BACK menu.
  if (kK) {
    if (!cHoldTracking) {
      cHoldTracking = true;
      cHoldStart = millis();
      cLongHandled = false;
    }
    if (!cLongHandled && millis() - cHoldStart >= C_LONG_PRESS_MS) {
      if (currentMode != MENU && !diLogoAwal && !stopwatchBDActive) {
        resetUniversal();
      }
      cLongHandled = true;
    }
    // C tidak boleh masuk ke logika tombol lama selama sedang ditahan.
    kK = LOW;
  } else if (cHoldTracking) {
    cHoldTracking = false;
    cLongHandled = false;
  }

  bool decK = LOW, decKa = LOW;

  if (rawA && !remoteAWasDown) {
    remoteAWasDown = true;
    remoteAPressStart = millis();
  } else if (!rawA && remoteAWasDown) {
    unsigned long durasi = millis() - remoteAPressStart;
    remoteAWasDown = false;
    if (durasi >= REMOTE_LONG_PRESS_MS) decK = HIGH;
    else tK = HIGH;
  }

  if (rawB && !remoteBWasDown) {
    remoteBWasDown = true;
    remoteBPressStart = millis();
  } else if (!rawB && remoteBWasDown) {
    unsigned long durasi = millis() - remoteBPressStart;
    remoteBWasDown = false;
    if (durasi >= REMOTE_LONG_PRESS_MS) decKa = HIGH;
    else tKa = HIGH;
  }

  // Sisipkan event dari tombol virtual web sebagai satu kali tekan.
  // Tombol kurang C/D dari web tetap berfungsi seperti sebelumnya.
  int virtualKey = webButtonPending;
  if (virtualKey != 0) {
    webButtonPending = 0;
    if      (virtualKey == 1) tK   = HIGH;
    else if (virtualKey == 2) tKa  = HIGH;
    else if (virtualKey == 3) decK = HIGH;
    else if (virtualKey == 4) decKa = HIGH;
    else if (virtualKey == 5 && currentMode == MENU) decK = HIGH;
  }

  // D fisik dibaca langsung dari GPIO26 (kKa), bukan dari event tombol B.
  // D tahan 3 detik = tampilkan/sembunyikan running text NEXT PLAYER.
  prosesShortcutD(kKa);
  // Selama D sedang ditahan, jangan biarkan sinyal mentahnya memicu kombinasi lain.
  if (dHoldTracking) kKa = LOW;

  // Saat running text aktif, jangan proses tombol skor A/B.
  // Tombol D tetap dipantau oleh prosesShortcutD di setiap loop.
  if (nextPlayerActive) {
    handleNextPlayerScroll();
    delay(1);
    return;
  }

  // =====================================
  // MENUNGGU DI LOGO AWAL (setelah power on ATAU
  // setelah tombol C ditahan 2 detik / kombo reset lama)
  // Layar tetap menampilkan logo SECOR sampai
  // salah satu tombol remote ditekan.
  // Setelah itu baru masuk ke tampilan menu.
  // (Remote aktif HIGH -> "ditekan" = HIGH)
  // =====================================
  if (diLogoAwal) {
    updateLogoStandby();
    // Semua tombol fisik A/B/C/D dapat melewati logo standby.
    // Baca langsung pin tombol agar event/logic khusus C dan D
    // (reset atau running text) tidak menghalangi masuk menu.
    if (bacaTombol(tambahKiri)  == HIGH ||
        bacaTombol(tambahKanan) == HIGH ||
        bacaTombol(kurangKiri)  == HIGH ||
        bacaTombol(kurangKanan) == HIGH) {
      diLogoAwal = false;
      bunyiSelect();
      dmd.clearScreen();
      delay(300);

      currentMode = MENU;
      menuIndex   = 0;
      tampilMenu();

      // tunggu semua tombol dilepas biar tidak ke-trigger dobel ke menu
      while (bacaTombol(tambahKiri)  == HIGH || bacaTombol(tambahKanan) == HIGH ||
             bacaTombol(kurangKiri)  == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
    }
    delay(40);
    handleNextPlayerScroll();
      return;
  }

  cekEfekSelesai();

  // =====================================
  // MODE EDIT LINE 2 SEDANG AKTIF: beep pengingat berkala +
  // auto-keluar kalau tidak ada tombol ditekan dalam waktu tertentu,
  // supaya tidak lupa nyala pas lagi main beneran.
  // Berlaku di mode Tenis maupun TEN2.
  // =====================================
  if (modeEditLine2 && (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3)) {
    if (tK == HIGH || tKa == HIGH || kK == HIGH || kKa == HIGH) {
      editLine2LastActivity = millis();
    }
    if (millis() - editLine2LastActivity > EDIT_LINE2_TIMEOUT_MS) {
      modeEditLine2 = false;
      espTone(buzzer, 2500, 200);
      if (currentMode == GLD1) {
        dmd.selectFont(SystemFont5x7);
        tampilTenis();
      } else {
        tampilTen2();
      }
    } else if (millis() - editLine2LastBeep > EDIT_LINE2_BEEP_MS) {
      espTone(buzzer, 2000, 60);
      editLine2LastBeep = millis();
    }
  }

//=======================
//set brightness
//========================

// =====================================
  // GANTI BRIGHTNESS - pin3 + pin4 bersamaan
  // (tambahKanan + kurangKiri), berlaku di semua mode
  // =====================================
  if (tKa == HIGH && kK == HIGH) {
    ubahBrightness();
    while (bacaTombol(tambahKanan) == HIGH || bacaTombol(kurangKiri) == HIGH);
    delay(200);
    lTK = bacaTombol(tambahKiri); lTKa = LOW; lKK = LOW; lKKa = bacaTombol(kurangKanan);
    handleNextPlayerScroll();
      return;
  }

  // =====================================
  // GLD1 / GLD2 TARGET SETTING
  // A+C = pin 2+4
  // B+D = pin 3+5
  // KHUSUS GLD1 + GLD2
  // Siklus: NORM -> TOT4 -> TOT5 -> TAR3 -> TAR4 -> TAR5
  // =====================================
  bool gldSettingCombo =
      (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3) &&
      ((tK == HIGH && kK == HIGH) ||
       (tKa == HIGH && kKa == HIGH));

  if (gldSettingCombo) {
    ubahGldTargetSetting();

    while (bacaTombol(tambahKiri)  == HIGH ||
           bacaTombol(tambahKanan) == HIGH ||
           bacaTombol(kurangKiri)  == HIGH ||
           bacaTombol(kurangKanan) == HIGH);
    delay(200);

    lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
    handleNextPlayerScroll();
      return;
  }

  // =====================================
  // TOGGLE MODE EDIT LINE 2 (Tenis & TEN2) - pin2+5 bersamaan
  // Dicek SEBELUM pengecekan lain yang pakai pin2 sendirian,
  // supaya tombol tambah poin kiri tidak ikut kepencet.
  // =====================================
  if (tK == HIGH && kKa == HIGH && (currentMode == GLD1 || currentMode == GLD2 || currentMode == GLD3)) {
    modeEditLine2 = !modeEditLine2;
    espNoTone(buzzer);
    dmd.selectFont(SystemFont5x7);
    dmd.clearScreen();

    if (modeEditLine2) {
      dmd.drawString(4, 4, "EDIT");
      espTone(buzzer, 4000, 100);
      delay(150);
      espTone(buzzer, 4000, 100);
      editLine2LastActivity = millis();
      editLine2LastBeep     = millis();
    } else {
      dmd.drawString(9, 4, "OK");
      espTone(buzzer, 3000, 150);
    }
    delay(600);

    if (currentMode == GLD1) {
      dmd.selectFont(SystemFont5x7);
      tampilTenis();
    } else if (currentMode == GLD3) {
      dmd.selectFont(SystemFont5x7);
      tampilGld3();
    } else {
      tampilTen2();
    }

    while (bacaTombol(tambahKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
    delay(200);

    lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
    delay(300);
    handleNextPlayerScroll();
      return;
  }

  // =====================================
  // RESET UNIVERSAL - pin 2+3 bersamaan
  // =====================================
  if (tK == HIGH && tKa == HIGH && currentMode != MENU) {
    modeEditLine2 = false;   // reset juga keluarkan dari mode edit line2
    resetUniversal();
    lTK = tK; lTKa = tKa; lKK = kK; lKKa = kKa;
    delay(500);
    handleNextPlayerScroll();
      return;
  }

  // =====================================
  // MENU
  // =====================================
  if (currentMode == MENU) {


    // MENU: A singkat = naik, B singkat = turun.
    // A tahan atau B tahan = ENTER pada item yang dipilih.
    if (tK == HIGH && lTK == LOW) {
      menuIndex--;
      if (menuIndex < 0) menuIndex = JUMLAH_MENU - 1;
      bunyiSelect();
      tampilMenu();
    }

    if (tKa == HIGH && lTKa == LOW) {
      menuIndex++;
      if (menuIndex > JUMLAH_MENU - 1) menuIndex = 0;
      bunyiSelect();
      tampilMenu();
    }

    if (decK == HIGH || decKa == HIGH) {
      // A tahan atau B tahan = ENTER pada item menu.
      bunyiSelect();
      dmd.clearScreen();
      delay(300);

      if (menuIndex == 0) {           // TEG1 / GLD1
        currentMode = GLD1;
        gldTargetSetting = 0;
        gldTargetActive = false;
        tenisPointKiri = tenisPointKanan = 0;
        tenisGameKiri = tenisGameKanan = 0;
        sisaMenangUntukUndo = 0;
        modeEditLine2 = false;
        dmd.selectFont(SystemFont5x7);
        tampilTenis();

      } else if (menuIndex == 1) {    // TEG2 / GLD2
        currentMode = GLD2;
        gldTargetSetting = 0;
        gldTargetActive = false;
        tenisPointKiri = tenisPointKanan = 0;
        tenisGameKiri = tenisGameKanan = 0;
        sisaMenangUntukUndo = 0;
        modeEditLine2 = false;
        ten2SlideGame = false;
        ten2LastSlide = millis();
        ten2PointPreview = false;
        ten2PointPreviewStart = 0;
        tampilTen2();

      } else if (menuIndex == 2) {    // TEG3
        // TEG3 dipisahkan dari ADVT. Variabel skor TEG memakai
        // pasangan poin/game tenis yang sama dengan TEG1 dan TEG2.
        currentMode = GLD3;
        gldTargetSetting = 0;
        gldTargetActive = false;
        tenisPointKiri = tenisPointKanan = 0;
        tenisGameKiri = tenisGameKanan = 0;
        sisaMenangUntukUndo = 0;
        gld3ShowPoint = false;
        modeEditLine2 = false;
        dmd.selectFont(SystemFont5x7);
        tampilGld3();

      } else if (menuIndex == 3) {    // ADVT tetap deuce/advantage
        currentMode = ADVT;
        ten3PointKiri = ten3PointKanan = 0;
        ten3GameKiri = ten3GameKanan = 0;
        ten3Adv = 0;
        dmd.selectFont(SystemFont5x7);
        tampilTen3();

      } else if (menuIndex == 4) {    // AM16
        currentMode = AM16;
        americanoTarget = 16;
        scoreKiri = scoreKanan = 0;
        matchPoint = false;
        tampilAmericano();

      } else if (menuIndex == 5) {    // AM21
        currentMode = AM21;
        americanoTarget = 21;
        scoreKiri = scoreKanan = 0;
        matchPoint = false;
        tampilAmericano();

      } else if (menuIndex == 6) {    // AM24
        currentMode = AM24;
        americanoTarget = 24;
        scoreKiri = scoreKanan = 0;
        matchPoint = false;
        tampilAmericano();

      } else if (menuIndex == 7) {    // BAD
        currentMode = BAD;
        badPoinKiri = badPoinKanan = 0;
        tampilBad();

      } else if (menuIndex == 8) {    // PICKLE
        currentMode = PICKLE;
        pklPoinKiri = pklPoinKanan = 0;
        tampilPickle();

      } else {                       // STOPWATCH di posisi paling bawah
        stopwatchBDActive = true;
        stopwatchBDRunning = false;
        stopwatchBDElapsed = 0;
        stopwatchBDStartMillis = millis();
        stopwatchBDComboLatched = false;
        dmd.clearScreen();
        tampilStopwatchBD();
        espTone(buzzer, 1500, 100);
      }
    }
  }

  // =====================================
  // MODE TENIS (font sistem, tidak berubah)
  // =====================================
  else if (currentMode == GLD1 || currentMode == GLD3) {

    if (gldTargetActive) {
      // TARGET AKTIF:
      // C = kurang SCORE BESAR / GAME kiri
      // D = kurang SCORE BESAR / GAME kanan
      // Setelah satu kali tekan, langsung kembali ke layar utama.
      handleGldTarget();

      if (decK == HIGH) {
        while (bacaTombol(kurangKiri) == HIGH) delay(5);

        if (tenisGameKiri > 0) {
          tenisGameKiri--;

          // Jika membatalkan game yang baru saja dimenangkan kiri,
          // kembalikan poin sebelum game tersebut.
          if (sisaMenangUntukUndo == 1) {
            tenisPointKiri  = 3;
            tenisPointKanan = savedLawanSaatKiriMenang;
          }
          sisaMenangUntukUndo = 0;

          bunyiMinus();
          gldTargetActive = false;
          gldTargetFlipState = false;
          espNoTone(buzzer);

          // LANGSUNG kembali ke layar utama GLD.
          dmd.selectFont(SystemFont5x7);
          if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
          else tampilTenis();
        }

        lKK = LOW;
        delay(100);
        handleNextPlayerScroll();
      return;
      }

      if (decKa == HIGH) {
        while (bacaTombol(kurangKanan) == HIGH) delay(5);

        if (tenisGameKanan > 0) {
          tenisGameKanan--;

          // Jika membatalkan game yang baru saja dimenangkan kanan,
          // kembalikan poin sebelum game tersebut.
          if (sisaMenangUntukUndo == 2) {
            tenisPointKanan = 3;
            tenisPointKiri  = savedLawanSaatKananMenang;
          }
          sisaMenangUntukUndo = 0;

          bunyiMinus();
          gldTargetActive = false;
          gldTargetFlipState = false;
          espNoTone(buzzer);

          // LANGSUNG kembali ke layar utama GLD.
          dmd.selectFont(SystemFont5x7);
          if (currentMode == GLD3) { gld3ShowPoint = false; tampilGld3(); }
          else tampilTenis();
        }

        lKKa = LOW;
        delay(100);
        handleNextPlayerScroll();
      return;
      }

      lTK=tK; lTKa=tKa; lKK=kK; lKKa=kKa;
      delay(40);
      handleNextPlayerScroll();
      return;
    }

    // Kombo kK+kKa (tombol 4+5): bukan langsung ke menu,
    // tapi tampilkan logo SECOR persis seperti saat power-on,
    // stuck di logo sampai tombol apapun ditekan, baru ke menu.
    if (kK == HIGH && kKa == HIGH) {
      showEfek      = false;
      modeEditLine2 = false;
      espNoTone(buzzer);

      tampilLogoAwal();   // animasi sapu SECOR + logo tetap menyala

      // tunggu kombo kK+kKa dilepas dulu, supaya tidak langsung
      // dianggap "tombol ditekan" begitu logo baru saja muncul
      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;   // serahkan ke blok diLogoAwal di atas untuk lanjut ke menu
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    // =====================================
    // KOREKSI LINE 2 (skor set/game baris bawah), khusus mode Tenis.
    // Selama modeEditLine2 aktif (toggle lewat kombo 2+3+5), tombol
    // tunggal 2/3/4/5 dialihkan untuk koreksi Line2, bukan poin normal.
    // 2 = Line2 kiri +   | 3 = Line2 kanan +
    // 4 = Line2 kiri -   | 5 = Line2 kanan -
    // =====================================
    if (modeEditLine2) {
      if (tK  == HIGH && lTK  == LOW) tambahLine2Kiri();
      if (tKa == HIGH && lTKa == LOW) tambahLine2Kanan();
      if (decK == HIGH) kurangLine2Kiri();
      if (decKa == HIGH) kurangLine2Kanan();
    }
    else if (!showEfek) {
      if (tK  == HIGH && lTK  == LOW) tambahPointTenisKiri();
      if (tKa == HIGH && lTKa == LOW) tambahPointTenisKanan();
      if (decK == HIGH) kurangPointTenisKiri();
      if (decKa == HIGH) kurangPointTenisKanan();


    }
  }

  // =====================================
  // MODE AMERICANO (font bignum)
  // =====================================
  else if (currentMode == AM16 || currentMode == AM21 || currentMode == AM24) {

    // Kombo kK+kKa (tombol 4+5): sama seperti di mode Tenis —
    // tampilkan logo SECOR persis startup, stuck sampai tombol
    // apapun ditekan, baru ke menu.
    if (kK == HIGH && kKa == HIGH) {
      showEfek   = false;
      matchPoint = false;
      espNoTone(buzzer);

      tampilLogoAwal();

      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    // ----------------------------------
    // MATCH POINT AKTIF (flip-flop skor <-> GAME)
    // ----------------------------------
    if (matchPoint) {
      handleMatchPoint();

      // kurang kiri — batalkan match point
      if (decK == HIGH) {
        if (scoreKiri > 0) {
          scoreKiri--;
          bunyiMinus();
          matchPoint = false;
          flipState  = false;
          espNoTone(buzzer);
          mulaiEfek("-1", 0);
        }
      }

      // kurang kanan — batalkan match point
      if (decKa == HIGH) {
        if (scoreKanan > 0) {
          scoreKanan--;
          bunyiMinus();
          matchPoint = false;
          flipState  = false;
          espNoTone(buzzer);
          mulaiEfek("-1", 1);
        }
      }

      lTK = tK; lTKa = tKa; lKK = kK; lKKa = kKa;
      delay(40);
      handleNextPlayerScroll();
      return;
    }

    // ----------------------------------
    // NORMAL PLAY
    // ----------------------------------
    if (!showEfek) {

      if (tK == HIGH && lTK == LOW) {
        if (scoreKiri + scoreKanan < getAmericanoTarget()) {
          scoreKiri++;
          bunyiPlus();
          mulaiEfek("+1", 0);
          if (scoreKiri + scoreKanan >= getAmericanoTarget()) {
            mulaiAmericanoMatchPoint();
          }
        }
      }

      if (tKa == HIGH && lTKa == LOW) {
        if (scoreKiri + scoreKanan < getAmericanoTarget()) {
          scoreKanan++;
          bunyiPlus();
          mulaiEfek("+1", 1);
          if (scoreKiri + scoreKanan >= getAmericanoTarget()) {
            mulaiAmericanoMatchPoint();
          }
        }
      }

      if (decK == HIGH) {
        if (scoreKiri > 0) {
          scoreKiri--;
          bunyiMinus();
          mulaiEfek("-1", 0);
        }
      }

      if (decKa == HIGH) {
        if (scoreKanan > 0) {
          scoreKanan--;
          bunyiMinus();
          mulaiEfek("-1", 1);
        }
      }
    }

    // titik kedip tidak dipakai —
    // drawBigScore sudah tampil titik statis
  }

  // =====================================
  // MODE TEN2
  //
  // ALUR TAMPILAN TEN2:
  // 1. Saat +/- ditekan -> SCORE POIN dulu.
  // 2. Setelah 1 detik -> SCORE GAME/SET besar.
  // 3. Setelah itu flip-flop otomatis POIN <-> GAME/SET.
  // 4. Jika ada input baru -> kembali lagi ke SCORE POIN.
  // =====================================
  else if (currentMode == GLD2) {

    if (gldTargetActive) {
      // TARGET 3 / TOTAL 4 sedang aktif.
      // C dan D harus langsung mengurangi SCORE BESAR / GAME.
      // Jangan pakai lKK/lKKa di sini, karena saat animasi target
      // tombol bisa sudah HIGH sejak sebelum state target aktif.

      handleGldTarget();

      // C = KURANG GAME KIRI
      if (decK == HIGH) {
        while (bacaTombol(kurangKiri) == HIGH) {
          // tunggu tombol C dilepas
          delay(5);
        }

        if (tenisGameKiri > 0) {
          tenisGameKiri--;

          // Koreksi game terakhir: jika game yang baru saja dimenangkan
          // kiri dibatalkan, kembalikan poin sebelumnya bila tersedia.
          if (sisaMenangUntukUndo == 1) {
            tenisPointKiri  = 3;
            tenisPointKanan = savedLawanSaatKiriMenang;
            sisaMenangUntukUndo = 0;
          }

          bunyiMinus();
          gldTargetActive = false;
          gldTargetFlipState = false;
          espNoTone(buzzer);

          // Tampilkan SCORE BESAR hasil koreksi.
          tampilGldTargetScore();
        }

        lKK = LOW;
        delay(100);
        handleNextPlayerScroll();
      return;
      }

      // D = KURANG GAME KANAN
      if (decKa == HIGH) {
        while (bacaTombol(kurangKanan) == HIGH) {
          // tunggu tombol D dilepas
          delay(5);
        }

        if (tenisGameKanan > 0) {
          tenisGameKanan--;

          // Koreksi game terakhir: jika game yang baru saja dimenangkan
          // kanan dibatalkan, kembalikan poin sebelumnya bila tersedia.
          if (sisaMenangUntukUndo == 2) {
            tenisPointKanan = 3;
            tenisPointKiri  = savedLawanSaatKananMenang;
            sisaMenangUntukUndo = 0;
          }

          bunyiMinus();
          gldTargetActive = false;
          gldTargetFlipState = false;
          espNoTone(buzzer);

          // Tampilkan SCORE BESAR hasil koreksi.
          tampilGldTargetScore();
        }

        lKKa = LOW;
        delay(100);
        handleNextPlayerScroll();
      return;
      }

      lTK=tK; lTKa=tKa; lKK=kK; lKKa=kKa;
      delay(40);
      handleNextPlayerScroll();
      return;
    }

    // Kombo kK+kKa (tombol 4+5): logo lalu balik ke menu.
    if (kK == HIGH && kKa == HIGH) {
      showEfek      = false;
      modeEditLine2 = false;
      ten2PointPreview = false;
      espNoTone(buzzer);

      tampilLogoAwal();

      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    // ----------------------------------
    // MODE EDIT LINE 2
    // ----------------------------------
    if (modeEditLine2) {
      if (tK  == HIGH && lTK  == LOW) tambahLine2Kiri();
      if (tKa == HIGH && lTKa == LOW) tambahLine2Kanan();
      if (decK == HIGH) kurangLine2Kiri();
      if (decKa == HIGH) kurangLine2Kanan();
    }

    // ----------------------------------
    // NORMAL PLAY TEN2
    // ----------------------------------
    else if (!showEfek) {

      if (tK == HIGH && lTK == LOW) {
        // Input baru selalu memulai ulang urutan:
        // +1 -> SCORE POIN -> GAME -> flip-flop
        tambahPointTenisKiri();
      }

      if (tKa == HIGH && lTKa == LOW) {
        tambahPointTenisKanan();
      }

      if (decK == HIGH) {
        kurangPointTenisKiri();
      }

      if (decKa == HIGH) {
        kurangPointTenisKanan();
      }
    }

    // Flip-flop otomatis setelah input:
    // POIN -> GAME/SET -> POIN -> GAME/SET -> ...
    // Jika tombol ditekan lagi, mulai kembali dari POIN.
    if (!gldTargetActive) {
      handleTen2Slide();
    }
  }

  // =====================================
  // MODE TEN3 (tenis deuce/advantage, tampilan sama seperti TEN)
  // =====================================
  else if (currentMode == ADVT) {

    // Kombo kK+kKa (tombol 4+5): logo lalu balik ke menu,
    // sama seperti mode lain.
    if (kK == HIGH && kKa == HIGH) {
      showEfek = false;
      espNoTone(buzzer);

      tampilLogoAwal();

      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    if (!showEfek) {
      if (tK  == HIGH && lTK  == LOW) tambahPointTen3Kiri();
      if (tKa == HIGH && lTKa == LOW) tambahPointTen3Kanan();
      if (decK == HIGH) kurangPointTen3Kiri();
      if (decKa == HIGH) kurangPointTen3Kanan();
    }
  }

  // =====================================
  // MODE BAD (Badminton, tampilan bignum seperti AM21, tanpa bar
  // service, tanpa animasi GAME, hitungan bebas 0-99)
  // =====================================
  else if (currentMode == BAD) {

    if (kK == HIGH && kKa == HIGH) {
      showEfek = false;
      espNoTone(buzzer);

      tampilLogoAwal();

      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    if (!showEfek) {
      if (tK  == HIGH && lTK  == LOW) tambahBadKiri();
      if (tKa == HIGH && lTKa == LOW) tambahBadKanan();
      if (decK == HIGH) kurangBadKiri();
      if (decKa == HIGH) kurangBadKanan();
    }
  }

  // =====================================
  // MODE PICKLE (Pickleball, sama seperti BAD, skor terpisah)
  // =====================================
  else if (currentMode == PICKLE) {

    if (kK == HIGH && kKa == HIGH) {
      showEfek = false;
      espNoTone(buzzer);

      tampilLogoAwal();

      while (bacaTombol(kurangKiri) == HIGH || bacaTombol(kurangKanan) == HIGH);
      delay(200);

      diLogoAwal = true;
      lTK = LOW; lTKa = LOW; lKK = LOW; lKKa = LOW;
      delay(500);
      handleNextPlayerScroll();
      return;
    }

    if (!showEfek) {
      if (tK  == HIGH && lTK  == LOW) tambahPickleKiri();
      if (tKa == HIGH && lTKa == LOW) tambahPickleKanan();
      if (decK == HIGH) kurangPickleKiri();
      if (decKa == HIGH) kurangPickleKanan();
    }
  }

  // =====================================
  // SIMPAN STATE
  // =====================================
  lTK  = tK;
  lTKa = tKa;
  lKK  = kK;
  lKKa = kKa;

  handleNextPlayerScroll();
  delay(40);
}
