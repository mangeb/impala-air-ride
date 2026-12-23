#pragma once
#include <cstdint>
struct esp_timer_create_args_t { void (*callback)(void*); void* arg; int dispatch_method; const char* name; };
typedef int esp_timer_handle_t;
inline int esp_timer_create(const esp_timer_create_args_t*, esp_timer_handle_t*) { return 0; }
inline int esp_timer_start_periodic(esp_timer_handle_t, uint64_t) { return 0; }
#define ESP_ERROR_CHECK(x) (void)(x)
