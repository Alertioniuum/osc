#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>

#define TFT_CS    PA4
#define TFT_RST   PA3
#define TFT_DC    PA2
#define ENC_A     PB8
#define ENC_B     PB9
#define ENC_BTN   PB12
#define ADC_PIN   PA0

Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RST);

const int W = 320;
const int H = 240;
uint16_t samples[W];
uint16_t prevSamples[W];

int timeScale = 10;       // Задержка выборки (мкс)
int voltZoom = 1;         // Вертикальный зум: 1, 2, 5, 10
int encMode = 0;          // 0 = TIME, 1 = VOLT
bool paused = false;

int lastEncA = HIGH;
unsigned long btnDownTime = 0;
bool btnWasDown = false;

void drawGrid() {
  tft.fillScreen(ILI9341_BLACK);
  for (int x = 0; x < W; x += 40) tft.drawFastVLine(x, 22, H - 22, 0x2104);
  for (int y = 22; y < H; y += 40) tft.drawFastHLine(0, y, W, 0x2104);
  tft.drawRect(0, 22, W, H - 22, ILI9341_DARKGREY);
}

void updateHeader(float vMax, float vpp, float freq) {
  tft.fillRect(0, 0, W, 21, ILI9341_NAVY);
  tft.setTextSize(1);
  tft.setTextColor(ILI9341_WHITE);
  tft.setCursor(4, 3);
  tft.print("Vmax:"); tft.print(vMax, 1); tft.print("V ");
  tft.print("Vpp:"); tft.print(vpp, 1); tft.print("V ");
  
  if (freq >= 1000.0f) {
    tft.print("F:"); tft.print(freq / 1000.0f, 1); tft.print("kHz");
  } else {
    tft.print("F:"); tft.print((int)freq); tft.print("Hz");
  }

  tft.setCursor(4, 12);
  tft.setTextColor(encMode == 0 ? ILI9341_GREEN : ILI9341_LIGHTGREY);
  tft.print("Step:"); tft.print(timeScale); tft.print("us  ");

  tft.setTextColor(encMode == 1 ? ILI9341_GREEN : ILI9341_LIGHTGREY);
  tft.print("Zoom:x"); tft.print(voltZoom); tft.print("  ");

  if (paused) {
    tft.setTextColor(ILI9341_YELLOW);
    tft.print("[STOP]");
  } else {
    tft.setTextColor(ILI9341_CYAN);
    tft.print(encMode == 0 ? "[TIME]" : "[VOLT]");
  }
}

void handleEncoder() {
  // Обработка кнопки (короткое нажатие = смена режима, длинное = пауза)
  bool btnPressed = (digitalRead(ENC_BTN) == LOW);
  if (btnPressed && !btnWasDown) {
    btnDownTime = millis();
    btnWasDown = true;
  } else if (!btnPressed && btnWasDown) {
    unsigned long dur = millis() - btnDownTime;
    if (dur > 500) {
      paused = !paused;
    } else if (dur > 30) {
      encMode = 1 - encMode; // Переключаем TIME / VOLT
    }
    btnWasDown = false;
  }

  // Обработка вращения
  int curA = digitalRead(ENC_A);
  if (curA != lastEncA && curA == LOW) {
    int dir = (digitalRead(ENC_B) == HIGH) ? 1 : -1;
    if (encMode == 0) {
      timeScale = constrain(timeScale + dir * 5, 0, 500);
    } else {
      const int zooms[] = {1, 2, 5, 10};
      int idx = 0;
      for (int i = 0; i < 4; i++) if (zooms[i] == voltZoom) idx = i;
      idx = constrain(idx + dir, 0, 3);
      voltZoom = zooms[idx];
    }
  }
  lastEncA = curA;
}

void setup() {
  pinMode(ENC_A, INPUT);
  pinMode(ENC_B, INPUT);
  pinMode(ENC_BTN, INPUT_PULLUP);
  pinMode(ADC_PIN, INPUT_ANALOG);
  analogReadResolution(12);
   // Встроенный тестовый генератор 1 кГц (3.3 В) на пине PA8
  analogWriteFrequency(1000);
  analogWrite(PA8, 128);

  tft.begin();
  tft.setRotation(1);
  drawGrid();
  updateHeader(0, 0, 0);
}

void loop() {
  handleEncoder();
  if (paused) {
    delay(15);
    return;
  }

  // 1. Быстрый предварительный замер для поиска уровня триггера
  uint16_t preMin = 4095, preMax = 0;
  for (int i = 0; i < 64; i++) {
    uint16_t v = analogRead(ADC_PIN);
    if (v < preMin) preMin = v;
    if (v > preMax) preMax = v;
  }
  uint16_t trigLevel = (preMin + preMax) / 2;

  // 2. Ожидание триггера (переход через середину вверх, таймаут 20 мс)
  if (preMax - preMin > 40) {
    unsigned long tStart = micros();
    while (analogRead(ADC_PIN) >= trigLevel && (micros() - tStart < 10000));
    while (analogRead(ADC_PIN) < trigLevel && (micros() - tStart < 20000));
  }

  // 3. Захват буфера сигнала с точным замером времени
  uint16_t rawMax = 0, rawMin = 4095;
  unsigned long capStart = micros();
  for (int i = 0; i < W; i++) {
    uint16_t val = analogRead(ADC_PIN);
    samples[i] = val;
    if (val > rawMax) rawMax = val;
    if (val < rawMin) rawMin = val;
    if (timeScale > 0) delayMicroseconds(timeScale);
  }
  unsigned long capDuration = micros() - capStart;

  // 4. Расчёт частоты по пересечениям среднего уровня
  float freq = 0;
  if (rawMax - rawMin > 60 && capDuration > 0) {
    uint16_t mid = (rawMax + rawMin) / 2;
    int crossings = 0;
    int firstCross = -1, lastCross = -1;
    for (int i = 1; i < W; i++) {
      if (samples[i - 1] < mid && samples[i] >= mid) {
        if (firstCross == -1) firstCross = i;
        lastCross = i;
        crossings++;
      }
    }
    if (crossings >= 2 && lastCross > firstCross) {
      float periodUs = ((float)(lastCross - firstCross) / (crossings - 1)) * ((float)capDuration / W);
      if (periodUs > 0) freq = 1000000.0f / periodUs;
    }
  }

  // 5. Отрисовка волны с учётом вертикального зума
  int maxRange = 4095 / voltZoom;
  for (int i = 1; i < W; i++) {
    int p1 = constrain(prevSamples[i - 1], 0, maxRange);
    int p2 = constrain(prevSamples[i], 0, maxRange);
    int yPrev1 = map(p1, 0, maxRange, H - 3, 24);
    int yPrev2 = map(p2, 0, maxRange, H - 3, 24);
    tft.drawLine(i - 1, yPrev1, i, yPrev2, ILI9341_BLACK);

    int n1 = constrain(samples[i - 1], 0, maxRange);
    int n2 = constrain(samples[i], 0, maxRange);
    int yNew1 = map(n1, 0, maxRange, H - 3, 24);
    int yNew2 = map(n2, 0, maxRange, H - 3, 24);
    tft.drawLine(i - 1, yNew1, i, yNew2, ILI9341_GREEN);
  }

  memcpy(prevSamples, samples, sizeof(samples));

  float vMax = (rawMax * 3.3f / 4095.0f) * 11.0f;
  float vpp = ((rawMax - rawMin) * 3.3f / 4095.0f) * 11.0f;
  updateHeader(vMax, vpp, freq);
}

