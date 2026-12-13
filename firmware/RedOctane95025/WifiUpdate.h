#pragma once

#include <stdint.h>

struct ControllerSettings;

void restartInWifiUpdateMode();
void startWifiUpdateIfRequested(uint8_t startPin, uint8_t selectPin, ControllerSettings& settings);
void startHomeWifi();
void publishWifiWhammyReading(int sample);
