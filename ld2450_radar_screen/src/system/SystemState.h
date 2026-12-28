/*
 * SystemState.h — Estado de arranque de cada componente y metricas internas
 * (lo que ensenan HOME, DIAGNOSTICO y /api/status).
 *
 * Cada campo tiene un solo escritor; los contadores son atomicos, asi que
 * leerlos desde otra tarea nunca da un valor a medio escribir.
 */
#ifndef SYSTEM_STATE_H
#define SYSTEM_STATE_H

#include <stdint.h>

#include <atomic>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

enum class CompState : uint8_t { PENDING, OK, WARN, FAIL, OFF };

enum class WifiState : uint8_t { OFF, STARTING, AP_READY, FAIL };

struct SystemState {
    CompState display  = CompState::PENDING;
    CompState psram    = CompState::PENDING;
    CompState canvas   = CompState::PENDING;
    CompState touch    = CompState::PENDING;
    CompState storage  = CompState::PENDING;
    CompState radarUart = CompState::PENDING;
    uint8_t   displayMode = 0;    /* RDMODE leido del ILI9341 */
    bool      canvasInPsram = false;

    std::atomic<WifiState> wifi{WifiState::OFF};
    std::atomic<uint8_t>   apClients{0};
    std::atomic<uint32_t>  httpRequests{0};

    std::atomic<uint16_t>  uiFpsX10{0};      /* fotogramas de radar/s x10 */
    std::atomic<uint32_t>  renderAvgUs{0};
    std::atomic<uint32_t>  renderMaxUs{0};
    std::atomic<uint32_t>  renderLastUs{0};

    TaskHandle_t radarTask = nullptr;
    TaskHandle_t netTask   = nullptr;
    TaskHandle_t uiTask    = nullptr;
};

SystemState& sys();

const char* compStateName(CompState s);
const char* wifiStateName(WifiState s);
const char* resetReasonName();

#endif  // SYSTEM_STATE_H
