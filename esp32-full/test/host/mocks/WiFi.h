#pragma once
#include <Arduino.h>
#define WIFI_AP 1
struct MockWiFi {
    void mode(int) {}
    void softAP(const char*, const char*, int, int, int) {}
    IPAddress softAPIP() { return {}; }
};
extern MockWiFi WiFi;
