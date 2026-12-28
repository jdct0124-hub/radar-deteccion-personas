/*
 * ============================================================
 *  ESP32-CAM (AI Thinker) + Radar HLK-LD2450 + Telegram
 * ============================================================
 *  - El radar detecta personas y envía foto automática al chat.
 *  - Desde Telegram (desde cualquier lugar del mundo) puedes:
 *      /foto            -> foto al instante
 *      /rafaga          -> 3 fotos seguidas
 *      /clip            -> 5 fotos rápidas (mini-video)
 *      /tamano 1..8     -> tamaño de imagen (1=mínimo, 8=máximo)
 *      /calidad 10..63  -> calidad JPEG (menor número = mejor)
 *      /radar on|off    -> activa/desactiva detección automática
 *      /flash on|off    -> usar flash al capturar
 *      /estado          -> configuración actual
 *      /ayuda           -> lista de comandos
 *
 *  PRIMER USO:
 *   El primer chat que escriba al bot queda registrado como DUEÑO
 *   (se guarda en memoria flash, sobrevive reinicios). Cualquier
 *   otro chat es rechazado. Solo envía /start a tu bot y listo.
 *
 *  Conexión radar: VCC->5V, GND->GND, TX->GPIO13, RX sin conectar.
 * ============================================================
 */

#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <Preferences.h>
#include "esp_camera.h"
#include "esp_http_server.h"

// ================== CONFIGURACIÓN ==================
// Se conecta a la primera red disponible de esta lista:
const char* WIFI_1_SSID = "TU_WIFI";   const char* WIFI_1_PASS = "TU_PASSWORD"; // router de casa
const char* WIFI_2_SSID = "TU_WIFI_RESPALDO";  const char* WIFI_2_PASS = "TU_PASSWORD_RESPALDO";   // hotspot (respaldo)
WiFiMulti wifiMulti;

const String BOT_TOKEN = "TU_BOT_TOKEN";
String CHAT_ID = "";   // se aprende solo: el primer chat que escriba queda como dueño
Preferences prefs;

const unsigned long BOT_POLL_MS      = 1500;      // cada cuánto revisar mensajes
const unsigned long AUTO_COOLDOWN_MS = 30000;     // pausa entre detecciones automáticas

// ================== RADAR HLK-LD2450 ==================
#define RADAR_RX_PIN 13
#define RADAR_TX_PIN -1
const uint32_t RADAR_BAUD = 256000;
HardwareSerial RadarSerial(2);

const uint8_t FRAME_HEAD[4] = {0xAA, 0xFF, 0x03, 0x00};
const uint8_t FRAME_TAIL[2] = {0x55, 0xCC};
const size_t  FRAME_LEN     = 30;
const uint8_t MAX_TARGETS   = 3;

const int  DETECTION_RANGE_MM = 4000;
const bool REQUIRE_MOVEMENT   = true;
const int  MIN_SPEED_CM_S     = 5;
const int  PRESENCE_FRAMES    = 3;

struct Target {
  int16_t  x, y, speed;
  uint16_t distRes;
  bool     active;
};
Target targets[MAX_TARGETS];

uint8_t rxBuf[FRAME_LEN];
size_t  rxIndex   = 0;
uint8_t matchHead = 0;
int     presenceCount = 0;
float   lastDistCm    = 0;   // distancia de la última detección (para el caption)
int     lastSpeedCmS  = 0;

// ================== ESTADO CONFIGURABLE ==================
// Tamaños ordenados de más pequeño a más grande
const framesize_t SIZES[] = {
  FRAMESIZE_QQVGA,  // 1: 160x120
  FRAMESIZE_QVGA,   // 2: 320x240
  FRAMESIZE_CIF,    // 3: 400x296
  FRAMESIZE_VGA,    // 4: 640x480
  FRAMESIZE_SVGA,   // 5: 800x600
  FRAMESIZE_XGA,    // 6: 1024x768
  FRAMESIZE_SXGA,   // 7: 1280x1024
  FRAMESIZE_UXGA    // 8: 1600x1200
};
const char* SIZE_NAMES[] = {
  "160x120", "320x240", "400x296", "640x480",
  "800x600", "1024x768", "1280x1024", "1600x1200"
};
const int NUM_SIZES = 8;

int  currentSize    = 4;     // índice 1..8 (por defecto VGA)
int  currentQuality = 12;    // 10 (mejor) .. 63 (peor)
bool radarEnabled   = true;
bool flashEnabled   = true;
int  nightLevel     = 0;     // modo noche: 0=off, 1=suave, 2=medio, 3=máximo

// ================== TELEGRAM ==================
WiFiClientSecure botClient;
UniversalTelegramBot bot(BOT_TOKEN, botClient);
unsigned long lastBotPoll = 0;
unsigned long lastAutoShot = 0;

// ================== PINES CÁMARA ==================
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22
#define FLASH_PIN          4

// ================== RADAR: DECODIFICACIÓN ==================
int16_t decodeSigned(uint8_t l, uint8_t h) {
  uint16_t raw = (uint16_t)l | ((uint16_t)h << 8);
  return (raw & 0x8000) ? (int16_t)(raw & 0x7FFF) : -(int16_t)(raw & 0x7FFF);
}
uint16_t decodeUnsigned(uint8_t l, uint8_t h) {
  return (uint16_t)l | ((uint16_t)h << 8);
}

void parseFrame(const uint8_t *p) {
  for (uint8_t i = 0; i < MAX_TARGETS; i++) {
    const uint8_t *t = p + i * 8;
    targets[i].x       = decodeSigned(t[0], t[1]);
    targets[i].y       = decodeSigned(t[2], t[3]);
    targets[i].speed   = decodeSigned(t[4], t[5]);
    targets[i].distRes = decodeUnsigned(t[6], t[7]);
    targets[i].active  = !(targets[i].x == 0 && targets[i].y == 0 &&
                           targets[i].speed == 0 && targets[i].distRes == 0);
  }
}

bool frameHasDetection() {
  for (uint8_t i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].active) continue;
    if (targets[i].y > DETECTION_RANGE_MM) continue;
    if (REQUIRE_MOVEMENT && abs(targets[i].speed) < MIN_SPEED_CM_S) continue;
    lastDistCm = sqrtf((float)targets[i].x * targets[i].x +
                       (float)targets[i].y * targets[i].y) / 10.0f;
    lastSpeedCmS = targets[i].speed;
    return true;
  }
  return false;
}

void readRadar() {
  while (RadarSerial.available()) {
    uint8_t b = RadarSerial.read();
    if (rxIndex == 0) {
      if (b == FRAME_HEAD[matchHead]) {
        rxBuf[matchHead] = b; matchHead++;
        if (matchHead == 4) { rxIndex = 4; matchHead = 0; }
      } else {
        matchHead = (b == FRAME_HEAD[0]) ? 1 : 0;
        if (matchHead == 1) rxBuf[0] = b;
      }
      continue;
    }
    rxBuf[rxIndex++] = b;
    if (rxIndex == FRAME_LEN) {
      if (rxBuf[28] == FRAME_TAIL[0] && rxBuf[29] == FRAME_TAIL[1]) {
        parseFrame(&rxBuf[4]);
        if (frameHasDetection()) presenceCount++;
        else                     presenceCount = 0;
      }
      rxIndex = 0; matchHead = 0;
    }
  }
}

void flushRadar() {
  while (RadarSerial.available()) RadarSerial.read();
  rxIndex = 0; matchHead = 0; presenceCount = 0;
}

// ================== CÁMARA ==================
void initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM; config.pin_d1 = Y3_GPIO_NUM; config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM; config.pin_d4 = Y6_GPIO_NUM; config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM; config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM; config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM; config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM; config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM; config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  // Se inicializa al tamaño MÁXIMO para reservar buffer suficiente;
  // luego se ajusta al tamaño elegido con el sensor.
  config.frame_size = FRAMESIZE_UXGA;
  config.jpeg_quality = 10;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  if (esp_camera_init(&config) != ESP_OK) {
    Serial.println("Error inicializando cámara ❌");
    return;
  }
  applyCameraSettings();
  Serial.println("Cámara inicializada ✅");
}

void applyCameraSettings() {
  sensor_t *s = esp_camera_sensor_get();
  if (!s) return;
  s->set_framesize(s, SIZES[currentSize - 1]);
  s->set_quality(s, currentQuality);

  // Modo noche por niveles: más nivel = más claro pero más ruido
  s->set_gain_ctrl(s, 1);
  s->set_exposure_ctrl(s, 1);
  switch (nightLevel) {
    case 1:  // suave: buen equilibrio con iluminación IR externa
      s->set_gainceiling(s, (gainceiling_t)GAINCEILING_8X);
      s->set_aec2(s, 1); s->set_ae_level(s, 1); s->set_brightness(s, 0);
      break;
    case 2:  // medio
      s->set_gainceiling(s, (gainceiling_t)GAINCEILING_32X);
      s->set_aec2(s, 1); s->set_ae_level(s, 2); s->set_brightness(s, 1);
      break;
    case 3:  // máximo: solo para oscuridad casi total (mucho grano)
      s->set_gainceiling(s, (gainceiling_t)GAINCEILING_128X);
      s->set_aec2(s, 1); s->set_ae_level(s, 2); s->set_brightness(s, 2);
      break;
    default: // día
      s->set_gainceiling(s, (gainceiling_t)GAINCEILING_2X);
      s->set_aec2(s, 0); s->set_ae_level(s, 0); s->set_brightness(s, 0);
      break;
  }
  // Corrección de píxeles defectuosos (reduce los puntos de colores)
  s->set_bpc(s, nightLevel > 0 ? 1 : 0);
  s->set_wpc(s, 1);
  s->set_lenc(s, 1);
  s->set_raw_gma(s, 1);
}

// Candado: evita que el stream web y una foto de Telegram
// usen la cámara al mismo tiempo
SemaphoreHandle_t camLock;

camera_fb_t* capturePhoto() {
  if (flashEnabled) { digitalWrite(FLASH_PIN, HIGH); delay(80); }
  xSemaphoreTake(camLock, portMAX_DELAY);
  // Descarta un frame viejo del buffer y captura uno fresco
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) { esp_camera_fb_return(fb); }
  fb = esp_camera_fb_get();
  xSemaphoreGive(camLock);
  digitalWrite(FLASH_PIN, LOW);
  return fb;
}

// ================== STREAM WEB EN VIVO ==================
// Protegido con usuario/contraseña (HTTP Basic Auth).
// Usuario: admin | Contraseña: camara2026
// Para cambiarla: genera el Base64 de "usuario:contraseña" y pégalo abajo.
const char* AUTH_EXPECTED = "Basic YWRtaW46Y2FtYXJhMjAyNg==";
httpd_handle_t streamHttpd = NULL;

static bool checkAuth(httpd_req_t *req) {
  char buf[96];
  if (httpd_req_get_hdr_value_str(req, "Authorization", buf, sizeof(buf)) != ESP_OK)
    return false;
  return strcmp(buf, AUTH_EXPECTED) == 0;
}

static esp_err_t requireAuth(httpd_req_t *req) {
  httpd_resp_set_status(req, "401 Unauthorized");
  httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"ESP32-CAM\"");
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, "Autenticacion requerida", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t indexHandler(httpd_req_t *req) {
  if (!checkAuth(req)) return requireAuth(req);
  static const char PAGE[] =
    "<!DOCTYPE html><html lang='es'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32-CAM en vivo</title>"
    "<style>body{margin:0;background:#111;color:#eee;font-family:sans-serif;"
    "display:flex;flex-direction:column;align-items:center;gap:8px;padding:12px}"
    "img{max-width:100%;border-radius:8px}</style></head><body>"
    "<h3>📹 ESP32-CAM — En vivo</h3>"
    "<img src='/stream'>"
    "<small>El tamaño y calidad se cambian desde Telegram (/tamano, /calidad)</small>"
    "</body></html>";
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t streamHandler(httpd_req_t *req) {
  if (!checkAuth(req)) return requireAuth(req);
  esp_err_t res = httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  if (res != ESP_OK) return res;
  char hdr[80];
  while (true) {
    xSemaphoreTake(camLock, portMAX_DELAY);
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { xSemaphoreGive(camLock); return ESP_FAIL; }
    res = httpd_resp_send_chunk(req, "--frame\r\n", 9);
    if (res == ESP_OK) {
      int n = snprintf(hdr, sizeof(hdr),
        "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)fb->len);
      res = httpd_resp_send_chunk(req, hdr, n);
    }
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, "\r\n", 2);
    esp_camera_fb_return(fb);
    xSemaphoreGive(camLock);
    if (res != ESP_OK) break;          // el navegador cerró la página
    vTaskDelay(pdMS_TO_TICKS(100));    // ~10 fps máximo
  }
  return res;
}

void startStreamServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;
  httpd_uri_t indexUri  = { "/",       HTTP_GET, indexHandler,  NULL };
  httpd_uri_t streamUri = { "/stream", HTTP_GET, streamHandler, NULL };
  if (httpd_start(&streamHttpd, &config) == ESP_OK) {
    httpd_register_uri_handler(streamHttpd, &indexUri);
    httpd_register_uri_handler(streamHttpd, &streamUri);
    Serial.println("Stream web listo en http://" + WiFi.localIP().toString());
  }
}

// ================== ENVÍO DE FOTO A TELEGRAM ==================
// POST multipart/form-data a api.telegram.org/sendPhoto
bool sendPhotoTelegram(const String &caption) {
  if (CHAT_ID.length() == 0) return false;   // aún no hay dueño registrado
  camera_fb_t *fb = capturePhoto();
  if (!fb || fb->len == 0) {
    if (fb) esp_camera_fb_return(fb);
    bot.sendMessage(CHAT_ID, "Error capturando la foto ❌", "");
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(15000);
  if (!client.connect("api.telegram.org", 443)) {
    esp_camera_fb_return(fb);
    Serial.println("No se pudo conectar a Telegram ❌");
    return false;
  }

  String head = "--EspCamBoundary\r\n"
                "Content-Disposition: form-data; name=\"chat_id\"\r\n\r\n" +
                CHAT_ID + "\r\n";
  if (caption.length()) {
    head += "--EspCamBoundary\r\n"
            "Content-Disposition: form-data; name=\"caption\"\r\n\r\n" +
            caption + "\r\n";
  }
  head += "--EspCamBoundary\r\n"
          "Content-Disposition: form-data; name=\"photo\"; filename=\"esp32cam.jpg\"\r\n"
          "Content-Type: image/jpeg\r\n\r\n";
  String tail = "\r\n--EspCamBoundary--\r\n";

  uint32_t totalLen = head.length() + fb->len + tail.length();

  client.println("POST /bot" + BOT_TOKEN + "/sendPhoto HTTP/1.1");
  client.println("Host: api.telegram.org");
  client.println("Content-Length: " + String(totalLen));
  client.println("Content-Type: multipart/form-data; boundary=EspCamBoundary");
  client.println("Connection: close");
  client.println();
  client.print(head);

  // Envía la imagen en bloques de 1 KB
  const size_t CHUNK = 1024;
  uint8_t *buf = fb->buf;
  for (size_t sent = 0; sent < fb->len; sent += CHUNK) {
    size_t n = min(CHUNK, fb->len - sent);
    client.write(buf + sent, n);
  }
  client.print(tail);
  esp_camera_fb_return(fb);

  // Espera respuesta (solo la primera línea, suficiente para saber si fue OK)
  unsigned long t0 = millis();
  String status = "";
  while (millis() - t0 < 15000) {
    if (client.available()) { status = client.readStringUntil('\n'); break; }
    delay(50);
  }
  client.stop();
  bool ok = status.indexOf("200") > 0;
  Serial.println(ok ? "Foto enviada a Telegram ✅" : "Fallo enviando foto: " + status);
  return ok;
}

// ================== COMANDOS ==================
const char AYUDA[] =
  "📷 *Comandos disponibles:*\n\n"
  "/foto - Foto al instante\n"
  "/rafaga - 3 fotos seguidas\n"
  "/clip - 5 fotos rápidas (mini-video)\n"
  "/tamano 1-8 - Tamaño de imagen:\n"
  "  1=160x120  2=320x240\n"
  "  3=400x296  4=640x480\n"
  "  5=800x600  6=1024x768\n"
  "  7=1280x1024  8=1600x1200\n"
  "/calidad 10-63 - Calidad JPEG (10=máxima, 63=mínima)\n"
  "/radar on|off - Detección automática\n"
  "/flash on|off - Flash al capturar\n"
  "/noche off|1|2|3 - Modo poca luz (1=suave, 3=máximo)\n"
  "/estado - Ver configuración";

String estadoTexto() {
  String s = "⚙️ *Estado actual:*\n";
  s += "Tamaño: " + String(currentSize) + " (" + SIZE_NAMES[currentSize - 1] + ")\n";
  s += "Calidad JPEG: " + String(currentQuality) + " (10=mejor)\n";
  s += "Radar: " + String(radarEnabled ? "ACTIVADO ✅" : "DESACTIVADO ⛔") + "\n";
  s += "Flash: " + String(flashEnabled ? "ON" : "OFF") + "\n";
  s += "Modo noche: " + String(nightLevel == 0 ? "OFF" : ("nivel " + String(nightLevel) + " 🌙")) + "\n";
  s += "WiFi: " + WiFi.SSID() + " (" + String(WiFi.RSSI()) + " dBm)\n";
  s += "IP local: " + WiFi.localIP().toString() + "\n";
  s += "📹 En vivo (misma WiFi): http://" + WiFi.localIP().toString();
  return s;
}

void handleMessage(const String &text) {
  String cmd = text;
  String arg = "";
  int sp = text.indexOf(' ');
  if (sp > 0) { cmd = text.substring(0, sp); arg = text.substring(sp + 1); arg.trim(); }
  cmd.toLowerCase();

  if (cmd == "/start" || cmd == "/ayuda" || cmd == "/help") {
    bot.sendMessage(CHAT_ID, AYUDA, "Markdown");
  }
  else if (cmd == "/foto") {
    sendPhotoTelegram("📷 Foto solicitada");
  }
  else if (cmd == "/rafaga") {
    bot.sendMessage(CHAT_ID, "Enviando ráfaga de 3 fotos...", "");
    for (int i = 0; i < 3; i++) { sendPhotoTelegram("Ráfaga " + String(i + 1) + "/3"); delay(300); }
  }
  else if (cmd == "/clip") {
    bot.sendMessage(CHAT_ID, "🎬 Mini-clip: 5 fotos rápidas...", "");
    for (int i = 0; i < 5; i++) { sendPhotoTelegram("Clip " + String(i + 1) + "/5"); }
  }
  else if (cmd == "/tamano" || cmd == "/tamaño") {
    int n = arg.toInt();
    if (n >= 1 && n <= NUM_SIZES) {
      currentSize = n;
      applyCameraSettings();
      bot.sendMessage(CHAT_ID, "Tamaño cambiado a " + String(SIZE_NAMES[n - 1]) + " ✅", "");
    } else {
      bot.sendMessage(CHAT_ID, "Usa: /tamano 1 a 8 (1=160x120 ... 8=1600x1200)", "");
    }
  }
  else if (cmd == "/calidad") {
    int q = arg.toInt();
    if (q >= 10 && q <= 63) {
      currentQuality = q;
      applyCameraSettings();
      bot.sendMessage(CHAT_ID, "Calidad JPEG: " + String(q) + " (10=mejor, 63=peor) ✅", "");
    } else {
      bot.sendMessage(CHAT_ID, "Usa: /calidad 10 a 63 (10=máxima calidad)", "");
    }
  }
  else if (cmd == "/radar") {
    if (arg == "on")       { radarEnabled = true;  bot.sendMessage(CHAT_ID, "Radar ACTIVADO ✅ Te avisaré si detecto a alguien.", ""); }
    else if (arg == "off") { radarEnabled = false; bot.sendMessage(CHAT_ID, "Radar DESACTIVADO ⛔", ""); }
    else bot.sendMessage(CHAT_ID, "Usa: /radar on  o  /radar off", "");
  }
  else if (cmd == "/flash") {
    if (arg == "on")       { flashEnabled = true;  bot.sendMessage(CHAT_ID, "Flash ON 💡", ""); }
    else if (arg == "off") { flashEnabled = false; bot.sendMessage(CHAT_ID, "Flash OFF", ""); }
    else bot.sendMessage(CHAT_ID, "Usa: /flash on  o  /flash off", "");
  }
  else if (cmd == "/noche") {
    if (arg == "off" || arg == "0") {
      nightLevel = 0;
      applyCameraSettings();
      bot.sendMessage(CHAT_ID, "Modo noche OFF ☀️", "");
    } else if (arg == "on" || arg == "1" || arg == "2" || arg == "3") {
      nightLevel = (arg == "on") ? 2 : arg.toInt();
      applyCameraSettings();
      bot.sendMessage(CHAT_ID, "Modo noche nivel " + String(nightLevel) +
        " 🌙 (1=suave, 3=máximo). Espera ~5 s a que se ajuste.", "");
    } else bot.sendMessage(CHAT_ID, "Usa: /noche off, /noche 1, /noche 2 o /noche 3", "");
  }
  else if (cmd == "/estado") {
    bot.sendMessage(CHAT_ID, estadoTexto(), "Markdown");
  }
  else if (cmd == "/video") {
    bot.sendMessage(CHAT_ID,
      "🎥 Video real aún no disponible (requiere tarjeta SD).\n"
      "Prueba /clip para 5 fotos rápidas.", "");
  }
  else {
    bot.sendMessage(CHAT_ID, "Comando no reconocido. Envía /ayuda", "");
  }
}

void pollTelegram() {
  int n = bot.getUpdates(bot.last_message_received + 1);
  while (n) {
    for (int i = 0; i < n; i++) {
      // Primer chat que escribe = dueño (se guarda en flash)
      if (CHAT_ID.length() == 0) {
        CHAT_ID = bot.messages[i].chat_id;
        prefs.putString("chat_id", CHAT_ID);
        Serial.println("Dueño registrado: " + CHAT_ID);
        bot.sendMessage(CHAT_ID,
          "🔐 ¡Registrado! Este chat quedó como dueño de la cámara.\n\n" +
          String(AYUDA), "Markdown");
        continue;
      }
      // Seguridad: solo responde al chat del dueño
      if (bot.messages[i].chat_id != CHAT_ID) {
        bot.sendMessage(bot.messages[i].chat_id, "No autorizado ⛔", "");
        continue;
      }
      Serial.println("Comando: " + bot.messages[i].text);
      handleMessage(bot.messages[i].text);
    }
    n = bot.getUpdates(bot.last_message_received + 1);
  }
}

// ================== SETUP / LOOP ==================
void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(FLASH_PIN, OUTPUT); digitalWrite(FLASH_PIN, LOW);

  RadarSerial.setRxBufferSize(2048);
  RadarSerial.begin(RADAR_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

  WiFi.mode(WIFI_STA);
  wifiMulti.addAP(WIFI_1_SSID, WIFI_1_PASS);
  wifiMulti.addAP(WIFI_2_SSID, WIFI_2_PASS);
  Serial.println("Buscando red WiFi (TORRES o CABRERA)...");
  while (wifiMulti.run() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi conectado ✅ Red: " + WiFi.SSID() +
                 " | IP: " + WiFi.localIP().toString());

  botClient.setInsecure();   // sin validación de certificado (simplifica TLS)

  camLock = xSemaphoreCreateMutex();
  initCamera();
  startStreamServer();

  // Recupera el dueño guardado (si ya se registró alguna vez)
  prefs.begin("camara", false);
  CHAT_ID = prefs.getString("chat_id", "");

  if (CHAT_ID.length()) {
    bot.sendMessage(CHAT_ID,
      "🟢 *ESP32-CAM en línea*\n" + estadoTexto() + "\n\nEnvía /ayuda para ver comandos.",
      "Markdown");
    Serial.println("Sistema iniciado. Dueño: " + CHAT_ID);
  } else {
    Serial.println("Sistema iniciado. Esperando primer /start en Telegram para registrar dueño...");
  }
}

void loop() {
  // Reconexión WiFi si se cae (prueba ambas redes)
  if (wifiMulti.run() != WL_CONNECTED) {
    Serial.println("WiFi caído, reconectando...");
    delay(2000);
    return;
  }

  readRadar();

  // === Detección automática por radar ===
  if (radarEnabled && CHAT_ID.length() && presenceCount >= PRESENCE_FRAMES &&
      millis() - lastAutoShot >= AUTO_COOLDOWN_MS) {
    Serial.println("¡PERSONA DETECTADA POR RADAR!");
    String caption = "🚨 ¡Persona detectada! Distancia: " +
                     String(lastDistCm, 0) + " cm, velocidad: " +
                     String(lastSpeedCmS) + " cm/s";
    sendPhotoTelegram(caption);
    sendPhotoTelegram("🚨 Detección (foto 2/2)");
    lastAutoShot = millis();
    flushRadar();
  }

  // === Revisar comandos de Telegram ===
  if (millis() - lastBotPoll >= BOT_POLL_MS) {
    pollTelegram();
    lastBotPoll = millis();
    flushRadar();   // descarta frames acumulados durante el polling
  }

  delay(10);
}
