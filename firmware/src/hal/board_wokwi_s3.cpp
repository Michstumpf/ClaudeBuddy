// Wokwi simulation: ESP32-S3 + ILI9341 320x240 (SPI) + FT6206 touch (I2C),
// wired as in diagram.json.
#if defined(BOARD_WOKWI_S3)
#include <esp_system.h>

#include <algorithm>

#include "board.h"
#include "display.h"

namespace hal::board {

static Display lcd;

// Wokwi's ILI9341 model honors MADCTL's row/column exchange but not its mirror
// bits, so every rotation shows up mirrored left-to-right. A real panel honors
// them; this simulator-only fix mirrors pixels and touch.
static constexpr bool kMirrorX = true;

void init() {
  lcd.init();
  lcd.setRotation(Display::kRotation);
  lcd.fillScreen(TFT_BLACK);
}

void push(int x, int y, int w, int h, uint16_t* px) {
  if (kMirrorX) {
    for (int row = 0; row < h; row++) std::reverse(px + row * w, px + row * w + w);
    x = kWidth - x - w;
  }
  lcd.pushImage(x, y, w, h, reinterpret_cast<lgfx::rgb565_t*>(px));
}

bool touch(int& x, int& y) {
  lgfx::touch_point_t tp;
  if (!lcd.getTouch(&tp)) return false;
  x = kMirrorX ? kWidth - 1 - tp.x : tp.x;
  y = tp.y;
  return true;
}

int battery_percent() { return -1; }
bool charging() { return false; }
void set_brightness(uint8_t) {}
void set_volume(uint8_t) {}
bool power_clicked() { return false; }
void power_off() {}
int record_level() { return 0; }
float record_seconds() { return 0; }

// No audio or sensors in this simulation.
bool record_start() { return false; }
void record_loop() {}
size_t record_stop(const int16_t** samples) {
  *samples = nullptr;
  return 0;
}
bool play_wav(const uint8_t*, size_t) { return false; }
bool playing() { return false; }
Sensors read_sensors() { return {}; }

const char* panel_variant() { return ""; }
int reset_reason() { return (int)esp_reset_reason(); }
int panel_dummy_bits() { return -1; }

}  // namespace hal::board
#endif
