// ============================================================================
//  DetectorPersonas - ESP32-S3 como unidad de vision remota
//
//  Camara (ESP32-CAM / celular) --WiFi--> HTTP JPEG/MJPEG --> ESP32-S3:
//     recepcion -> JPEGDEC (gris, reducido) -> 96x96 -> TFLM person_detect
//     -> PERSONA / SIN PERSONA -> evento (Serial, LED RGB, GPIO) + web
//
//  Placa: ESP32-S3 con PSRAM (8 MB) y 16 MB flash.
//  Arduino IDE: Tools -> PSRAM: "OPI PSRAM", Flash Size: 16MB,
//               USB CDC On Boot: Disabled (Serial por UART0 / COM16).
//  Librerias: TensorFlowLite_ESP32 1.0.0 (parcheada, ver README), JPEGDEC.
//
//  Modulos:  config.h (ajustes de compilacion) | settings (NVS + web)
//            frame_source (HTTP/MJPEG) | image_proc (JPEG->96x96 int8)
//            detector (TFLM) | stats | frame_store | web_ui + web_page
// ============================================================================
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "settings.h"
#include "stats.h"
#include "frame_source.h"
#include "image_proc.h"
#include "detector.h"
#include "frame_store.h"
#include "web_ui.h"

namespace {

FrameSource    g_source;
ImageProcessor g_image;
PersonDetector g_detector;
bool           g_detectorReady = false;

// ---------------------------------------------------------------------------
// Salidas fisicas del evento
// ---------------------------------------------------------------------------
void ledColor(uint8_t r, uint8_t g, uint8_t b) {
#if RGB_LED_PIN >= 0
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(RGB_LED_PIN, r, g, b);
#else
  neopixelWrite(RGB_LED_PIN, r, g, b);
#endif
#endif
}

void eventOutputs(bool person, bool cameraOk, bool enabled) {
  static uint32_t lastPersonMs = 0;
  if (person) lastPersonMs = millis();
  bool hold = person || (lastPersonMs && millis() - lastPersonMs < EVENT_PIN_HOLD_MS);
#if EVENT_PIN >= 0
  digitalWrite(EVENT_PIN, hold ? HIGH : LOW);
#endif
  if (!enabled)       ledColor(0, 0, 0);
  else if (!cameraOk) ledColor(24, 0, 0);
  else if (hold)      ledColor(0, 40, 0);
  else                ledColor(0, 0, 6);
}

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------
bool loadWifiCredentials(String& ssid, String& pass) {
  ssid = WIFI_SSID;
  pass = WIFI_PASS;
#if WIFI_NVS_FALLBACK
  if (ssid.isEmpty()) {
    Preferences p;
    if (p.begin(WIFI_NVS_NAMESPACE, true)) {
      ssid = p.getString("ssid", "");
      pass = p.getString("pass", "");
      p.end();
    }
    if (!ssid.isEmpty()) Serial.printf("[wifi] usando la red guardada en NVS (\"%s\")\n", ssid.c_str());
  }
#endif
  return !ssid.isEmpty();
}

bool wifiConnect() {
  String ssid, pass;
  if (!loadWifiCredentials(ssid, pass)) {
    Serial.println("[wifi] ERROR: no hay SSID. Rellena WIFI_SSID/WIFI_PASS en config.h");
    return false;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(WIFI_HOSTNAME);
  WiFi.setSleep(false);          // menor latencia al descargar frames
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("[wifi] conectando a \"%s\"", ssid.c_str());
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_TIMEOUT_MS) {
    delay(250);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[wifi] ERROR: no se pudo conectar (solo 2.4 GHz). Reintentando en segundo plano.");
    return false;
  }
  Serial.printf("WiFi connected: IP %s  RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  if (MDNS.begin(WIFI_HOSTNAME)) {
    MDNS.addService("http", "tcp", WEB_PORT);
    Serial.printf("[wifi] mDNS: http://%s.local/\n", WIFI_HOSTNAME);
  }
  return true;
}

// ---------------------------------------------------------------------------
// Tarea de vision (core 1): fetch -> decode -> infer -> publicar
// ---------------------------------------------------------------------------
void fillMemoryStats(Stats& st) {
  st.heapFree    = ESP.getFreeHeap();
  st.heapMinFree = ESP.getMinFreeHeap();
  st.psramFree   = ESP.getFreePsram();
  st.psramTotal  = ESP.getPsramSize();
  st.arenaUsed   = g_detector.arenaUsed();
  st.arenaSize   = g_detector.arenaSize();
  st.arenaInPsram = g_detector.arenaInPsram();
}

void resetCounters(Stats& st, int& hold) {
  st.framesOk = st.framesFailed = st.inferences = 0;
  st.detections = st.personFrames = 0;
  st.lastDetectionMs = 0;
  st.personDetected = false;
  hold = 0;
  Serial.println("[stats] contadores reiniciados");
}

void visionTask(void*) {
  Stats    st = statsGet();
  int      hold = 0;              // frames consecutivos por encima del umbral
  uint32_t lastFrameMs = 0;
  bool     cameraWasOk = false;

  for (;;) {
    if (statsTakeResetRequest()) resetCounters(st, hold);
    Settings cfg = settingsGet();
    fillMemoryStats(st);

    if (!cfg.enabled || WiFi.status() != WL_CONNECTED) {
      st.personDetected = false;
      hold = 0;
      if (WiFi.status() != WL_CONNECTED) {
        st.cameraOk = false;
        strlcpy(st.cameraError, "WiFi desconectado", sizeof(st.cameraError));
      }
      statsPublish(st);
      eventOutputs(false, st.cameraOk, cfg.enabled);
      vTaskDelay(pdMS_TO_TICKS(250));
      continue;
    }

    uint32_t t0 = millis();

    // 1) Frame ---------------------------------------------------------------
    FrameResult fr = g_source.fetch(cfg.cameraUrl, HTTP_TIMEOUT_MS);
    if (!fr.ok) {
      st.cameraOk = false;
      st.framesFailed++;
      strlcpy(st.cameraError, fr.error, sizeof(st.cameraError));
      if (cameraWasOk || st.framesFailed % 10 == 1) {
        Serial.printf("[cam] ERROR: %s (%s)\n", fr.error, cfg.cameraUrl);
      }
      cameraWasOk = false;
      st.personDetected = false;
      hold = 0;
      statsPublish(st);
      eventOutputs(false, false, true);
      vTaskDelay(pdMS_TO_TICKS(max(cfg.intervalMs, (uint32_t)1000)));
      continue;
    }
    uint32_t fetchMs = millis() - t0;
    if (!cameraWasOk) {
      Serial.printf("Camera stream connected (%s, %lu bytes)\n", fr.contentType, (unsigned long)fr.bytes);
      cameraWasOk = true;
    }
    st.cameraOk = true;
    st.cameraError[0] = 0;
    strlcpy(st.cameraContentType, fr.contentType, sizeof(st.cameraContentType));
    st.jpegBytes = fr.bytes;

    // 2) Decodificar + reducir --------------------------------------------------
    ImageInfo info;
    if (!g_image.jpegToModelInput(g_source.data(), fr.bytes, g_detector.inputBuffer(), info)) {
      st.framesFailed++;
      Serial.printf("[img] ERROR: %s\n", info.error);
      statsPublish(st);
      vTaskDelay(pdMS_TO_TICKS(cfg.intervalMs));
      continue;
    }
    st.jpegWidth  = info.jpegWidth;
    st.jpegHeight = info.jpegHeight;
    st.framesOk++;
    frameStoreSetJpeg(g_source.data(), fr.bytes);
    frameStoreSetGray96(g_image.lastGray96(), MODEL_PIXELS);

    // 3) Inferencia -------------------------------------------------------------
    DetectionResult det = g_detector.run();
    if (!det.ok) {
      statsPublish(st);
      vTaskDelay(pdMS_TO_TICKS(cfg.intervalMs));
      continue;
    }
    st.inferences++;
    st.personPct   = (int)lroundf(det.personScore * 100.0f);
    st.noPersonPct = (int)lroundf(det.noPersonScore * 100.0f);

    // 4) Decision con filtro de N frames ---------------------------------------
    bool above = st.personPct >= cfg.thresholdPct;
    if (above) st.personFrames++;
    hold = above ? min(hold + 1, DETECTION_HOLD_FRAMES) : 0;
    bool nowDetected = hold >= DETECTION_HOLD_FRAMES;
    if (nowDetected && !st.personDetected) {
      st.detections++;
      st.lastDetectionMs = millis();
    }
    st.personDetected = nowDetected;

    // 5) Estadisticas -----------------------------------------------------------
    uint32_t now = millis();
    if (lastFrameMs) {
      float inst = 1000.0f / (float)max(now - lastFrameMs, (uint32_t)1);
      st.fps = st.fps > 0 ? st.fps * 0.7f + inst * 0.3f : inst;
    }
    lastFrameMs = now;
    st.fetchMs = fetchMs;
    st.decodeMs = info.decodeMs;
    st.inferMs = det.inferMs;
    st.pipelineMs = now - t0;
    fillMemoryStats(st);
    statsPublish(st);
    eventOutputs(nowDetected, true, true);

    Serial.printf("Frame received: %dx%d %lu KB (1/%d -> %dx%d)  fetch %lu ms  decode %lu ms\n",
                  info.jpegWidth, info.jpegHeight, (unsigned long)(fr.bytes / 1024), info.scaleDiv,
                  info.decodedWidth, info.decodedHeight, (unsigned long)fetchMs,
                  (unsigned long)info.decodeMs);
    Serial.printf("Inference: %lu ms\nPerson: %d%%   FPS: %.2f   heap %lu KB  psram %lu KB\n",
                  (unsigned long)det.inferMs, st.personPct, st.fps,
                  (unsigned long)(st.heapFree / 1024), (unsigned long)(st.psramFree / 1024));
    if (nowDetected) Serial.println("PERSON DETECTED");

    // 6) Esperar hasta completar el intervalo ------------------------------------
    uint32_t elapsed = millis() - t0;
    uint32_t wait = elapsed < cfg.intervalMs ? cfg.intervalMs - elapsed : 5;
    vTaskDelay(pdMS_TO_TICKS(wait));
  }
}

}  // namespace

// ===========================================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== DetectorPersonas ESP32-S3 ===");
  Serial.printf("[sys] chip %s rev %d, %d nucleos @ %lu MHz, flash %lu MB, PSRAM %lu KB\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(),
                (unsigned long)ESP.getCpuFreqMHz(), (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)),
                (unsigned long)(ESP.getPsramSize() / 1024));
  if (ESP.getPsramSize() == 0) {
    Serial.println("[sys] AVISO: sin PSRAM. Revisa Tools -> PSRAM: OPI PSRAM. Se seguira con RAM interna.");
  }

#if EVENT_PIN >= 0
  pinMode(EVENT_PIN, OUTPUT);
  digitalWrite(EVENT_PIN, LOW);
#endif
  ledColor(6, 6, 0);

  settingsBegin();
  statsBegin();

  bool ok = true;
  ok &= g_source.begin(MAX_JPEG_BYTES);
  ok &= g_image.begin(MAX_DECODED_PIXELS);
  ok &= frameStoreBegin(MAX_JPEG_BYTES);
  g_detectorReady = g_detector.begin();
  ok &= g_detectorReady;
  if (!ok) {
    Serial.println("[sys] ERROR fatal de inicializacion. Revisa la memoria/PSRAM.");
    while (true) {
      ledColor(40, 0, 0); delay(200);
      ledColor(0, 0, 0);  delay(200);
    }
  }
  Serial.printf("[sys] heap libre %lu KB (min %lu KB), PSRAM libre %lu KB\n",
                (unsigned long)(ESP.getFreeHeap() / 1024), (unsigned long)(ESP.getMinFreeHeap() / 1024),
                (unsigned long)(ESP.getFreePsram() / 1024));

  wifiConnect();
  webBegin(WEB_PORT);

  xTaskCreatePinnedToCore(visionTask, "vision", VISION_TASK_STACK, nullptr, VISION_TASK_PRIO,
                          nullptr, VISION_TASK_CORE);
  Serial.println("[sys] tarea de vision iniciada");
}

void loop() {
  webLoop();

  static uint32_t lastReconnect = 0;
  if (WiFi.status() != WL_CONNECTED && millis() - lastReconnect > WIFI_RECONNECT_EVERY_MS) {
    lastReconnect = millis();
    Serial.println("[wifi] desconectado, reintentando...");
    WiFi.reconnect();
  }
  delay(2);
}
