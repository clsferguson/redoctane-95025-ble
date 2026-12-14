#pragma once

#include <stdint.h>

constexpr uint8_t whammyPin = 34;
constexpr int whammyAdcMaximum = 4095;
constexpr int whammyAxisMaximum = 32767;
constexpr int minimumCalibrationSpan = 64;
constexpr uint8_t maximumDeadZonePercent = 30;

struct ControllerSettings {
  uint16_t releasedAdc = 0;
  uint16_t pressedAdc = 0;
  uint8_t deadZonePercent = 3;
  uint8_t reverseStrum = 0;

  bool whammyCalibrated() const;
  int whammyAxis(int sample) const;
};

ControllerSettings loadControllerSettings();
bool saveControllerSettings(const ControllerSettings& settings);
bool clearControllerSettings();
