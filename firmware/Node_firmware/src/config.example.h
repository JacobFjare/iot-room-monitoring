#pragma once
//
// Copy this file to  src/config.h  and paste in the values from your TTN device:
//   TTN Console -> your application -> your end device -> "Overview" tab.
// Use the copy buttons next to each field and pick the hex / MSB-first format.
//
// config.h is gitignored so your keys never get committed.

// JoinEUI (older name: AppEUI). For a device you just created in a new
// TTN application this is usually all zeros -- that is fine.
#define TTN_JOIN_EUI  0x0000000000000000ULL

// DevEUI - unique per device (shown on the device Overview page).
#define TTN_DEV_EUI   0x0000000000000000ULL

// AppKey - 16 bytes, most-significant byte first (matches TTN's default view).
#define TTN_APP_KEY { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }
