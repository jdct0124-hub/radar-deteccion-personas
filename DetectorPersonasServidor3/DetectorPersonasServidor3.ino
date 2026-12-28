#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "esp_camera.h"

// ================== CONFIGURACIÓN ==================
const char* ssid = "TU_WIFI";
const char* password = "TU_PASSWORD";
const char* serverUrl = "https://esp32-person-detector.onrender.com/detect";

const unsigned long KEEP_ALIVE_INTERVAL = 13 * 60 * 1000;  // 13 minutos

// ================== RADAR HLK-LD2450 ==================
// Conexión en la ESP32-CAM:
//   Radar VCC -> 5V | Radar GND -> GND
//   Radar TX  -> GPIO 13 (el pin que usaba el PIR)
//   Radar RX  -> sin conectar (solo leemos, no configuramos)
// OJO: GPIO 21/22 NO se pueden usar aquí, los ocupa la cámara.
#define RADAR_RX_PIN 13
#define RADAR_TX_PIN -1                   // no se usa
const uint32_t RADAR_BAUD = 256000;
HardwareSerial RadarSerial(2);

// Protocolo: AA FF 03 00 | 3x(Xi16,Yi16,Vi16,distU16) | 55 CC
const uint8_t FRAME_HEAD[4] = {0xAA, 0xFF, 0x03, 0x00};
const uint8_t FRAME_TAIL[2] = {0x55, 0xCC};
const size_t  FRAME_LEN     = 30;
const uint8_t MAX_TARGETS   = 3;

// Criterios de detección
const int  DETECTION_RANGE_MM = 4000;  // distancia frontal máxima para disparar (4 m)
const bool REQUIRE_MOVEMENT   = true;  // true = solo dispara si el objetivo se mueve (como el PIR)
const int  MIN_SPEED_CM_S     = 5;     // velocidad mínima para considerarlo "en movimiento"
const int  PRESENCE_FRAMES    = 3;     // frames seguidos con detección antes de disparar (anti-falsos)

struct Target {
  int16_t  x, y, speed;
  uint16_t distRes;
  bool     active;
};
Target targets[MAX_TARGETS];

uint8_t rxBuf[FRAME_LEN];
size_t  rxIndex   = 0;
uint8_t matchHead = 0;
int     presenceCount = 0;   // frames consecutivos con detección válida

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

// ================== BASE64 ==================
static const char b64chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int b64_enc_len(int plainLen) { return ((plainLen + 2) / 3) * 4 + 1; }

void b64_encode(char* output, const uint8_t* input, int inputLen) {
  int i = 0, j = 0;
  uint8_t a3[3], a4[4];
  while (inputLen--) {
    a3[i++] = *input++;
    if (i == 3) {
      a4[0] = (a3[0] & 0xFC) >> 2;
      a4[1] = ((a3[0] & 0x03) << 4) + ((a3[1] & 0xF0) >> 4);
      a4[2] = ((a3[1] & 0x0F) << 2) + ((a3[2] & 0xC0) >> 6);
      a4[3] = a3[2] & 0x3F;
      for (i = 0; i < 4; i++) output[j++] = b64chars[a4[i]];
      i = 0;
    }
  }
  if (i > 0) {
    for (int k = i; k < 3; k++) a3[k] = 0;
    a4[0] = (a3[0] & 0xFC) >> 2; a4[1] = ((a3[0] & 0x03) << 4) + ((a3[1] & 0xF0) >> 4);
    a4[2] = ((a3[1] & 0x0F) << 2) + ((a3[2] & 0xC0) >> 6); a4[3] = a3[2] & 0x3F;
    for (int k = 0; k < i + 1; k++) output[j++] = b64chars[a4[k]];
    while (i++ < 3) output[j++] = '=';
  }
  output[j] = '\0';
}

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

// Devuelve true si algún objetivo cumple los criterios de detección
bool frameHasDetection() {
  for (uint8_t i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].active) continue;
    if (targets[i].y > DETECTION_RANGE_MM) continue;
    if (REQUIRE_MOVEMENT && abs(targets[i].speed) < MIN_SPEED_CM_S) continue;
    return true;
  }
  return false;
}

// Drena el UART; actualiza presenceCount por cada frame válido recibido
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

// Vacía el buffer del radar y resetea el estado (tras enviar fotos)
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
  config.frame_size = FRAMESIZE_VGA;
  config.jpeg_quality = 12;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;

  if (esp_camera_init(&config) != ESP_OK) {
    Serial.println("Error inicializando cámara ❌");
    return;
  }
  Serial.println("Cámara inicializada ✅");
}

void captureAndSend() {
  Serial.println("\nCapturando foto...");

  digitalWrite(4, HIGH);
  delay(80);
  camera_fb_t * fb = esp_camera_fb_get();
  digitalWrite(4, LOW);

  if (!fb || fb->len == 0) {
    Serial.println("Error capturando foto ❌");
    if (fb) esp_camera_fb_return(fb);
    return;
  }

  int index = fb->len;
  char* encoded = (char*) malloc(b64_enc_len(index) + 1);
  if (!encoded) {
    Serial.println("Sin memoria para Base64 ❌");
    esp_camera_fb_return(fb);
    return;
  }

  b64_encode(encoded, fb->buf, index);
  esp_camera_fb_return(fb);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http2;
  http2.begin(client, serverUrl);
  http2.addHeader("Content-Type", "application/json");
  http2.setTimeout(60000);

  String jsonPayload = "{\"image\":\"" + String(encoded) + "\"}";
  free(encoded);

  int code = http2.POST(jsonPayload);
  Serial.print("Respuesta servidor: ");
  Serial.println(code > 0 ? http2.getString() : http2.errorToString(code));
  http2.end();
}

// ================== SETUP ==================
void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(4, OUTPUT); digitalWrite(4, LOW);   // Flash

  // Radar LD2450 por UART2 (solo RX). Buffer grande: mientras se
  // envían fotos (bloqueante) el radar sigue emitiendo frames.
  RadarSerial.setRxBufferSize(2048);
  RadarSerial.begin(RADAR_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi conectado ✅");

  initCamera();
  Serial.println("Sistema iniciado. Esperando detección del radar o keep-alive...");
}

unsigned long lastSendTime = 0;

void loop() {
  unsigned long now = millis();
  readRadar();

  // === MODO DETECCIÓN: 3 fotos en ráfaga ===
  if (presenceCount >= PRESENCE_FRAMES) {
    Serial.println("¡PERSONA DETECTADA POR RADAR! Enviando ráfaga de 3 fotos...");
    for (int i = 0; i < 3; i++) {
      captureAndSend();
      if (i < 2) delay(700);   // Pequeña pausa entre fotos
    }
    lastSendTime = millis();
    delay(3000);   // Evita que dispare muchas veces seguidas
    flushRadar();  // Descarta frames acumulados durante el envío
  }

  // === MODO KEEP-ALIVE: cada 13 minutos ===
  else if (now - lastSendTime >= KEEP_ALIVE_INTERVAL) {
    Serial.println("Enviando foto keep-alive: \"No te duermas pequeño\"");
    captureAndSend();
    lastSendTime = millis();
    flushRadar();
  }

  // Comando manual 't' (para pruebas)
  if (Serial.available()) {
    if (Serial.read() == 't') {
      Serial.println("Captura manual...");
      captureAndSend();
      lastSendTime = millis();
      flushRadar();
    }
  }

  delay(10); // Pausa corta: el radar emite frames continuamente
}
