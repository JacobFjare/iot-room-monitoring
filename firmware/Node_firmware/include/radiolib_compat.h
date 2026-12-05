#pragma once
//
// Force-included into every translation unit (see build_flags in platformio.ini).
//
// RadioLib 7.7.x does not apply the pin-type casts for the current stm32duino
// core, whose ArduinoCore-API declares pinMode()/digitalWrite()/attachInterrupt()
// with strict enum parameters (PinMode / PinStatus). Without a cast RadioLib's
// ArduinoHal.cpp fails to compile ("invalid conversion from 'uint32_t' to
// 'PinMode'"). Defining the cast macros here fixes it; they are only ever
// expanded inside RadioLib.
//
#if defined(ARDUINO_ARCH_STM32)
  #define RADIOLIB_ARDUINOHAL_PIN_MODE_CAST        (PinMode)
  #define RADIOLIB_ARDUINOHAL_PIN_STATUS_CAST      (PinStatus)
  #define RADIOLIB_ARDUINOHAL_INTERRUPT_MODE_CAST  (PinStatus)
#endif
