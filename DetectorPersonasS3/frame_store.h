// Copia del ultimo frame JPEG y de la entrada 96x96 del modelo, para que la
// web pueda mostrarlos sin tocar los buffers de trabajo de la tarea de vision.
#pragma once
#include <Arduino.h>

bool   frameStoreBegin(size_t maxJpegBytes);
// Llamadas desde la tarea de vision (escritor).
void   frameStoreSetJpeg(const uint8_t* data, size_t len);
void   frameStoreSetGray96(const uint8_t* gray, size_t len);
// Llamadas desde la web (lector): copian a un buffer del llamador.
// Devuelven los bytes copiados (0 si aun no hay frame).
size_t frameStoreCopyJpeg(uint8_t* dst, size_t cap);
size_t frameStoreCopyGray96(uint8_t* dst, size_t cap);
