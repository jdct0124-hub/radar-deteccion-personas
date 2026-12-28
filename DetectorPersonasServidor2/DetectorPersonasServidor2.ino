#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

const char* ssid = "TU_WIFI";
const char* password = "TU_PASSWORD";
const char* cameraUrl = "http://192.168.1.108:8080/photo.jpg";
const char* serverUrl = "https://esp32-person-detector.onrender.com/detect";

// === BASE64 PROPIO SIN LIBRERÍA EXTERNA ===
static const char b64chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int b64_enc_len(int plainLen) {
  return ((plainLen + 2) / 3) * 4 + 1;
}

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
    a4[0] = (a3[0] & 0xFC) >> 2;
    a4[1] = ((a3[0] & 0x03) << 4) + ((a3[1] & 0xF0) >> 4);
    a4[2] = ((a3[1] & 0x0F) << 2) + ((a3[2] & 0xC0) >> 6);
    a4[3] = a3[2] & 0x3F;
    for (int k = 0; k < i + 1; k++) output[j++] = b64chars[a4[k]];
    while (i++ < 3) output[j++] = '=';
  }

  output[j] = '\0';
}
// === FIN BASE64 ===

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.begin(ssid, password);
  Serial.println("Conectando a WiFi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi conectado ✅");
  Serial.println("Escribe 't' para tomar foto desde el celular");
}

void loop() {
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == 't') {

      Serial.print("Heap libre: ");
      Serial.println(ESP.getFreeHeap());
      Serial.print("Bloque contiguo más grande: ");
      Serial.println(ESP.getMaxAllocHeap());

      Serial.println("\nDescargando imagen del celular...");
      HTTPClient http;
      http.begin(cameraUrl);
      int httpCode = http.GET();

      if (httpCode == 200) {
        WiFiClient* stream = http.getStreamPtr();
        const int maxSize = 50000;
        uint8_t* buffer = (uint8_t*) malloc(maxSize);

        if (!buffer) {
          Serial.println("No hay memoria para buffer ❌");
          http.end();
          return;
        }

        int index = 0;
        unsigned long timeout = millis();
        while (http.connected() && (millis() - timeout < 8000)) {
          while (stream->available()) {
            if (index >= maxSize) {
              Serial.println("Imagen demasiado grande ❌");
              free(buffer);
              http.end();
              return;
            }
            buffer[index++] = stream->read();
            timeout = millis();
          }
        }
        http.end();

        Serial.print("Imagen descargada. Bytes: ");
        Serial.println(index);

        if (index == 0) {
          Serial.println("Imagen vacía ❌");
          free(buffer);
          return;
        }

        Serial.print("Heap libre antes de Base64: ");
        Serial.println(ESP.getFreeHeap());
        Serial.print("Bloque contiguo antes de Base64: ");
        Serial.println(ESP.getMaxAllocHeap());

        Serial.println("Convirtiendo a Base64...");
        int encodedLen = b64_enc_len(index);
        Serial.print("Longitud esperada Base64: ");
        Serial.println(encodedLen);

        if (encodedLen == 0) {
          Serial.println("b64_enc_len retornó 0 ❌");
          free(buffer);
          return;
        }

        if ((int)ESP.getMaxAllocHeap() < encodedLen + 1) {
          Serial.println("No hay bloque contiguo suficiente para Base64 ❌");
          Serial.print("Necesario: ");
          Serial.print(encodedLen + 1);
          Serial.print(" | Disponible contiguo: ");
          Serial.println(ESP.getMaxAllocHeap());
          free(buffer);
          return;
        }

        char* encoded = (char*) malloc(encodedLen + 1);
        if (!encoded) {
          Serial.println("malloc para Base64 falló ❌");
          free(buffer);
          return;
        }

        b64_encode(encoded, buffer, index);

        free(buffer); // liberar buffer inmediatamente

        size_t realLen = strlen(encoded);
        Serial.print("Longitud Base64 real: ");
        Serial.println(realLen);

        if (realLen == 0) {
          Serial.println("Base64 vacío tras codificar ❌");
          free(encoded);
          return;
        }

        // Imprimir Base64 solo si hay heap suficiente
        if (ESP.getFreeHeap() > 10000) {
          Serial.println("--- BASE64 START ---");
          Serial.println(encoded);
          Serial.println("--- BASE64 END ---");
        } else {
          Serial.println("Poca memoria, omitiendo impresión de Base64");
        }

        Serial.print("Heap libre antes de enviar: ");
        Serial.println(ESP.getFreeHeap());
        Serial.println("Enviando al servidor YOLO...");

        WiFiClientSecure client;
        client.setInsecure();
        HTTPClient http2;
        http2.begin(client, serverUrl);
        http2.addHeader("Content-Type", "application/json");
        http2.setTimeout(60000);

        size_t jsonLen = 11 + realLen + 2;
        Serial.print("Tamaño JSON a enviar: ");
        Serial.println(jsonLen);

        if (ESP.getMaxAllocHeap() < jsonLen + 1) {
          Serial.println("No hay memoria para construir JSON ❌");
          free(encoded);
          http2.end();
          return;
        }

        String jsonPayload = "{\"image\":\"";
        jsonPayload += encoded;
        jsonPayload += "\"}";

        free(encoded); // liberar antes del POST

        int responseCode = http2.POST(jsonPayload);
        Serial.print("HTTP Response: ");
        Serial.println(responseCode);

        if (responseCode > 0) {
          String response = http2.getString();
          Serial.println("Respuesta del servidor:");
          Serial.println(response);
        } else {
          Serial.print("Error enviando al servidor ❌: ");
          Serial.println(http2.errorToString(responseCode));
        }

        http2.end();

      } else {
        Serial.print("Error descargando imagen ❌ Código: ");
        Serial.println(httpCode);
      }

      Serial.print("Heap libre al finalizar: ");
      Serial.println(ESP.getFreeHeap());
      Serial.println("\nListo. Puedes presionar 't' otra vez.");
    }
  }
}
