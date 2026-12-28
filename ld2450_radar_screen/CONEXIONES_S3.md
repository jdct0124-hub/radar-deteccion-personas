# Conexiones — ESP32-S3 (N16R8) + ILI9341 + teclado 8×8 por PCF8575

> Pinout **sacado de `src/config.h`**, no de memoria. Si cambias un pin allí,
> este documento deja de valer: manda el código.
> Configuración: `KEYPAD_PCF8575 = 1` (teclado por I2C).

## 0. Antes de soldar: pines PROHIBIDOS en un S3 N16R8

El N16R8 lleva **PSRAM octal**, y eso se come más patillas que la variante
normal. No uses estos para nada:

| GPIO | Por qué |
|---|---|
| **26–32** | Flash SPI interno (todos los S3) |
| **33–37** | **PSRAM octal** — exclusivo de los módulos R8. Aquí se rompen muchos diseños copiados de un S3 de 2 MB |
| 0, 3, 45, 46 | Strapping de arranque |
| 19, 20 | USB D− / D+ (USB nativo) |
| 43, 44 | UART0 TX/RX (consola serie) |

Todo el pinout de abajo se mantiene en el rango seguro **1–21**.

## 1. Pantalla ILI9341 2.8" + táctil XPT2046 (módulo de 14 pines)

El módulo trae display y táctil en la misma placa y **comparten el bus SPI**;
solo el CS y la IRQ son propios.

| Pin del módulo | GPIO S3 | Notas |
|---|---|---|
| `VCC` | **3V3** | |
| `GND` | **GND** | |
| `CS` | **10** | CS de la pantalla |
| `RESET` | **9** | |
| `DC` / `RS` | **14** | |
| `SDI(MOSI)` | **11** | compartido |
| `SCK` | **12** | compartido |
| `LED` | **3V3** | retroiluminación; con resistencia de 100 Ω si tu módulo no la trae |
| `SDO(MISO)` | **13** | compartido |
| `T_CLK` | **12** | mismo SCK |
| `T_CS` | **15** | CS del táctil |
| `T_DIN` | **11** | mismo MOSI |
| `T_DO` | **13** | mismo MISO |
| `T_IRQ` | **16** | |

**Ojo con `T_IRQ` (GPIO16).** El firmware **no** lo lee: lo intenté y lo
reverti a proposito. En el ESP32 clasico ese pin era de solo-entrada y sin
pull-up interno, y una linea flotante generaba toques fantasma. Deja el cable
puesto (no molesta y lo deja preparado), pero la deteccion de contacto se hace
midiendo presion por SPI, que no depende de el.

### microSD (opcional)

| Pin | GPIO S3 |
|---|---|
| `CS` | **21** |
| `MOSI` / `SCK` / `MISO` | **11 / 12 / 13** (compartidos) |

Sin tarjeta el firmware arranca igual; solo se pierde `/save`, `/load` y
`/export`.

## 2. PCF8575 ↔ ESP32-S3 (4 cables)

| PCF8575 | GPIO S3 | Notas |
|---|---|---|
| `VCC` | **3V3** | **No a 5 V**: el S3 no tolera 5 V en sus GPIO |
| `GND` | **GND** | |
| `SDA` | **4** | |
| `SCL` | **5** | |
| `INT` | **6** | Opcional pero recomendado — ver §4 |
| `A0`, `A1`, `A2` | **GND** | Fija la dirección **0x20** (`PCF_KEYPAD_ADDR`) |

**Pull-ups de I2C**: 4,7 kΩ de `SDA`→3V3 y de `SCL`→3V3. Casi todos los módulos
PCF8575 ya los traen soldados; si el tuyo es un chip pelado, hay que ponerlos o
el bus no funciona.

Si algún día pones un segundo expansor, `A0`→3V3 le da la dirección 0x21.

## 3. Teclado matricial 8×8 ↔ PCF8575

Las 16 patillas del expansor se usan enteras: 8 filas y 8 columnas.

| PCF8575 | Función | | PCF8575 | Función |
|---|---|---|---|---|
| `P00` | Fila 0 | | `P10` | Columna 0 |
| `P01` | Fila 1 | | `P11` | Columna 1 |
| `P02` | Fila 2 | | `P12` | Columna 2 |
| `P03` | Fila 3 | | `P13` | Columna 3 |
| `P04` | Fila 4 | | `P14` | Columna 4 |
| `P05` | Fila 5 | | `P15` | Columna 5 |
| `P06` | Fila 6 | | `P16` | Columna 6 |
| `P07` | Fila 7 | | `P17` | Columna 7 |

**Un diodo por tecla** (1N4148), en serie, con el cátodo (la raya) hacia la
**columna**. Sin ellos, tres teclas pulsadas a la vez generan una cuarta
fantasma. Con 64 teclas hacen falta 64 diodos.

**No hacen falta resistencias de pull-up en las columnas.** El PCF8575 no tiene
`pinMode`: un pin se usa como entrada dejando su bit a 1, lo que le deja un
pull-up flojo (~100 µA) de fábrica. Una tecla pulsada lo arrastra a 0 sin
esfuerzo. Por eso el driver escribe siempre las columnas a 1 y se limita a
leerlas.

### Qué tecla es cada posición (capa normal)

| | C0 | C1 | C2 | C3 | C4 | C5 | C6 | C7 |
|---|---|---|---|---|---|---|---|---|
| **R0** | SHIFT | ALPHA | MODE | MENU | BACK | `ans` | ↑ | DEL |
| **R1** | `x` | `^` | `(` | `)` | `,` | ← | ↓ | → |
| **R2** | `sin(` | `cos(` | `tan(` | `ln(` | `log(` | `10^(` | `exp(` | raíz |
| **R3** | `pi` | `e` | `i` | `!` | `%` | `abs(` | `conj(` | `cbrt(` |
| **R4** | `7` | `8` | `9` | `/` | MATRIZ | `ceil(` | `round(` | `sign(` |
| **R5** | `4` | `5` | `6` | `*` | `mod(` | `gcd(` | `lcm(` | `min(` |
| **R6** | `1` | `2` | `3` | `-` | `max(` | `ncr(` | `npr(` | `re(` |
| **R7** | `0` | `.` | `E` | `+` | `gamma(` | `beta(` | `erf(` | **ENTER** |

SHIFT y ALPHA son de un toque (pegajosos). Doble SHIFT deja fija la capa
científica; doble ALPHA, la capa QWERTY para escribir letras.

## 4. Por qué merece la pena cablear el INT

Con `PIN_KEYPAD_INT` conectado, el driver deja las filas en reposo a 0: si nadie
toca nada, **ninguna tecla puede bajar una columna** y el PCF no levanta el INT.
Mientras el INT esté en alto, el firmware **no hace ni una sola transacción
I2C**. Sin INT hay que barrer las 8 filas cada 10 ms para siempre.

Es lo que abre la puerta a dormir de verdad entre pulsaciones. Poner `-1` en
`PIN_KEYPAD_INT` desactiva la optimización pero el teclado sigue funcionando.

## 5. Alimentación

- Todo a **3,3 V**. El PCF8575 admite 5 V, pero entonces sus salidas serían de
  5 V y **dañarían los GPIO del S3**: si lo alimentas a 3V3, no hay problema.
- Un condensador de **100 nF** entre VCC y GND lo más cerca posible del PCF8575.
- Otro de **10 µF** en la entrada de 3V3 de la pantalla; el pico de la
  retroiluminación al arrancar es lo que más ruido mete en el bus SPI.

## 6. Compilar y subir

Placa: **ESP32S3 Dev Module**, con estas opciones (el config aborta la
compilación si no eliges una placa S3):

| Opción | Valor | Por qué |
|---|---|---|
| PSRAM | **OPI PSRAM** | El N16R8 lleva PSRAM **octal**; con "QSPI" no la detecta |
| Flash Size | **16MB (128Mb)** | |
| Partition Scheme | **16M Flash (3MB APP/9.9MB FATFS)** | El binario son ~740 KB; con el esquema de 4 MB por defecto desperdicias 12 MB |
| Upload Speed | 921600 | |

Por línea de comandos:

```sh
arduino-cli compile --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB .
arduino-cli upload -p COM<N> --fqbn esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB .
```

Si la placa no aparece como puerto serie, mantén **BOOT** pulsado, toca
**RESET**, suelta BOOT, y vuelve a intentarlo.

## 7. Comprobación al arrancar (mira el monitor serie a 115200)

Tres líneas dicen si el hardware está bien:

1. `PSRAM: 8192 KB totales` → la PSRAM octal se detectó.
   Si sale `Sin PSRAM`, revisa la opción **OPI PSRAM**.
2. `Teclado: PCF8575 en 0x20` → el expansor contesta.
   Si sale `no responde`, mira los pull-ups de I2C y los puentes A0/A1/A2.
3. `Self-test: N OK / 0 fallos` → los motores matemáticos funcionan.
   **Solo corre la primera vez tras cambiar `FW_VERSION`**; para repetirlo,
   AJUSTES → "Ejecutar self-test".

Y una que **no** debería salir: `Sin memoria: ... mayor bloque ...`. Si aparece,
la PSRAM no está activa y los pools grandes no caben — es exactamente el fallo
que dejaba ÁLGEBRA y CÁLCULO mudos en la placa clásica (ver `MEMORIA_S3.md` en
la carpeta `Calculadora/`).
