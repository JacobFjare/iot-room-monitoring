#include "thermal_camera.h"
#include <Adafruit_MLX90640.h>

namespace thermal {

static TwoWire i2c(PB9, PB8);  // SDA = D14, SCL = D15 (I2C1)
static Adafruit_MLX90640 mlx;

uint8_t scanBus(Print &out) {
  uint8_t found = 0;
  out.println(F("I2C scan:"));
  for (uint8_t a = 1; a < 127; a++) {
    i2c.beginTransmission(a);
    if (i2c.endTransmission() == 0) {
      out.print(F("  device at 0x")); out.println(a, HEX);
      found++;
    }
  }
  if (!found) out.println(F("  none -> check wiring"));
  return found;
}

bool begin() {
  i2c.begin();
  i2c.setClock(400000);
  if (!mlx.begin(MLX90640_I2CADDR_DEFAULT, &i2c)) return false;
  mlx.setMode(MLX90640_CHESS);
  mlx.setResolution(MLX90640_ADC_18BIT);
  mlx.setRefreshRate(MLX90640_2_HZ);
  return true;
}

void printSerial(Print &out) {
  out.print(F("Serial number: "));
  out.print(mlx.serialNumber[0], HEX);
  out.print(mlx.serialNumber[1], HEX);
  out.println(mlx.serialNumber[2], HEX);
}

bool readFrame(float *frame) { return mlx.getFrame(frame) == 0; }

Stats stats(const float *frame) {
  Stats s{frame[0], 0, frame[0], frame[(kHeight / 2) * kWidth + kWidth / 2]};
  float sum = 0;
  for (int i = 0; i < kPixels; i++) {
    if (frame[i] < s.min) s.min = frame[i];
    if (frame[i] > s.max) s.max = frame[i];
    sum += frame[i];
  }
  s.avg = sum / kPixels;
  return s;
}

void printAscii(Print &out, const float *frame, const Stats &s) {
  static const char kRamp[] = " .:-=+*#%@";
  const int levels = sizeof(kRamp) - 1;
  float span = s.max - s.min;
  if (span < 0.1f) span = 0.1f;
  for (int y = 0; y < kHeight; y++) {
    for (int x = 0; x < kWidth; x++) {
      int i = (int)((frame[y * kWidth + x] - s.min) / span * (levels - 1) + 0.5f);
      char c = kRamp[constrain(i, 0, levels - 1)];
      out.print(c); out.print(c);
    }
    out.println();
  }
}

void printCsv(Print &out, const float *frame) {
  out.print(F("F,"));
  out.print(millis());
  for (int i = 0; i < kPixels; i++) {
    out.print(',');
    out.print(frame[i], 2);
  }
  out.println();
}

}  // namespace thermal
