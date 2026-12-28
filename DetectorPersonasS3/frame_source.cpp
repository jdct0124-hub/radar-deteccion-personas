#include "frame_source.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_heap_caps.h>

namespace {

constexpr int MAX_HEADER_LINES = 64;   // proteccion contra streams raros
constexpr int LINE_CAP         = 160;

bool isJpegStart(const uint8_t* p, size_t n) {
  return n >= 3 && p[0] == 0xFF && p[1] == 0xD8 && p[2] == 0xFF;
}

void setError(FrameResult& r, const char* msg) {
  r.ok = false;
  strlcpy(r.error, msg, sizeof(r.error));
}

}  // namespace

// ---------------------------------------------------------------------------
bool FrameSource::begin(size_t maxJpegBytes) {
  cap_ = maxJpegBytes;
  buf_ = (uint8_t*)heap_caps_malloc(cap_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!buf_) buf_ = (uint8_t*)heap_caps_malloc(cap_, MALLOC_CAP_8BIT);
  if (!buf_) {
    Serial.printf("[cam] ERROR: sin memoria para el buffer JPEG (%u bytes)\n", (unsigned)cap_);
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Lectura de bajo nivel (no bloqueante + deadline propio)
// ---------------------------------------------------------------------------
bool FrameSource::readExact(WiFiClient& c, uint8_t* dst, size_t n, uint32_t deadline) {
  size_t got = 0;
  while (got < n) {
    if ((int32_t)(millis() - deadline) > 0) return false;
    int avail = c.available();
    if (avail > 0) {
      int chunk = c.read(dst + got, min((size_t)avail, n - got));
      if (chunk > 0) got += chunk;
      continue;
    }
    if (!c.connected()) return false;
    delay(1);
  }
  return true;
}

int FrameSource::readLine(WiFiClient& c, char* out, size_t cap, uint32_t deadline) {
  size_t n = 0;
  while (true) {
    if ((int32_t)(millis() - deadline) > 0) return -1;
    if (!c.available()) {
      if (!c.connected()) return -1;
      delay(1);
      continue;
    }
    int ch = c.read();
    if (ch < 0) continue;
    if (ch == '\n') break;
    if (ch == '\r') continue;
    if (n < cap - 1) out[n++] = (char)ch;   // lineas mas largas se truncan
  }
  out[n] = 0;
  return (int)n;
}

// ---------------------------------------------------------------------------
// Respuesta image/jpeg
// ---------------------------------------------------------------------------
bool FrameSource::readSingleJpeg(WiFiClient& c, int contentLength, uint32_t deadline,
                                 FrameResult& r) {
  if (contentLength > 0) {
    if ((size_t)contentLength > cap_) {
      setError(r, "JPEG mayor que MAX_JPEG_BYTES");
      return false;
    }
    if (!readExact(c, buf_, contentLength, deadline)) {
      setError(r, "timeout leyendo el JPEG");
      return false;
    }
    r.bytes = contentLength;
  } else {
    // Longitud desconocida: leer hasta que el servidor cierre.
    size_t got = 0;
    while (got < cap_) {
      if ((int32_t)(millis() - deadline) > 0) break;
      int avail = c.available();
      if (avail > 0) {
        int chunk = c.read(buf_ + got, min((size_t)avail, cap_ - got));
        if (chunk > 0) got += chunk;
        continue;
      }
      if (!c.connected()) break;
      delay(1);
    }
    r.bytes = got;
  }
  if (!isJpegStart(buf_, r.bytes)) {
    setError(r, "la respuesta no es un JPEG");
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Stream MJPEG: cabeceras de la primera parte -> cuerpo JPEG
// ---------------------------------------------------------------------------
bool FrameSource::readMjpegFrame(WiFiClient& c, uint32_t deadline, FrameResult& r) {
  char line[LINE_CAP];
  int  contentLength = -1;
  bool sawJpegHeader = false;

  for (int i = 0; i < MAX_HEADER_LINES; i++) {
    int n = readLine(c, line, sizeof(line), deadline);
    if (n < 0) {
      setError(r, "timeout en cabeceras MJPEG");
      return false;
    }
    if (n == 0) {
      if (sawJpegHeader || contentLength > 0) break;  // fin de cabeceras de la parte
      continue;                                       // linea vacia antes del boundary
    }
    if (strncasecmp(line, "Content-Type:", 13) == 0 && strstr(line, "image/jpeg")) {
      sawJpegHeader = true;
    } else if (strncasecmp(line, "Content-Length:", 15) == 0) {
      contentLength = atoi(line + 15);
    }
    // Las lineas "--boundary" y otras cabeceras (X-Timestamp...) se ignoran.
  }

  if (contentLength > 0) return readSingleJpeg(c, contentLength, deadline, r);
  return scanJpegByMarkers(c, deadline, r);
}

// Sin Content-Length: buscar FFD8 ... FFD9 en el flujo.
bool FrameSource::scanJpegByMarkers(WiFiClient& c, uint32_t deadline, FrameResult& r) {
  size_t len = 0, soi = SIZE_MAX, scanFrom = 0;

  while (len < cap_) {
    if ((int32_t)(millis() - deadline) > 0) {
      setError(r, "timeout buscando marcadores JPEG");
      return false;
    }
    int avail = c.available();
    if (avail <= 0) {
      if (!c.connected()) {
        setError(r, "stream cerrado sin frame completo");
        return false;
      }
      delay(1);
      continue;
    }
    int chunk = c.read(buf_ + len, min((size_t)avail, cap_ - len));
    if (chunk <= 0) continue;
    len += chunk;

    for (size_t i = scanFrom; i + 1 < len; i++) {
      if (buf_[i] != 0xFF) continue;
      if (soi == SIZE_MAX) {
        if (buf_[i + 1] == 0xD8) soi = i;
      } else if (buf_[i + 1] == 0xD9) {
        size_t end = i + 2;
        r.bytes = end - soi;
        if (soi > 0) memmove(buf_, buf_ + soi, r.bytes);
        return true;
      }
    }
    scanFrom = len - 1;
  }
  setError(r, "frame mayor que MAX_JPEG_BYTES");
  return false;
}

// ---------------------------------------------------------------------------
FrameResult FrameSource::fetch(const char* url, uint32_t timeoutMs) {
  FrameResult r = {};
  if (!buf_) {
    setError(r, "buffer no inicializado");
    return r;
  }
  if (WiFi.status() != WL_CONNECTED) {
    setError(r, "WiFi desconectado");
    return r;
  }

  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  http.setReuse(false);
  http.useHTTP10(true);   // evita transfer-encoding: chunked en las fotos
  const char* wanted[] = {"Content-Type"};
  http.collectHeaders(wanted, 1);

  if (!http.begin(client, url)) {
    setError(r, "URL no valida");
    return r;
  }
  int code = http.GET();
  if (code <= 0) {
    snprintf(r.error, sizeof(r.error), "sin respuesta: %s", http.errorToString(code).c_str());
    http.end();
    return r;
  }
  if (code != HTTP_CODE_OK) {
    snprintf(r.error, sizeof(r.error), "HTTP %d", code);
    http.end();
    return r;
  }

  String ctype = http.header("Content-Type");
  strlcpy(r.contentType, ctype.c_str(), sizeof(r.contentType));
  int contentLength = http.getSize();   // -1 si desconocido
  WiFiClient* stream = http.getStreamPtr();
  uint32_t deadline = millis() + timeoutMs;

  bool ok = ctype.startsWith("multipart/")
                ? readMjpegFrame(*stream, deadline, r)
                : readSingleJpeg(*stream, contentLength, deadline, r);
  http.end();   // cierra el socket: el stream MJPEG se detiene aqui

  r.ok = ok;
  return r;
}
