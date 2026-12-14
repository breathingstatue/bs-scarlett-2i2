#pragma once
#include "endpoints.h"

namespace scarlett {
int runBridge();
void stopBridge();
void reconnectBridge();
void snapshotBridge();
bool keepOutputActive();
void setKeepOutputActive(bool active);
bool bridgeRunning();
bool bridgeConnected();
}
