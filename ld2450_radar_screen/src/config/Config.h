/*
 * Config.h — Pines y constantes del firmware (unica fuente de verdad).
 *
 * Origen de cada pin:
 *   - TFT ILI9341, tactil XPT2046 y CS de la microSD: CONEXIONES_S3.md
 *     (= src/config.h de Calculadora_S3, probado en ese mismo modulo).
 *   - UART del LD2450: RX=17 / TX=18, elegidos por el usuario (2026-10-03).
 *     El firmware web original usaba 21/22, que NO valen en el S3: el 22 no
 *     existe y el 21 es el CS de la microSD.
 *
 * GPIO prohibidos en el S3 N16R8 (no usar): 26-32 flash, 33-37 PSRAM octal,
 * 19/20 USB, 43/44 consola, 0/3/45/46 strapping.
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <stdint.h>

#if !defined(ARDUINO_ESP32S3_DEV) && !defined(CONFIG_IDF_TARGET_ESP32S3) && !defined(HOST_TEST)
#error "Este firmware es para ESP32-S3 (placa: ESP32S3 Dev Module, PSRAM: OPI)"
#endif

#define FW_NAME     "LD2450 HMI"
#define FW_VERSION  "1.0.0"

/* ── Bus SPI compartido (TFT + tactil + microSD) ── */
constexpr int8_t PIN_SPI_SCK   = 12;
constexpr int8_t PIN_SPI_MOSI  = 11;
constexpr int8_t PIN_SPI_MISO  = 13;
constexpr int8_t PIN_TFT_CS    = 10;
constexpr int8_t PIN_TFT_DC    = 14;
constexpr int8_t PIN_TFT_RST   = 9;
constexpr int8_t PIN_TOUCH_CS  = 15;
constexpr int8_t PIN_TOUCH_IRQ = 16;   /* cableado pero NO se lee (ver Touch.cpp) */
constexpr int8_t PIN_SD_CS     = 21;   /* sin uso: se fija en alto para que una
                                          tarjeta insertada no ensucie MISO   */
/* Retroiluminacion: va a 3V3 fija en el modulo -> no hay control de brillo. */

/* LED RGB integrado (WS2812). PIN_RGB_LED lo define la variante esp32s3 del
 * core (GPIO48, libre en este pinout); algunas placas lo llevan en el 38. */
#ifdef PIN_RGB_LED
constexpr uint8_t LED_RGB_PIN = PIN_RGB_LED;
#else
constexpr uint8_t LED_RGB_PIN = 48;
#endif
constexpr uint8_t LED_RGB_LEVEL = 40;   /* de 255: a tope deslumbra */

constexpr uint32_t TFT_SPI_HZ   = 40000000;   /* el de la calculadora en esta placa */
constexpr uint32_t TOUCH_SPI_HZ = 2000000;    /* limite del XPT2046               */

/* ── LD2450 ── */
constexpr int8_t   PIN_RADAR_RX   = 17;    /* ESP RX <- TX del LD2450 */
constexpr int8_t   PIN_RADAR_TX   = 18;    /* ESP TX -> RX del LD2450 */
constexpr uint32_t RADAR_BAUD     = 256000;
constexpr uint8_t  RADAR_UART_NUM = 1;     /* UART0 = consola USB-serie */
constexpr size_t   RADAR_RX_BUF   = 1024;  /* ~20 Hz x 30 B = 600 B/s: >1,5 s */

/* ── Pantalla (rotacion 1: apaisado, la calibrada en la calculadora) ── */
constexpr uint8_t TFT_ROTATION = 1;
constexpr int16_t SCREEN_W     = 320;
constexpr int16_t SCREEN_H     = 240;

/* ── Tiempos ── */
constexpr uint32_t RADAR_STALE_MS      = 1000;  /* sin tramas -> "SIN DATOS"      */
constexpr uint32_t RADAR_RECOVER_MS    = 5000;  /* sin tramas -> reabrir UART     */
constexpr uint32_t RADAR_BOOT_WAIT_MS  = 1500;  /* espera maxima en el arranque   */
constexpr uint32_t RADAR_ACK_TIMEOUT_MS = 300;
constexpr uint32_t UI_MIN_FRAME_MS     = 33;    /* tope ~30 FPS del radar en TFT  */
constexpr uint32_t UI_STATUS_PERIOD_MS = 500;   /* refresco de textos de estado   */

/* ── Red (la misma AP que la interfaz web original) ── */
#define AP_SSID "LD2450-Radar"
#define AP_PASS "00000000"
#define AP_IP_STR "192.168.4.1"   /* IP por defecto de softAP; no se cambia */
constexpr uint16_t HTTP_PORT = 80;

/* ── Tareas FreeRTOS ── */
constexpr uint32_t RADAR_TASK_STACK = 4096;
constexpr uint8_t  RADAR_TASK_PRIO  = 5;    /* por encima de la UI (loopTask = 1) */
constexpr uint8_t  RADAR_TASK_CORE  = 1;
constexpr uint32_t NET_TASK_STACK   = 6144;
constexpr uint8_t  NET_TASK_PRIO    = 2;
constexpr uint8_t  NET_TASK_CORE    = 0;    /* junto a la pila WiFi */

#define NVS_NAMESPACE "ld2450hmi"

#endif  // APP_CONFIG_H
