#pragma once
#include <stdint.h>

// LoRaWAN link to The Things Network through the SX1261 shield.
// Payload and send rules: docs/uplink-policy.md.
//
// poll() does at most one radio exchange per call. Each exchange blocks through
// the receive windows for up to a few seconds, then control returns to the
// caller, so camera frames keep being read between join attempts and uplinks.
namespace lora {

// Set up the radio and the OTAA keys. nodeId goes into every uplink.
// Prints the reason and returns false on failure.
bool begin(uint8_t nodeId);

// Call often with the detector's current decision. Joins, retrying until it
// works, then sends on each change and as a heartbeat.
void poll(bool occupied);

}  // namespace lora
