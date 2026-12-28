# Radar de detección de personas (HLK-LD2450 / LD2410C + ESP32)

Colección de firmwares para detectar personas con radares mmWave de Hi-Link y
mostrar o enviar el resultado: página web, pantalla táctil, foto por Telegram o
detección por visión con TinyML.

Cada carpeta es un sketch independiente de Arduino IDE.

| Carpeta | Placa | Qué hace |
|---|---|---|
| [`ld2450_radar_web`](ld2450_radar_web) | ESP32 | El ESP32 crea su propio WiFi (`LD2450-Radar`) y sirve una página que dibuja hasta 3 objetivos en un radar en tiempo real. El ESP32 solo entrega JSON en `/data`; el navegador dibuja. |
| [`ld2450_radar_screen`](ld2450_radar_screen) | ESP32-S3 + TFT ILI9341 táctil | Interfaz local en pantalla de 320×240 que comparte estado con la web anterior. Ver su [README](ld2450_radar_screen/README.md) y [conexiones](ld2450_radar_screen/CONEXIONES_S3.md). |
| [`ld2410c_dashboard_config`](ld2410c_dashboard_config) | ESP32 + LD2410C | Dashboard web con la energía por puerta de distancia y configuración de sensibilidad, rango y tiempo del sensor desde el navegador. |
| [`DetectorRadarTelegram`](DetectorRadarTelegram) | ESP32-CAM + LD2450 | Al detectar una persona envía una foto a Telegram. Comandos `/foto`, `/rafaga`, `/clip`, `/radar on\|off`, `/flash`, `/estado`. El primer chat que escribe al bot queda como dueño. |
| [`DetectorPersonasServidor2`](DetectorPersonasServidor2) | ESP32 | Toma una foto de una cámara IP de la red y la envía en Base64 a un servidor de detección (Render). |
| [`DetectorPersonasServidor3`](DetectorPersonasServidor3) | ESP32-CAM + LD2450 | El radar dispara la cámara y la foto se envía al servidor de detección; mantiene el servidor despierto cada 13 min. |
| [`DetectorPersonasS3`](DetectorPersonasS3) | ESP32-S3 | Detección de personas **sin Internet** con TinyML sobre imágenes que envía otra cámara de la red. Ver su [README](DetectorPersonasS3/README.md). |

## Conexión del radar

```
HLK-LD2450 / LD2410C        ESP32
  VCC  ───────────────────  5V
  GND  ───────────────────  GND
  TX   ───────────────────  GPIO21 (RX2)   ← en la ESP32-CAM: GPIO13
  RX   ───────────────────  GPIO22 (TX2)   ← solo si hay que configurar el sensor
```

- El LD2450 transmite a **256000 baudios**, tramas de 30 bytes
  (`AA FF 03 00 … 55 CC`) con X, Y, velocidad y distancia de hasta 3 objetivos.
- En la ESP32-CAM, GPIO21/22 los usa la cámara; por eso el radar va a GPIO13.
- Mide el nivel de TX del radar: si en reposo da 5 V, usa un divisor de tensión.

## Configuración

Los sketches que se conectan a tu WiFi o a Telegram traen marcadores
(`TU_WIFI`, `TU_PASSWORD`, `TU_BOT_TOKEN`). Reemplázalos antes de compilar y
**no subas tus valores reales** al repositorio.

Para el bot de Telegram: crea uno con [@BotFather](https://t.me/BotFather),
pega el token en `BOT_TOKEN` y envía `/start` al bot desde tu cuenta.

## Librerías

- Core ESP32 para Arduino (WiFi, WebServer, HTTPClient, esp_camera)
- [UniversalTelegramBot](https://github.com/witnessmenow/Universal-Arduino-Telegram-Bot) (solo `DetectorRadarTelegram`)
