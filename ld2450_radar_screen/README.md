# LD2450 HMI — ESP32-S3 + HLK-LD2450 + TFT ILI9341

HMI local en una TFT de 320×240 con táctil para el radar HLK-LD2450. La
interfaz web de `../ld2450_radar_web` se conserva: misma AP, misma página y
mismo `/data`. La TFT y la web leen el **mismo estado interno**.

> El ESP32-S3 no dibuja una web en una pantalla pequeña: ejecuta una HMI
> nativa hecha para el hardware.

## Arquitectura

```
                 ┌──────────── core 1 ─────────────┐  ┌──────── core 0 ────────┐
 LD2450 ─UART1─► │ RadarTask (prio 5)              │  │ NetTask (prio 2)       │
 256000 8N1      │  Parser → RadarTracker          │  │  WiFi AP + WebServer   │
 GPIO17/18       │        → RadarModel ◄──snapshot─┼──┤  /  /data  /api/*      │
                 │ loopTask = UI (prio 1)          │  └───────────┬────────────┘
                 │  Ui → Screens → RadarRenderer   │              │
                 │       → FrameCanvas (PSRAM)     │      Settings (RAM + NVS)
 ILI9341+XPT2046◄┤  SPI 40 MHz / 2 MHz             │◄─────────────┘
                 └─────────────────────────────────┘
```

| Capa | Módulo | Responsabilidad |
|---|---|---|
| Adquisición | `radar/RadarTask` | Dueño único de la UART. Lee, parsea, ejecuta comandos de una cola, recupera la UART tras 5 s sin datos |
| Protocolo | `radar/Ld2450Protocol` | Tramas de datos/ACK, signo del LD2450, resincronización. Sin Arduino: se prueba en el PC |
| Procesamiento | `radar/RadarTracker` | EMA, reinicio por salto, retención de objetivos perdidos, estela. Puro, se prueba en el PC |
| Estado | `radar/RadarModel` | Estado publicado; los lectores reciben una copia (`snapshot`) bajo un spinlock |
| Configuración | `storage/Settings` + `SettingsData` | Ajustes en RAM, guardado explícito en NVS con magic/versión/checksum |
| Presentación | `display/*`, `ui/*` | TFT, táctil, framebuffer, pantallas |
| Comunicación | `net/NetTask` | AP + endpoints. La web cambia ajustes con las mismas funciones que la TFT |
| Sistema | `system/SystemState`, `app/App` | Arranque, estado de componentes, métricas |

La TFT **no** pasa por HTTP: llama directamente a `radarModel::snapshot()` y
`settings::set()`. Si cambias el alcance en la web, la TFT lo redibuja en su
siguiente fotograma, y al revés (llega a la web en `max_range` de `/data`).

## Pinout verificado

Fuente: `CONEXIONES_S3.md` (= `src/config.h` de Calculadora_S3, el mismo
módulo) para TFT/táctil/SD; GPIO17/18 del radar elegidos el 2026-10-03.

| Señal | GPIO | Nota |
|---|---|---|
| SPI SCK / MOSI / MISO | 12 / 11 / 13 | compartido TFT + táctil + SD |
| TFT CS / DC / RST | 10 / 14 / 9 | LED del módulo a 3V3 fijo (sin control de brillo) |
| Táctil T_CS | 15 | T_IRQ (16) cableado pero no se lee |
| microSD CS | 21 | sin uso; se pone en alto al arrancar |
| LD2450 TX → ESP RX | **17** | |
| ESP TX → LD2450 RX | **18** | necesario para modo, versión, Bluetooth, reinicio |
| LD2450 VCC | 5 V | según Hi-Link el nivel de UART es 3,3 V; **mídelo** antes de conectarlo (el sketch original ya avisaba) |

| LED RGB integrado (WS2812) | 48 | `PIN_RGB_LED` del core; rojo = se acerca, verde = se aleja, amarillo = quieto (objetivo más cercano, ±5 cm/s = quieto) |

Ningún pin cae en las zonas prohibidas del N16R8 (26–37, 19/20, 43/44, 0/3/45/46).

## Pantallas

- **HOME**: estado del radar (Hz reales), objetivos, WiFi y clientes, IP, heap,
  uptime, y 4 accesos grandes.
- **RADAR**: abanico ±60° con anillos por metro, puntos de color según la
  velocidad radial (rojo se acerca, verde se aleja, amarillo quieto, como en
  la web), estela y tabla de 3 filas (X, Y, distancia, velocidad, estado).
  Si tocas el radar, pasa a pantalla completa.
- **PANTALLA COMPLETA**: solo el radar en 320×240 (radio de 180 px). Si tocas
  en cualquier sitio, vuelve. El único texto que puede salir es
  `RADAR: SIN DATOS`, porque un radar congelado sin aviso parecería vacío.
- **AJUSTES › BÁSICA**: alcance 2–6 m, suavizado OFF/BAJO/MEDIO/ALTO,
  retención 0–2000 ms, estelas, etiquetas. Botones GUARDAR / DESCARTAR.
- **AJUSTES › AVANZADA**: espejo X, WiFi AP, modo del radar (uno/multi),
  Bluetooth del radar, reiniciar radar, calibrar táctil, valores por defecto.
- **DIAGNÓSTICO**: tramas/s, tramas buenas y malas, bytes descartados, errores
  y reaperturas de la UART, edad de la última trama, firmware y modo del
  LD2450, heap interno (libre, mínimo, mayor bloque), PSRAM, pila libre por
  tarea, FPS y tiempo de render medio y máximo, motivo del último reset.

Sin táctil, se navega desde el monitor serie a 115200: `h` home, `r` radar,
`f` pantalla completa, `c` ajustes, `d` diagnóstico, `b` atrás, `s` estado
(lo mismo que DIAGNÓSTICO), `x` simulación, `q` consulta firmware y modo del radar, `k` calibración del táctil (5 puntos), `p` sonda de cableado (mide GPIO17/18 y barre los GPIO libres buscando la señal del radar), `?` ayuda.

**Simulación (`x`)**: 3 objetivos sintéticos a ~20 Hz inyectados en el mismo
modelo, para probar TFT y web sin el LD2450. Mientras está activa: `R:SIM` en
la barra, aviso `SIMULACION` en el radar y `[SIMULACION]` en `s`. No se guarda:
un reinicio la apaga.

## Rendimiento (medido en placa, 2026-10-03)

| Métrica | Valor |
|---|---|
| Flash | 1000 KB de 3 MB (31 %) |
| RAM estática | 50 KB de 320 KB (15 %) |
| Heap interno libre / mínimo | 238 KB / 238 KB (estable tras 175 cambios de pantalla) |
| PSRAM | 2 × 150 KB (framebuffer + fondo), 7,7 MB libres |
| Tramas del LD2450 | **19–20 /s** (la ficha dice 10), 0 tramas malas |
| FPS del radar en la TFT | 19 (sigue a los datos; tope configurado 30) |
| Render RADAR / COMPLETA, 1 objetivo real | 1,7 / 1,8 ms por fotograma |
| Render RADAR / COMPLETA, 3 objetivos simulados | 4,8 / 5,8 ms (sin copia de fondo eran 15,4 / 20,5) |
| Reenvío completo del panel | ~36 ms (solo al entrar en la vista o al cambiar el fondo) |
| Pila libre radar / net / UI | 2,4 / 3,6 / 5,4 KB de 4 / 6 / 8 KB |

## Checklist de validación en placa

- [ ] La TFT inicializa (`Pantalla ILI9341 OK (0x94)` en el arranque)
- [ ] PSRAM 8192 KB y framebuffer en PSRAM
- [ ] Radar inicializa (`Radar LD2450 OK`); DIAG muestra unos 19-20 Hz (medido)
- [ ] La UART recibe: en DIAG las tramas OK suben y las malas se quedan en 0
- [ ] Los objetivos aparecen y siguen a una persona
- [ ] Desaparecen al salir del campo, tras el tiempo de retención y sin parpadeo
- [ ] Pantalla completa: entra y sale tocando, y no parpadea
- [ ] Ajustes: +/- y ON/OFF aplican en el momento; GUARDAR sobrevive a un reinicio
- [ ] Modo del radar uno/multi responde (necesita TX en GPIO18)
- [ ] WiFi: la AP `LD2450-Radar` aparece y `http://192.168.4.1` funciona
- [ ] Web: radar y tarjetas como antes
- [ ] TFT y web comparten estado: cambias el alcance en la web y la TFT lo sigue, y al revés
- [ ] WiFi OFF/ON desde la TFT; al reconectar, la web vuelve
- [ ] Desconectas el TX del radar: `SIN DATOS`; al reconectarlo se recupera solo
- [ ] Sin bloqueos tras una hora con la web abierta (pila libre estable en DIAG)
- [ ] Compila sin warnings del proyecto
