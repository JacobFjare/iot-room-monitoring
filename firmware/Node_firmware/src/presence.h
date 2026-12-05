#pragma once
#include <Arduino.h>
#include "thermal_camera.h"

// Human presence from MLX90640 frames, ported from tools/presence.py.
//
// After reset() it learns the empty-room background for kLearnSecs (keep out of
// view; any movement restarts the learning). Then, per frame:
//   1. diff = frame - background, minus the median diff (whole-room drift).
//   2. Pixels with diff > kHotC form 8-connected blobs; blobs < kMinBlobPx are noise.
//   3. A blob that keeps cooling (5 s average below 30 s average for kCoolingSecs)
//      is a seat someone just left: it is absorbed into the background.
//   4. Present while any other blob remains, held for kHoldSecs.
//   5. Pixels near background slowly update it, so it follows the room.
namespace presence {

constexpr float kLearnSecs     = 30.0f;  // background learning time after reset()
constexpr float kLearnMotionC  = 1.8f;   // frame-to-frame change that restarts learning
constexpr float kHotC          = 1.2f;   // °C above background for a pixel to count as warm
constexpr int   kMinBlobPx     = 4;      // smallest blob that counts as a person
constexpr float kFreezeC       = 0.6f;   // pixels warmer than this don't update the background
constexpr float kBgTauS        = 120.0f; // background follows the room with this time constant
constexpr float kFastTauS      = 5.0f;   // short and long per-pixel averages used to spot cooling
constexpr float kSlowTauS      = 30.0f;
constexpr float kCoolingC      = -0.25f; // blob mean (fast - slow) below this means "cooling"
constexpr float kCoolingSecs   = 10.0f;  // cooling this long -> absorb the blob
constexpr float kHoldSecs      = 3.0f;   // stay present this long after the last blob

struct Result {
  bool learning;         // still learning the background; the fields below are unset
  float learnLeftS;      // seconds of learning left
  bool learnRestarted;   // movement seen this frame, learning started over
  bool present;
  uint8_t people;        // blobs counted as a person
  uint16_t biggestPx;    // size of the largest of those
  uint8_t absorbed;      // cooling blobs absorbed into the background this frame
  float peakC;           // warmest pixel above background
};

// Forget the background and start learning it again.
void reset();

// Feed one frame (thermal::kPixels, deg C). dtS = seconds since the previous frame.
Result update(const float *frame, float dtS);

}  // namespace presence
