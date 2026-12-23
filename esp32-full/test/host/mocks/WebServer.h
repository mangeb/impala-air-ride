#pragma once
#include <Arduino.h>
#define HTTP_GET 1
class WebServer {
  public:
    WebServer(int) { instance = this; }
    static WebServer* instance;
    void on(const char* path, int, std::function<void()> fn) { routes[path] = fn; }
    void onNotFound(std::function<void()>) {}
    void begin() {}
    void handleClient() {}
    bool hasArg(const char* n) { return args.count(n); }
    String arg(const char* n) { return args.count(n) ? args[n] : String(""); }
    String uri() { return ""; }
    void sendHeader(const char*, const char*) {}
    void send(int, const char* = "", const String& body = "") { lastBody = body; }
    void send_P(int, const char*, const char*, size_t) {}

    // Test helper: get("/b?n=0&d=1")
    String get(const std::string& url) {
        args.clear();
        size_t q = url.find('?');
        for (size_t p = q; p != std::string::npos;) {
            size_t end = url.find('&', p + 1), eq = url.find('=', p);
            args[url.substr(p + 1, eq - p - 1)] = String(url.substr(eq + 1, end == std::string::npos ? end : end - eq - 1));
            p = end;
        }
        routes.at(url.substr(0, q))();
        return lastBody;
    }

  private:
    std::map<std::string, std::function<void()>> routes;
    std::map<std::string, String> args;
    String lastBody;
};
