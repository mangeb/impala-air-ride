#pragma once
#include <Arduino.h>
enum ota_error_t { OTA_AUTH_ERROR, OTA_BEGIN_ERROR, OTA_CONNECT_ERROR, OTA_RECEIVE_ERROR, OTA_END_ERROR };
struct MockOTA {
    std::function<void()> start;
    void setHostname(const char*) {}
    void setPassword(const char*) {}
    void onStart(std::function<void()> f) { start = f; }
    void onEnd(std::function<void()>) {}
    void onProgress(std::function<void(unsigned, unsigned)>) {}
    void onError(std::function<void(ota_error_t)>) {}
    void begin() {}
    void handle() {}
};
extern MockOTA ArduinoOTA;
