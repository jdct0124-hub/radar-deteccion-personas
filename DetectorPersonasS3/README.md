# DetectorPersonas — ESP32-S3 como unidad de visión remota

Detecta personas en las imágenes que envía **otra cámara de la red local**
(ESP32-CAM o celular) usando TinyML en el ESP32-S3. Sin Internet, sin nube.

```
ESP32-CAM / celular ──WiFi──► HTTP (JPEG o MJPEG)
                                     │
                                     ▼  ESP32-S3
                     ┌──────────────────────────────────┐
                     │ frame_source  GET → 1 frame JPEG │  (PSRAM, hasta 512 KB)
                     │ image_proc    JPEGDEC luma-only  │  reducción 1/2,1/4,1/8
                     │               → box filter 96×96 │  → int8 (gris−128)
                     │ detector      TFLM person_detect │  MobileNetV1-0.25 int8
                     │ decisión      umbral + N frames  │
                     └──────────────┬───────────────────┘
                                    ▼
                  Serial · LED RGB · GPIO · web http://detector.local
```

## Hardware

| Requisito | Valor |
|---|---|
| Placa | ESP32-S3 **con PSRAM** (la tuya: 8 MB OPI, 16 MB flash) |
| RAM interna usada | ~136 KB arena TFLM + ~30 KB decoder + WiFi/web |
| PSRAM usada | ~1,3 MB (buffers JPEG ×2 + imagen decodificada) |
| Flash | ~1,4 MB de programa (300 KB son el modelo) |

**Medido en la placa (ESP32-S3 @ 240 MHz, core 3.3.11, fotos 320×240/320×320 por WiFi):**

| Etapa | Tiempo |
|---|---|
| Descarga del JPEG (foto, 7-20 KB) | 25-50 ms (MJPEG: 100-300 ms, espera al siguiente frame) |
| Decodificación JPEGDEC (luma, 1/2) + reducción a 96×96 | 18-30 ms (640×480 a 1/4: ~40 ms) |
| **Inferencia con ESP-NN** | **55 ms** (arena en RAM interna) / **74 ms** (arena en PSRAM, por defecto) |
| Inferencia sin ESP-NN (kernels de referencia) | 4 186 ms — por eso el paso 3b es obligatorio |
| Ciclo completo | ~130-200 ms → hasta **~7 FPS** con intervalo 100 ms |
| RAM interna libre en marcha | ~190 KB (arena en PSRAM) / ~50 KB (arena interna) |

Puntuaciones del modelo con las imágenes de `tools/test_images`: personas 84-95 %, paisaje 18 %,
paisaje con gente diminuta 55 %, pug envuelto en una manta 72 % (falso positivo: en 96×96 en gris
parece una persona sentada). Umbral por defecto 70 % + 2 frames consecutivos.

Sin PSRAM el proyecto arranca pero hay que bajar `MAX_JPEG_BYTES` a 64 KB
y `MAX_DECODED_PIXELS` a 320×240 en `config.h`.

## Instalación

### 1. Core y placa (Arduino IDE)
- **esp32 by Espressif 3.3.x** (probado con 3.3.11).
- Tools → Board: *ESP32S3 Dev Module*
- **PSRAM: OPI PSRAM** · **Flash Size: 16MB** · Partition Scheme: cualquiera con app ≥ 2 MB
  (p. ej. *16M Flash (3MB APP/9.9MB FATFS)*)
- **USB CDC On Boot: Disabled** (tu Serial sale por UART0 / COM16)

### 2. Librerías (Library Manager)
| Librería | Versión | Para qué |
|---|---|---|
| **JPEGDEC** (Larry Bank) | 1.8.x | decodificar JPEG con reducción y salida gris |
| **TensorFlowLite_ESP32** (TANAKA Masayuki) | 1.0.0 | runtime TFLM + modelo `person_detect` |

### 3. Preparar TensorFlowLite_ESP32 (obligatorio)

> **Atajo:** en este PC la librería **ya está parcheada y con ESP-NN**. Para otro PC,
> lo más sencillo es instalar el ZIP ya preparado `tools/TensorFlowLite_ESP32-1.0.0-espnn.zip`
> (Sketch → Include Library → Add .ZIP Library) y saltarte 3a y 3b.

#### 3a. Parche de compatibilidad con el core 3.x
La librería es de 2022 y no compila tal cual con GCC 14 / IDF 5:

```powershell
powershell -ExecutionPolicy Bypass -File tools\patch_tflite_lib.ps1
```
Qué hace (idempotente):
1. `third_party/flatbuffers/stl_emulation.h`: `count_` deja de ser `const` y
   `operator=` devuelve `*this` (mismo arreglo que flatbuffers upstream).
2. `micro/compatibility.h`: `TF_LITE_REMOVE_VIRTUAL_DELETE` declara el
   `operator delete` público (GCC 14 exige que sea accesible para `new (buf) T()`).
3. Mueve `src/screen` y `src/bus` (drivers LCD del ejemplo ESP-EYE, no se usan)
   a `extras/`, que Arduino no compila.

#### 3b. Kernels ESP-NN (de 4,2 s a 0,06 s por inferencia)
La librería de Arduino **no incluye ESP-NN** (la carpeta `kernels/esp_nn` solo trae un
README): usa los kernels de referencia de TFLM y `person_detect` tarda **4,2 s**. El script
descarga de GitHub esp-tflite-micro en el commit exacto del que deriva la librería
(`ecad84cb`, sus kernels son idénticos byte a byte) y esp-nn en el commit de su submódulo
(`c51cf5bc`), y los integra:

```powershell
python tools\add_espnn_to_tflite_lib.py
```
- Copia esp-nn aplanado en `src/esp-nn/` (asm Xtensa para S3 + C genérico), con
  `CONFIG_NN_OPTIMIZED` activado y los `.S` protegidos por `CONFIG_IDF_TARGET_ESP32S3`.
- Sustituye `kernels/{conv,depthwise_conv,pooling,fully_connected,add,mul,softmax}.cpp`
  por las versiones `esp_nn` (originales en `extras/reference_kernels/`).
- Arregla dos detalles que GCC 14 rechaza (inicializadores designados mezclados y un `.S`
  que se ensamblaba dos veces).

### 4. Configurar y flashear
1. Edita `config.h`: `WIFI_SSID`/`WIFI_PASS` (o déjalos vacíos para reutilizar la red
   guardada en NVS por el Asistente de Voz en esta misma placa) y `DEFAULT_CAMERA_URL`.
2. Compila y sube. **La primera compilación tarda 20-30 min** en este PC: arduino-cli
   preprocesa uno a uno los ~300 archivos de TFLM para detectar dependencias (la carpeta
   está en OneDrive y Defender analiza cada invocación). Las siguientes tardan 1-3 min.
3. Abre el monitor serie a 115200.

Con arduino-cli (lo que se usó para verificar):
```
arduino-cli compile --fqbn "esp32:esp32:esp32s3:PSRAM=opi,CDCOnBoot=default,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" DetectorPersonas
arduino-cli upload -p COM16 --fqbn "esp32:esp32:esp32s3:PSRAM=opi,CDCOnBoot=default,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB" DetectorPersonas
```

## Fuentes de vídeo compatibles

| Fuente | URL foto (recomendada) | URL MJPEG |
|---|---|---|
| ESP32-CAM (ejemplo *CameraWebServer*) | `http://IP/capture` | `http://IP:81/stream` |
| Android **IP Webcam** | `http://IP:8080/shot.jpg` | `http://IP:8080/video` |
| **DroidCam** | `http://IP:4747/cam/1/frame.jpg` | `http://IP:4747/video` |
| PC (cámara falsa incluida) | `http://IP:8080/capture` | `http://IP:8080/stream` |

Recomendaciones para la cámara:
- **Resolución 320×240 (QVGA) o 640×480 (VGA)**. Más resolución no mejora la
  detección (el modelo ve 96×96) y solo añade tiempo de descarga/decodificación.
- Calidad JPEG media (ESP32-CAM: `quality` 10-15). Frames de 10-40 KB.
- **JPEG baseline**. JPEGDEC no decodifica JPEG *progresivo* (ESP32-CAM e
  IP Webcam siempre generan baseline; algunas apps de escritorio no).
- En IP Webcam desactiva la autenticación o usa `http://usuario:clave@IP:8080/shot.jpg`.

### ¿Foto o stream MJPEG?
Ambas funcionan. El firmware **siempre pide un frame por ciclo**: abre la conexión,
lee un JPEG y la cierra. En modo MJPEG lee la primera parte del stream y corta.
La URL de foto es más ligera para la cámara (no queda un stream abierto entre
frames), por eso es la recomendada. El stream MJPEG es útil cuando la fuente no
ofrece foto individual.

## Probar sin cámara: `tools/fake_camera.js` / `.py`

```powershell
cd tools
node fake_camera.js              # sirve tools\test_images\*.jpg en el puerto 8080
python fake_camera.py            # version Python equivalente
```
Imprime la URL a poner en el ESP32 (`http://<ip-del-pc>:8080/capture`). Rota entre
las imágenes (personas, paisaje, perro…) en cada petición; `http://<ip-del-pc>:8080/`
permite fijar una. **Firewall de Windows:** en este PC `python.exe` (Python312) está
*bloqueado* para conexiones entrantes y `node.exe` está permitido; por eso la versión
Node es la que se usó en las pruebas. Si el ESP32 dice `connection refused`, es el
firewall del PC, no el código.

## Interfaz web

`http://detector.local/` o `http://<IP-del-ESP32>/`

- Estado: WiFi, IP, RSSI, cámara (tipo, resolución, tamaño), FPS, tiempos de descarga/
  decodificación/inferencia, confianza, contadores, memoria (heap, PSRAM, arena TFLM).
- Configuración en caliente (persistida en NVS): URL de la cámara, intervalo, umbral,
  activar/desactivar.
- Vista previa del último frame y de la imagen 96×96 que ve el modelo.

API: `GET /api/status` (JSON), `POST /api/config` (`url`, `interval`, `threshold`,
`enabled`), `POST /api/reset`, `GET /frame.jpg`, `GET /model_input.bmp`.

## Salida serie

```
=== DetectorPersonas ESP32-S3 ===
[sys] chip ESP32-S3 rev 2, 2 nucleos @ 240 MHz, flash 16 MB, PSRAM 8192 KB
[cfg] camara=http://192.168.1.50/capture  intervalo=500 ms  umbral=60%  deteccion=ON
[img] decoder listo (JPEGDEC 30432 bytes, buffer gris 300 KB)
[tflm] modelo person_detect cargado: 300568 bytes en flash, entrada 96x96x1
[tflm] arena 136 KB en RAM interna, usados 117 KB
WiFi connected: IP 192.168.1.80  RSSI -52 dBm
[web] servidor en http://192.168.1.80:80/
Camera stream connected (image/jpeg, 14212 bytes)
Frame received: 320x240 13 KB (1/2 -> 160x120)  fetch 92 ms  decode 14 ms
Inference: 612 ms
Person: 91%   FPS: 1.35   heap 198 KB  psram 6912 KB
PERSON DETECTED
```

## Eventos
- **Serial**: `PERSON DETECTED` en cada frame con persona (tras el filtro de
  `DETECTION_HOLD_FRAMES` frames consecutivos).
- **LED RGB** (GPIO 48): azul tenue = vigilando · verde = persona · rojo = sin cámara ·
  apagado = detección desactivada.
- **GPIO** (`EVENT_PIN` en `config.h`, desactivado por defecto): HIGH mientras hay persona
  y `EVENT_PIN_HOLD_MS` después (para un relé, buzzer, etc.).
- Para MQTT/HTTP/Telegram: añade la llamada donde se incrementa `st.detections`
  en `DetectorPersonas.ino` (es el único punto de "nuevo evento").

## Ajustes útiles (`config.h`)
| Constante | Efecto |
|---|---|
| `DETECTION_HOLD_FRAMES` | 2 por defecto: evita falsos positivos de un frame aislado |
| `CROP_CENTER_SQUARE` | 1 = recorta el centro (mejor si la persona siempre está centrada); 0 = usa todo el encuadre |
| `HTTP_TIMEOUT_MS` | sube a 6000-8000 si la cámara va por WiFi débil |
| `MAX_JPEG_BYTES` | 512 KB admite hasta ~1280×720 de un celular |

## Estructura
```
DetectorPersonas.ino   setup/loop, WiFi, tarea de vision (core 1), eventos
config.h               constantes de compilacion
settings.*             ajustes en caliente + NVS (copias bajo mutex)
stats.*                estadisticas compartidas (un escritor, N lectores)
frame_source.*         HTTP GET -> un JPEG (foto o primer frame MJPEG)
image_proc.*           JPEGDEC -> gris reducido -> 96x96 -> int8
detector.*             TensorFlow Lite Micro (person_detect)
frame_store.*          copia del ultimo frame para la web
web_ui.* / web_page.h  servidor web + pagina embebida
person_detect_model_data.*  modelo (300 KB, flash)
tools/                 patch_tflite_lib.ps1, add_espnn_to_tflite_lib.py,
                       TensorFlowLite_ESP32-1.0.0-espnn.zip (libreria lista),
                       fake_camera.js/.py, test_images/, serial_read.py, screenshot_web.js
docs/                  capturas de la web (web_desktop.png, web_mobile.png)
```

## Limitaciones conocidas
- **Inferencia 55-75 ms** gracias a ESP-NN; sin el paso 3b son 4,2 s (inutilizable).
  El techo real son ~7 FPS (descarga + decodificación + inferencia ≈ 130-200 ms).
- El modelo clasifica **presencia** (persona / sin persona) en todo el encuadre; no da
  posición ni cuenta personas. Personas muy pequeñas (< 15 % del alto) se pierden.
- Solo HTTP en claro (sin HTTPS) y JPEG baseline.
- Un frame por petición: no se consume el stream de forma continua (por diseño).
