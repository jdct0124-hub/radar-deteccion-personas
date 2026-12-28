#include "SystemState.h"

#include <esp_system.h>

SystemState& sys() {
    static SystemState s;
    return s;
}

const char* compStateName(CompState s) {
    switch (s) {
        case CompState::OK:   return "OK";
        case CompState::WARN: return "AVISO";
        case CompState::FAIL: return "ERROR";
        case CompState::OFF:  return "OFF";
        default:              return "...";
    }
}

const char* wifiStateName(WifiState s) {
    switch (s) {
        case WifiState::STARTING: return "INICIANDO";
        case WifiState::AP_READY: return "AP";
        case WifiState::FAIL:     return "ERROR";
        default:                  return "OFF";
    }
}

const char* resetReasonName() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "encendido";
        case ESP_RST_SW:       return "software";
        case ESP_RST_PANIC:    return "PANIC";
        case ESP_RST_INT_WDT:  return "WDT int";
        case ESP_RST_TASK_WDT: return "WDT tarea";
        case ESP_RST_WDT:      return "WDT";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        case ESP_RST_EXT:      return "externo";
        default:               return "otro";
    }
}
