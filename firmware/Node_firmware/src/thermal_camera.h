#pragma once
#include <Arduino.h>
#include <Wire.h>

// MLX90640 32x24 thermal camera (Pimoroni breakout) on I2C1: SDA = D14/PB9, SCL = D15/PB8.
// Shares the bus with the LoRa shield's I2C lines (camera is at 0x33), and
// leaves D3/PB3 free for the shield's BUSY pin.
namespace thermal {

constexpr int kWidth  = 32;
constexpr int kHeight = 24;
constexpr int kPixels = kWidth * kHeight;

struct Stats {
  float min, avg, max, center;
};

// Scan the bus and print every responding address. Returns the device count.
uint8_t scanBus(Print &out);

// Init I2C and the sensor. Returns false if it does not answer at 0x33.
bool begin();

// Print the sensor serial number.
void printSerial(Print &out);

// Read one frame into `frame` (kPixels floats, deg C). Returns false on failure.
bool readFrame(float *frame);

Stats stats(const float *frame);

// Print the frame as a kWidth x kHeight ASCII heat map, scaled from s.min (' ')
// to s.max ('@'). Each pixel is two characters wide so the image isn't squashed.
void printAscii(Print &out, const float *frame, const Stats &s);

// Print the frame as one CSV line: "F,<millis>,<kPixels temps, row-major>".
// The "F," prefix lets a host-side logger skip every other line.
void printCsv(Print &out, const float *frame);

}  // namespace thermal
