#include "lora_uplink.h"
#include "presence.h"
#include "thermal_camera.h"

// A radio exchange stalls frames for several seconds. Counting that gap in full
// would use up the detector's hold and cooling timers in a single frame.
constexpr float kMaxFrameDtS = 2.0f;

// 4-way DIP switch for the node ID, on the Morpho header (CN7-1..4), common to GND.
// Switch 1 adds 1, switch 2 adds 2, switch 3 adds 4, switch 4 adds 8.
static const uint32_t kNodeIdPins[] = {PC10, PC11, PC12, PD2};

static float frame[thermal::kPixels];
static uint32_t lastFrameMs;
static bool wasPresent;

// Read once at boot. A switch that is ON pulls its pin to GND and reads as 1.
static uint8_t readNodeId() {
  uint8_t id = 0;
  for (uint8_t bit = 0; bit < 4; bit++) {
    pinMode(kNodeIdPins[bit], INPUT_PULLUP);
  }
  delay(5);  // let the pull-ups settle
  for (uint8_t bit = 0; bit < 4; bit++) {
    if (digitalRead(kNodeIdPins[bit]) == LOW) id |= 1 << bit;
  }
  return id;
}

void setup() {
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 3000; ) { }
  Serial.println(F("\n=== MLX90640 test on Nucleo-F411RE ==="));

  // begin() starts the I2C bus, so the scan must come after it.
  if (!thermal::begin()) {
    thermal::scanBus(Serial);
    Serial.println(F("[FATAL] MLX90640 not found at 0x33"));
    while (true) delay(1000);
  }
  thermal::scanBus(Serial);
  thermal::printSerial(Serial);

#ifndef THERMAL_CSV_LOG
  uint8_t nodeId = readNodeId();
  Serial.print(F("Node ID from DIP switches: "));
  Serial.println(nodeId);
  if (!lora::begin(nodeId)) {
    Serial.println(F("[FATAL] LoRa setup failed"));
    while (true) delay(1000);
  }
  presence::reset();
  Serial.print(F("Learning the empty room for "));
  Serial.print(presence::kLearnSecs, 0);
  Serial.println(F(" s: stay out of view"));
#endif
}

void loop() {
  if (!thermal::readFrame(frame)) {
    Serial.println(F("getFrame failed"));
    delay(500);
    return;
  }
#ifdef THERMAL_CSV_LOG  // set by the "log" env; ~4.6 kB/frame fits 115200 at 2 Hz
  thermal::printCsv(Serial, frame);
  return;
#endif

  uint32_t now = millis();
  float dtS = lastFrameMs ? (now - lastFrameMs) / 1000.0f : 1.0f;
  lastFrameMs = now;
  presence::Result r = presence::update(frame, min(dtS, kMaxFrameDtS));

  // The radio stays quiet until here, so it cannot stall background learning.
  if (r.learning) {
    if (r.learnRestarted) Serial.println(F("Movement seen: learning restarted, stay out of view"));
    Serial.print(F("learning... "));
    Serial.print(r.learnLeftS, 0);
    Serial.println(F(" s left"));
    return;
  }

  if (r.present != wasPresent) {
    Serial.println(r.present ? F(">>> PRESENT") : F(">>> EMPTY"));
    wasPresent = r.present;
  }
  if (r.absorbed) Serial.println(F("(cooling seat absorbed into background)"));
  Serial.print(r.present ? F("present") : F("empty  "));
  Serial.print(F("  people "));  Serial.print(r.people);
  Serial.print(F("  blob "));    Serial.print(r.biggestPx);
  Serial.print(F(" px  peak ")); Serial.print(r.peakC, 1);
  Serial.println(F(" C"));

  lora::poll(r.present);
}
