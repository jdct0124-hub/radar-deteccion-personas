// Estado y estadisticas compartidas entre la tarea de vision (unico escritor)
// y el servidor web / Serial (lectores). Se publica siempre una copia completa
// bajo mutex: los lectores nunca ven valores a medias.
#pragma once
#include <Arduino.h>

struct Stats {
  // Conectividad
  bool     cameraOk;
  char     cameraError[64];
  char     cameraContentType[32];
  int      jpegWidth, jpegHeight;
  uint32_t jpegBytes;

  // Rendimiento (ultimo frame)
  uint32_t fetchMs, decodeMs, inferMs, pipelineMs;
  float    fps;              // media movil de frames procesados por segundo

  // Contadores
  uint32_t framesOk, framesFailed, inferences;
  uint32_t detections;       // eventos: transiciones "sin persona" -> "persona"
  uint32_t personFrames;     // frames individuales por encima del umbral
  uint32_t lastDetectionMs;  // millis() del ultimo evento (0 = nunca)

  // Resultado actual
  int      personPct;        // 0..100
  int      noPersonPct;
  bool     personDetected;   // estado tras el filtro DETECTION_HOLD_FRAMES

  // Memoria (bytes)
  uint32_t heapFree, heapMinFree, psramFree, psramTotal;
  uint32_t arenaUsed, arenaSize;
  bool     arenaInPsram;
};

void  statsBegin();
Stats statsGet();
void  statsPublish(const Stats& s);
// Pone a cero contadores y estado de deteccion (desde la web).
void  statsResetCounters();
// Pedido de reset pendiente para que lo consuma la tarea de vision.
bool  statsTakeResetRequest();
