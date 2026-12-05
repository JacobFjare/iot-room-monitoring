#include "lora_uplink.h"
#include <RadioLib.h>
#include "config.h"

// ----------------------------------------------------------------------------
// Semtech SX126xMB2xAS shield  <->  Nucleo-F411RE  (Arduino headers)
//
//   Shield   Signal        Nucleo pin
//   ------   -----------   -----------
//   D7       NSS  (CS)      PA8
//   D5       DIO1 (IRQ)     PB4
//   A0       RESET          PA0
//   D3       BUSY           PB3
//   D8       ANT_SW         PA9   -> host must drive HIGH to enable the RF switch
//   D13      SPI1 SCK       PA5
//   D12      SPI1 MISO      PA6
//   D11      SPI1 MOSI      PA7
// ----------------------------------------------------------------------------

#define PIN_NSS    D7
#define PIN_DIO1   D5
#define PIN_RST    A0
#define PIN_BUSY   D3
#define PIN_ANT_SW D8

namespace lora {

constexpr uint8_t  kPort = 1;
#ifdef LORA_DEMO
// Demo build (pio env "demo"): fixed SF9 with ADR off, and only the legal
// EU868 1 % duty cycle, so a presence change goes out within seconds. This breaks TTN Fair
// Use if left running for hours: flash the normal build after the demo.
constexpr uint32_t kHeartbeatMs = 2UL * 60 * 1000;
constexpr uint32_t kRetryMs = 5000;
constexpr uint32_t kJoinRetryMs = 5000;
constexpr uint32_t kAirtimeMsPerHour = 0;  // 0 = the band's own limit (1 %)
constexpr uint8_t  kDemoDatarate = 3;      // EU868 DR3 = SF9
#else
constexpr uint32_t kHeartbeatMs = 15UL * 60 * 1000;
constexpr uint32_t kRetryMs = 60000;
constexpr uint32_t kJoinRetryMs = 60000;
// TTN Fair Use: 30 s of uplink airtime per day = 1250 ms per hour.
constexpr uint32_t kAirtimeMsPerHour = 1250;
#endif
// EU868 1 % duty cycle: after T ms on air, stay quiet for 99 * T ms.
constexpr uint32_t kDutyOffFactor = 99;

// Module(cs, irq, rst, gpio) -> (NSS, DIO1, RESET, BUSY)
static SX1261 radio = new Module(PIN_NSS, PIN_DIO1, PIN_RST, PIN_BUSY);

// EU868 frequency plan. LoRaWAN 1.0.x (TTN's default MAC version).
static LoRaWANNode node(&radio, &EU868);

static uint64_t joinEUI = TTN_JOIN_EUI;
static uint64_t devEUI  = TTN_DEV_EUI;
static uint8_t  appKey[] = TTN_APP_KEY;

static uint8_t nodeId;
static bool joined;
static uint32_t lastJoinTryMs;
static uint32_t joinWaitMs;      // 0 until the first try, so that one runs at once
static bool sentOnce;
static bool lastSentOccupied;
static uint32_t lastSentMs;      // last uplink that went out
static bool retryPending;
static uint32_t lastFailMs;

static bool failed(const char *what, int16_t code) {
  Serial.print(F("[LoRa] "));
  Serial.print(what);
  Serial.print(F(" -> code "));
  Serial.println(code);
  return false;
}

bool begin(uint8_t id) {
  nodeId = id;

  // MB2 shield: the antenna RF switch is enabled by a host GPIO on D8 (active high).
  pinMode(PIN_ANT_SW, OUTPUT);
  digitalWrite(PIN_ANT_SW, HIGH);

  // tcxoVoltage = 0.0 : the SX1261MB2BAS has a plain 32 MHz crystal, NOT a TCXO.
  // Passing a non-zero voltage here is the classic cause of error -706 / -707.
  int16_t st = radio.begin(868.0, 125.0, 9, 7,
                           RADIOLIB_SX126X_SYNC_WORD_PRIVATE, 14, 8, 0.0, false);
  if (st != RADIOLIB_ERR_NONE) return failed("radio.begin", st);
  Serial.println(F("radio: OK"));

  // TX/RX RF path on the shield is steered by DIO2.
  st = radio.setDio2AsRfSwitch(true);
  if (st != RADIOLIB_ERR_NONE) return failed("setDio2AsRfSwitch", st);

  // nwkKey = nullptr  -> LoRaWAN 1.0.x (only an AppKey is used).
  st = node.beginOTAA(joinEUI, devEUI, nullptr, appKey);
  if (st != RADIOLIB_ERR_NONE) return failed("beginOTAA", st);
#ifdef LORA_DEMO
  // Fixed SF9 for the join and every uplink after it.
  node.setADR(false);
  st = node.setDatarate(kDemoDatarate);
  if (st != RADIOLIB_ERR_NONE) return failed("setDatarate (demo)", st);
#endif
  return true;
}

// RadioLib's duty-cycle check stays off while joining: it adds up the airtime
// of every failed join and never resets it, so its wait grows with each try.
// This keeps to the legal 1 % limit itself, from the last join's airtime only.
static void tryJoin() {
  uint32_t now = millis();
  if (now - lastJoinTryMs < joinWaitMs) return;
  lastJoinTryMs = now;

  Serial.println(F("Joining via OTAA..."));
  uint32_t toaBefore = node.getLastToA();
  int16_t st = node.activateOTAA();
  uint32_t joinToaMs = node.getLastToA() - toaBefore;

  if (st == RADIOLIB_LORAWAN_NEW_SESSION) {
    Serial.println(F("Joined! Sending uplinks."));
    joined = true;
#ifdef LORA_DEMO
    // Set again in case the JoinAccept changed it.
    node.setADR(false);
    int16_t dr = node.setDatarate(kDemoDatarate);
    if (dr != RADIOLIB_ERR_NONE) failed("setDatarate (demo)", dr);
    Serial.println(F("DEMO build: SF9, ADR off, no Fair Use cap, short retries"));
#endif
    return;
  }

  failed("activateOTAA", st);
  joinWaitMs = max(kJoinRetryMs, kDutyOffFactor * joinToaMs);
  Serial.print(F("  join airtime "));
  Serial.print((unsigned long)joinToaMs);
  Serial.print(F(" ms, retrying in "));
  Serial.print((unsigned long)(joinWaitMs / 1000));
  Serial.println(F(" s"));
}

static bool uplinkDue(bool occupied, uint32_t now) {
  if (retryPending) return now - lastFailMs >= kRetryMs;
  if (!sentOnce) return true;
  if (occupied != lastSentOccupied) return true;
  return now - lastSentMs >= kHeartbeatMs;
}

static void send(bool occupied, uint32_t now) {
  uint8_t payload[2] = {occupied ? (uint8_t)1 : (uint8_t)0, nodeId};

  Serial.print(F("uplink: occupied "));
  Serial.print(payload[0]);
  Serial.print(F(", node "));
  Serial.println(nodeId);

  uint8_t down[64];
  size_t downLen = sizeof(down);
  LoRaWANEvent_t up;
  int16_t st = node.sendReceive(payload, sizeof(payload), kPort, down, &downLen,
                                false, &up, nullptr);
  if (st == RADIOLIB_ERR_UPLINK_UNAVAILABLE) {
    // Not a fault: the 30 s/day airtime limit says it is too soon.
    Serial.print(F("  held back by airtime limit, allowed again in "));
    Serial.print((unsigned long)(node.timeUntilUplink() / 1000));
    Serial.print(F(" s; will retry in "));
    Serial.print((unsigned long)(kRetryMs / 1000));
    Serial.println(F(" s"));
    retryPending = true;
    lastFailMs = now;
    return;
  }
  if (st < RADIOLIB_ERR_NONE) {
    failed("send, will retry", st);
    retryPending = true;
    lastFailMs = now;
    return;
  }

  // EU868: DR0..DR5 are SF12..SF7.
  Serial.print(F("  sent at DR"));
  Serial.print(up.datarate);
  Serial.print(F(" (SF"));
  Serial.print(12 - up.datarate);
  Serial.print(F("), airtime "));
  Serial.print((unsigned long)node.getLastToA());
  Serial.print(F(" ms"));
  if (st > 0) {
    Serial.print(F(", downlink "));
    Serial.print(downLen);
    Serial.print(F(" byte(s)"));
  }
  Serial.println();

  // Turn the airtime limit on only now: RadioLib counts the join's airtime
  // too, which would hold back this first uplink for several minutes.
  if (!sentOnce) node.setDutyCycle(true, kAirtimeMsPerHour);

  sentOnce = true;
  retryPending = false;
  lastSentOccupied = occupied;
  lastSentMs = now;
}

void poll(bool occupied) {
  if (!joined) {
    tryJoin();
    return;
  }
  uint32_t now = millis();
  if (uplinkDue(occupied, now)) send(occupied, now);
}

}  // namespace lora
