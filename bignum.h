#ifndef BIGNUM_H
#define BIGNUM_H

// =====================================================
// BIGNUM.H - Bold digit 0-9 untuk P10 DMD 32x16
// (tidak diubah - dipakai juga oleh mode AM21, TEN2, BAD, PICKLE
//  karena drawBigScore sudah mendukung angka 2 digit 0-99)
// =====================================================

const uint8_t DIGIT_W = 7;
const uint8_t DIGIT_H = 13;

const uint8_t bigDigit[10][13] PROGMEM = {

  // 0
  { 0b01111100,
    0b11111110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11111110,
    0b01111100 },

  // 1
  { 0b00110000,
    0b01110000,
    0b11110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b00110000,
    0b01111000,
    0b01111000 },

  // 2
  { 0b11111100,
    0b11111110,
    0b11000110,
    0b00000110,
    0b00000110,
    0b00011100,
    0b00111000,
    0b01110000,
    0b11100000,
    0b11000000,
    0b11000000,
    0b11111110,
    0b11111110 },

  // 3
  { 0b11111100,
    0b11111110,
    0b00000110,
    0b00000110,
    0b00001100,
    0b01111100,
    0b01111100,
    0b00001100,
    0b00000110,
    0b00000110,
    0b00000110,
    0b11111110,
    0b11111100 },

  // 4
  { 0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11111110,
    0b11111110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b00000110 },

  // 5
  { 0b11111110,
    0b11111110,
    0b11000000,
    0b11000000,
    0b11000000,
    0b11111100,
    0b11111110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b11111110,
    0b11111100 },

  // 6
  { 0b01111110,
    0b11111110,
    0b11000000,
    0b11000000,
    0b11000000,
    0b11111100,
    0b11111110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11111110,
    0b01111100 },

  // 7
  { 0b11111110,
    0b11111110,
    0b00000110,
    0b00000110,
    0b00001100,
    0b00011000,
    0b00110000,
    0b01100000,
    0b01100000,
    0b01100000,
    0b01100000,
    0b01100000,
    0b01100000 },

  // 8
  { 0b01111100,
    0b11111110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b01111100,
    0b01111100,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11111110,
    0b01111100 },

  // 9
  { 0b01111100,
    0b11111110,
    0b11000110,
    0b11000110,
    0b11000110,
    0b11111110,
    0b01111110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b00000110,
    0b11111110,
    0b11111100 }
};

//======================================================

void drawBigDigit(SoftDMD& d, uint8_t num, int x, int y) {
  if (num > 9) return;

  for (uint8_t row = 0; row < DIGIT_H; row++) {
    uint8_t bits = pgm_read_byte(&bigDigit[num][row]);

    for (uint8_t col = 0; col < 8; col++) {
      if ((bits >> (7 - col)) & 1)
        d.setPixel(x + col, y + row, GRAPHICS_ON);
    }
  }
}

void drawBigDot(SoftDMD& d, int x, int y) {
  d.drawFilledBox(x, y + 9, x + 1, y + 11, GRAPHICS_ON);
}

//======================================================
// DRAW SCORE
//======================================================

void drawBigScore(SoftDMD& d, int kiri, int kanan) {

  d.clearScreen();

  uint8_t dK  = (kiri >= 10) ? 2 : 1;
  uint8_t dKn = (kanan >= 10) ? 2 : 1;

  const uint8_t dotW = 3;

  int total  = dK * DIGIT_W + dotW + dKn * DIGIT_W;
  int startX = (32 - total) / 2;
  int y = 1;

  //==========================
  // KIRI
  //==========================
  if (dK == 2) {

    drawBigDigit(d, kiri / 10, startX, y);

    int x2 = startX + DIGIT_W;

    // Tambah gap khusus 20 & 21
    if (kiri == 20 || kiri == 21)
      x2++;

    drawBigDigit(d, kiri % 10, x2, y);

  } else {

    drawBigDigit(d, kiri, startX, y);

  }

  //==========================
  // TITIK
  //==========================
  int dotX = startX + dK * DIGIT_W + 1;

// Khusus skor kiri = 20, beri jarak 1 pixel ke titik
if (kiri == 20) {
    dotX++;
}

  drawBigDot(d, dotX, y);

  //==========================
  // KANAN
  //==========================
  int rightX = dotX + dotW;

  if (dKn == 2) {

    drawBigDigit(d, kanan / 10, rightX, y);

    int x2 = rightX + DIGIT_W;

    // Tambah gap khusus 20 & 21
    if (kanan == 20 || kanan == 21)
      x2++;

    drawBigDigit(d, kanan % 10, x2, y);

  } else {

    drawBigDigit(d, kanan, rightX, y);

  }
}

//======================================================
// BIGNUM V2 - digit KECIL 6 kolom x 12 baris, khusus mode BAD & PICKLE.
// Dibuat terpisah dari bigDigit (7x13) di atas supaya AM21 & TEN2
// TIDAK berubah tampilannya - cuma BAD/PICKLE yang pakai font ini.
// Alasan dibuat lebih kecil: skor BAD/PICKLE bisa 2 digit lawan 2
// digit (sampai 99-99), kalau pakai bigDigit yang lebar, tulisan
// jadi mepet/nyaris penuh 32 kolom. Dengan digit 6-lebar, skor
// 99-99 jadi jauh lebih lega.
// Titik pemisah tengah TETAP pakai drawBigDot() yang sama seperti
// bignum biasa (tidak ikut dikecilkan), sesuai permintaan.
// =====================================================
const uint8_t SDIGIT_W = 6;
const uint8_t SDIGIT_H = 12;

const uint8_t smallDigit[10][12] PROGMEM = {

  // 0
  { 0b111111,
    0b111111,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111 },

  // 1
  { 0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011 },

  // 2
  { 0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b111111,
    0b111111,
    0b110000,
    0b110000,
    0b110000,
    0b111111,
    0b111111 },

  // 3
  { 0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b111111,
    0b111111 },

  // 4
  { 0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b000011,
    0b000011 },

  // 5
  { 0b111111,
    0b111111,
    0b110000,
    0b110000,
    0b110000,
    0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b111111,
    0b111111 },

  // 6
  { 0b111111,
    0b111111,
    0b110000,
    0b110000,
    0b110000,
    0b111111,
    0b111111,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111 },

  // 7
  //{ 0b111111,
   // 0b111111,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011,
   // 0b000011 },

//editangka 7
  // 7
  { 0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000110,
    0b000110,
    0b001100,
    0b001100,
    0b011000,
    0b011000,
    0b011000,
    0b011000 },

  // 8
  { 0b111111,
    0b111111,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111 },

  // 9
  { 0b111111,
    0b111111,
    0b110011,
    0b110011,
    0b110011,
    0b111111,
    0b111111,
    0b000011,
    0b000011,
    0b000011,
    0b111111,
    0b111111 }
};

void drawSmallDigit(SoftDMD& d, uint8_t num, int x, int y) {
  if (num > 9) return;

  for (uint8_t row = 0; row < SDIGIT_H; row++) {
    uint8_t bits = pgm_read_byte(&smallDigit[num][row]);

    for (uint8_t col = 0; col < SDIGIT_W; col++) {
      if ((bits >> (SDIGIT_W - 1 - col)) & 1)
        d.setPixel(x + col, y + row, GRAPHICS_ON);
    }
  }
}

// drawSmallScore = versi drawBigScore tapi pakai smallDigit (6x12).
// Titik pemisah tengah DIPATOK PERSIS DI TENGAH LAYAR (bukan ikut
// bergeser mengikuti total lebar gabungan kiri+kanan seperti bignum
// biasa). Skor kiri & kanan yang menyesuaikan posisi dari titik
// tengah ini - supaya tampilan tetap simetris terhadap titik tengah
// walaupun jumlah digit kiri & kanan berbeda (misal "5" vs "42").
void drawSmallScore(SoftDMD& d, int kiri, int kanan) {

  d.clearScreen();

  uint8_t dK  = (kiri  >= 10) ? 2 : 1;
  uint8_t dKn = (kanan >= 10) ? 2 : 1;

  const uint8_t dotW   = 2;   // lebar dot itu sendiri (drawBigDot = 2 kolom)
  const uint8_t gapDot = 1;   // jarak kosong antara digit terluar dengan dot

  // gap 1 dot-matrix antara digit puluhan & satuan (cuma kalau 2 digit),
  // supaya angka 1 tidak nempel langsung ke angka 2, dst.
  const uint8_t digitGap = 1;
  uint8_t gapKiri  = (dK  == 2) ? digitGap : 0;
  uint8_t gapKanan = (dKn == 2) ? digitGap : 0;

  uint8_t leftWidth  = dK  * SDIGIT_W + gapKiri;
  uint8_t rightWidth = dKn * SDIGIT_W + gapKanan;

  // Titik tengah dipatok persis di tengah layar 32 kolom (kolom 15-16)
  int dotX = (32 - dotW) / 2;

  // Untuk skor satu digit (0-9), posisi dibuat tetap dengan margin 5 pixel
  // dari sisi panel, simetris kiri-kanan. Skor 2 digit tetap dekat titik tengah.
  int xKiri  = (dK == 1)  ? 5  : dotX - gapDot - leftWidth;
  int xKanan = (dKn == 1) ? 21 : dotX + dotW + gapDot;

  int y = 2;   // (16 - SDIGIT_H) / 2, biar tetap center vertikal di panel 16 baris

  //==========================
  // KIRI
  //==========================
  int x = xKiri;
  if (dK == 2) {
    drawSmallDigit(d, kiri / 10, x, y);
    x += SDIGIT_W + digitGap;
    drawSmallDigit(d, kiri % 10, x, y);
  } else {
    drawSmallDigit(d, kiri, x, y);
  }

  //==========================
  // TITIK TENGAH (fixed di tengah layar)
  //==========================
  drawBigDot(d, dotX, y);

  //==========================
  // KANAN
  //==========================
  x = xKanan;
  if (dKn == 2) {
    drawSmallDigit(d, kanan / 10, x, y);
    x += SDIGIT_W + digitGap;
    drawSmallDigit(d, kanan % 10, x, y);
  } else {
    drawSmallDigit(d, kanan, x, y);
  }
}

//======================================================

void drawWinText(SoftDMD& d, String line1, String line2) {
  d.clearScreen();

  int x1 = max(0, (32 - (int)line1.length() * 6) / 2);
  int x2 = max(0, (32 - (int)line2.length() * 6) / 2);

  d.drawString(x1, 1, line1);
  d.drawString(x2, 9, line2);
}

#endif
