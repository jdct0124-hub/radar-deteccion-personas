// ============================================================================
//  DetectorPersonas - configuracion de compilacion
//  Edita SOLO este archivo para adaptar el proyecto a tu red y tu placa.
// ============================================================================
#pragma once

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------
// Deja WIFI_SSID vacio ("") para usar el fallback de NVS (ver abajo).
#define WIFI_SSID          ""
#define WIFI_PASS          ""

// Fallback: si WIFI_SSID esta vacio, se leen las credenciales que el
// "Asistente de Voz" (v2/v3) guardo en NVS en esta misma placa
// (namespace "asistente", claves "ssid"/"pass"). Pon 0 para desactivarlo.
#define WIFI_NVS_FALLBACK  1
#define WIFI_NVS_NAMESPACE "asistente"

#define WIFI_HOSTNAME      "detector"       // http://detector.local (mDNS)
#define WIFI_CONNECT_TIMEOUT_MS 20000
#define WIFI_RECONNECT_EVERY_MS 10000

// ---------------------------------------------------------------------------
// Camara (valores por defecto; se pueden cambiar desde la web y quedan en NVS)
// ---------------------------------------------------------------------------
// Ejemplos de URL:
//   ESP32-CAM (CameraWebServer):  http://192.168.1.50/capture      (foto JPEG)
//                                 http://192.168.1.50:81/stream    (MJPEG)
//   Android "IP Webcam":          http://192.168.1.60:8080/shot.jpg (foto)
//                                 http://192.168.1.60:8080/video    (MJPEG)
//   iOS/Android "DroidCam":       http://192.168.1.60:4747/cam/1/frame.jpg
// El codigo acepta ambos: una respuesta image/jpeg o un stream
// multipart/x-mixed-replace (MJPEG) del que extrae UN frame por peticion.
#define DEFAULT_CAMERA_URL   "http://192.168.1.50/capture"
#define DEFAULT_INTERVAL_MS  500      // tiempo minimo entre frames procesados
#define DEFAULT_THRESHOLD    70       // % de confianza para "PERSONA"
#define DEFAULT_ENABLED      true

#define MIN_INTERVAL_MS      100
#define MAX_INTERVAL_MS      60000
#define HTTP_TIMEOUT_MS      4000     // conexion + lectura del frame
#define MAX_JPEG_BYTES       (512 * 1024)  // buffer de recepcion (PSRAM)
#define MAX_DECODED_PIXELS   (640 * 480)   // buffer gris tras el decoder (PSRAM)

// ---------------------------------------------------------------------------
// Deteccion
// ---------------------------------------------------------------------------
// Frames consecutivos por encima del umbral para disparar el evento
// (evita falsos positivos de un solo frame). 1 = sin filtro.
#define DETECTION_HOLD_FRAMES 2
// Arena de TFLM (~123 KB con ESP-NN). 0 = RAM interna (mas rapida);
// 1 = PSRAM: +20 ms por inferencia (74 vs 55 ms medidos) pero deja ~190 KB de
//     RAM interna libre en vez de ~50 KB. Recomendado.
#define ARENA_IN_PSRAM        1
// Si es 1, recorta el centro (cuadrado) del frame antes de reducir a 96x96.
// Si es 0, encoge el frame completo (deforma la imagen pero no pierde bordes).
#define CROP_CENTER_SQUARE    0

// ---------------------------------------------------------------------------
// Salidas / eventos
// ---------------------------------------------------------------------------
#define RGB_LED_PIN     48      // WS2812 de la placa (-1 si no tiene)
#define EVENT_PIN       -1      // GPIO que se pone HIGH mientras hay persona (-1 = no)
#define EVENT_PIN_HOLD_MS 3000  // tiempo minimo en HIGH tras la ultima deteccion

// ---------------------------------------------------------------------------
// Web
// ---------------------------------------------------------------------------
#define WEB_PORT        80

// ---------------------------------------------------------------------------
// Tarea de vision (FreeRTOS)
// ---------------------------------------------------------------------------
#define VISION_TASK_STACK  (16 * 1024)
#define VISION_TASK_PRIO   1
#define VISION_TASK_CORE   1
