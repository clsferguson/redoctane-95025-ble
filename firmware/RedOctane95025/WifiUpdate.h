#pragma once

#include <stdint.h>

void restartInWifiUpdateMode();
void startWifiUpdateIfRequested(uint8_t startPin, uint8_t selectPin);
