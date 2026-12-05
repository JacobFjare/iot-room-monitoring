#include "presence.h"
#include <algorithm>
#include <math.h>

namespace presence {

using thermal::kPixels;
using thermal::kWidth;
using thermal::kHeight;

static float bg[kPixels];      // background; the running sum while learning
static float prev[kPixels];    // previous frame, for the learning motion check
static float fast[kPixels];    // per-pixel short and long averages of the frame
static float slow[kPixels];
static float coolS[kPixels];   // how long each pixel's blob has been cooling
static float diff[kPixels];
static float scratch[kPixels]; // median workspace
static bool  cooling[kPixels];
static bool  seen[kPixels];
static uint16_t blob[kPixels]; // pixel indices of the blob being examined

static bool  learning;
static float learnS;
static int   learnFrames;
static bool  averagesReady;
static float sinceBlobS;

static float alpha(float tauS, float dtS) { return 1.0f - expf(-dtS / tauS); }

void reset() {
  learning = true;
  learnS = 0;
  learnFrames = 0;
  averagesReady = false;
  sinceBlobS = INFINITY;
}

// Returns true when learning has finished with this frame.
static bool learn(const float *frame, float dtS, Result &r) {
  if (learnFrames > 0) {
    float motion = 0;
    for (int i = 0; i < kPixels; i++) motion = max(motion, fabsf(frame[i] - prev[i]));
    if (motion > kLearnMotionC) {
      learnS = 0;
      learnFrames = 0;
      r.learnRestarted = true;
    }
  }
  memcpy(prev, frame, sizeof(prev));
  if (learnFrames == 0) memset(bg, 0, sizeof(bg));
  for (int i = 0; i < kPixels; i++) bg[i] += frame[i];
  learnFrames++;
  if (learnFrames > 1) learnS += dtS;
  r.learnLeftS = max(kLearnSecs - learnS, 0.0f);
  if (learnS < kLearnSecs) return false;

  for (int i = 0; i < kPixels; i++) bg[i] /= learnFrames;
  memset(coolS, 0, sizeof(coolS));
  learning = false;
  return true;
}

// Collect the 8-connected blob of warm pixels containing `start` into `blob`.
static int fillBlob(int start) {
  int n = 0;
  blob[n++] = start;
  seen[start] = true;
  for (int head = 0; head < n; head++) {
    int y = blob[head] / kWidth, x = blob[head] % kWidth;
    for (int ny = max(y - 1, 0); ny <= min(y + 1, kHeight - 1); ny++) {
      for (int nx = max(x - 1, 0); nx <= min(x + 1, kWidth - 1); nx++) {
        int j = ny * kWidth + nx;
        if (!seen[j] && diff[j] > kHotC) {
          seen[j] = true;
          blob[n++] = j;
        }
      }
    }
  }
  return n;
}

Result update(const float *frame, float dtS) {
  Result r{};
  if (learning) {
    r.learning = !learn(frame, dtS, r);
    return r;
  }

  if (!averagesReady) {
    memcpy(fast, frame, sizeof(fast));
    memcpy(slow, frame, sizeof(slow));
    averagesReady = true;
  }
  const float aFast = alpha(kFastTauS, dtS), aSlow = alpha(kSlowTauS, dtS);
  for (int i = 0; i < kPixels; i++) {
    fast[i] += aFast * (frame[i] - fast[i]);
    slow[i] += aSlow * (frame[i] - slow[i]);
    scratch[i] = frame[i] - bg[i];
  }

  std::nth_element(scratch, scratch + kPixels / 2, scratch + kPixels);
  const float drift = scratch[kPixels / 2];
  r.peakC = -INFINITY;
  for (int i = 0; i < kPixels; i++) {
    diff[i] = frame[i] - bg[i] - drift;
    r.peakC = max(r.peakC, diff[i]);
  }

  memset(seen, 0, sizeof(seen));
  memset(cooling, 0, sizeof(cooling));
  for (int i = 0; i < kPixels; i++) {
    if (seen[i] || diff[i] <= kHotC) continue;
    int n = fillBlob(i);
    if (n < kMinBlobPx) continue;

    float trend = 0, coolMax = 0;
    for (int k = 0; k < n; k++) {
      int j = blob[k];
      trend += fast[j] - slow[j];
      coolMax = max(coolMax, coolS[j]);
    }
    if (trend / n < kCoolingC) {
      for (int k = 0; k < n; k++) cooling[blob[k]] = true;
    }
    if (coolMax + dtS >= kCoolingSecs) {
      for (int k = 0; k < n; k++) {
        int j = blob[k];
        bg[j] = frame[j] - drift;  // diff becomes 0 there
        cooling[j] = false;
      }
      r.absorbed++;
    } else {
      r.people++;
      r.biggestPx = max(r.biggestPx, (uint16_t)n);
    }
  }

  const float aBg = alpha(kBgTauS, dtS);
  for (int i = 0; i < kPixels; i++) {
    coolS[i] = cooling[i] ? coolS[i] + dtS : 0;
    if (diff[i] < kFreezeC) bg[i] += aBg * diff[i];
  }

  sinceBlobS = r.people ? 0 : sinceBlobS + dtS;
  r.present = sinceBlobS <= kHoldSecs;
  return r;
}

}  // namespace presence
