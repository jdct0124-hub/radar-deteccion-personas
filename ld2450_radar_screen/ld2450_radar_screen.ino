/*
 * ld2450_radar_screen — HMI local (TFT ILI9341 320x240 + tactil) para
 * ESP32-S3 N16R8 + HLK-LD2450, conservando la interfaz web del proyecto
 * ld2450_radar_web (misma AP, misma pagina, mismo /data).
 *
 * Placa: ESP32S3 Dev Module, PSRAM: OPI PSRAM, Flash 16MB.
 * Pinout: CONEXIONES_S3.md (TFT/tactil) + src/config/Config.h (radar 17/18).
 * Arquitectura y pruebas: README.md.
 */
#include "src/app/App.h"

void setup() { app::setup(); }

void loop() { app::loop(); }
