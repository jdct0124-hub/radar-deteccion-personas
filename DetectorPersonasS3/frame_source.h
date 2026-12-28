// Obtiene UN frame JPEG desde una URL HTTP de la red local.
//
// Acepta dos tipos de respuesta:
//   - image/jpeg                    (foto: /capture, /shot.jpg, ...)
//   - multipart/x-mixed-replace     (stream MJPEG: /stream, /video, ...)
// En el caso MJPEG se lee solo el PRIMER frame completo y se cierra la
// conexion. Asi el ESP32-S3 nunca tiene que "seguir el ritmo" del stream:
// consume exactamente un frame por ciclo, cuando esta listo para procesarlo.
#pragma once
#include <Arduino.h>
#include <WiFiClient.h>

struct FrameResult {
  bool     ok;
  uint32_t bytes;            // tamano del JPEG recibido
  char     contentType[32];  // "image/jpeg" o "multipart/..."
  char     error[64];        // motivo si !ok
};

class FrameSource {
 public:
  // Reserva el buffer de recepcion (PSRAM). Devuelve false si no hay memoria.
  bool begin(size_t maxJpegBytes);
  // Descarga un frame en el buffer interno.
  FrameResult fetch(const char* url, uint32_t timeoutMs);

  const uint8_t* data() const { return buf_; }
  size_t         capacity() const { return cap_; }

 private:
  uint8_t* buf_ = nullptr;
  size_t   cap_ = 0;

  bool readExact(WiFiClient& c, uint8_t* dst, size_t n, uint32_t deadline);
  int  readLine(WiFiClient& c, char* out, size_t cap, uint32_t deadline);
  bool readSingleJpeg(WiFiClient& c, int contentLength, uint32_t deadline, FrameResult& r);
  bool readMjpegFrame(WiFiClient& c, uint32_t deadline, FrameResult& r);
  bool scanJpegByMarkers(WiFiClient& c, uint32_t deadline, FrameResult& r);
};
