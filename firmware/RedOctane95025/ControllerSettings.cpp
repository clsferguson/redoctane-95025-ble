#include "ControllerSettings.h"

#include <Preferences.h>
#include <algorithm>
#include <cstdlib>

namespace {
constexpr char storageNamespace[] = "whammy";
constexpr char settingsKey[] = "controls-v1";
}  // namespace

bool ControllerSettings::whammyCalibrated() const {
  return releasedAdc <= whammyAdcMaximum && pressedAdc <= whammyAdcMaximum &&
         std::abs(int(pressedAdc) - int(releasedAdc)) >= minimumCalibrationSpan;
}

int ControllerSettings::whammyAxis(int sample) const {
  if (!whammyCalibrated()) {
    return 0;
  }
  const int span = std::abs(int(pressedAdc) - int(releasedAdc));
  const int travel = pressedAdc > releasedAdc ? sample - releasedAdc : releasedAdc - sample;
  const int deadZone = span * deadZonePercent / 100;
  const int activeTravel = std::clamp(travel, deadZone, span) - deadZone;
  return activeTravel * whammyAxisMaximum / (span - deadZone);
}

ControllerSettings loadControllerSettings() {
  Preferences preferences;
  ControllerSettings settings;
  if (!preferences.begin(storageNamespace, true)) {
    return settings;
  }
  if (preferences.getBytesLength(settingsKey) == sizeof(settings) &&
      preferences.getBytes(settingsKey, &settings, sizeof(settings)) == sizeof(settings)) {
    settings.deadZonePercent = std::min(settings.deadZonePercent, maximumDeadZonePercent);
    settings.reverseStrum = settings.reverseStrum != 0;
  } else {
    const uint32_t endpoints = preferences.getUInt("endpoints", 0);
    settings = {};
    settings.releasedAdc = endpoints & 0xffff;
    settings.pressedAdc = endpoints >> 16;
  }
  if (!settings.whammyCalibrated()) {
    settings.releasedAdc = settings.pressedAdc = 0;
  }
  return settings;
}

bool saveControllerSettings(const ControllerSettings& settings) {
  Preferences preferences;
  return preferences.begin(storageNamespace, false) &&
         preferences.putBytes(settingsKey, &settings, sizeof(settings)) == sizeof(settings);
}

bool clearControllerSettings() {
  Preferences preferences;
  return preferences.begin(storageNamespace, false) && preferences.clear();
}
