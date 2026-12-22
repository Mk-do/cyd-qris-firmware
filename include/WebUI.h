#pragma once

#include <Arduino.h>
#include <WebServer.h>

#include "MediaManager.h"

struct WebUiHandlers {
  void (*activity)();
  void (*config)();
  void (*wifiScan)();
  void (*save)();
  void (*telegramTest)();
  void (*voiceTest)();
};

void registerWebUiRoutes(WebServer& server, MediaManager& media,
                         const WebUiHandlers& handlers);
String jsonEscape(const String& input);
