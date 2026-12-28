#!/usr/bin/env python3
"""Integra los kernels ESP-NN (asm optimizado ESP32-S3 de Espressif) en la
libreria Arduino TensorFlowLite_ESP32 1.0.0.

Por que: la libreria de Arduino trae solo los kernels de referencia de TFLM
(la carpeta kernels/esp_nn solo tiene un README). Con ellos person_detect
tarda ~4,2 s por inferencia en el ESP32-S3; con ESP-NN baja a ~0,1-0,2 s.

Que hace:
  1. Descarga esp-tflite-micro en el commit del que deriva la libreria
     (ecad84cb, 2022-05-30: sus kernels son byte a byte identicos a los de la
     libreria) y esp-nn en el commit de su submodulo (c51cf5bc).
  2. Copia esp-nn "aplanado" en <lib>/src/esp-nn/ (Arduino solo pone src/ en
     el include path). esp_nn.h pasa a incluir sdkconfig.h y a definir
     CONFIG_NN_OPTIMIZED; los .S y .c especificos de S3 se protegen con
     #ifdef CONFIG_IDF_TARGET_ESP32S3 para que la libreria siga compilando
     en otros chips (sin optimizar).
  3. Sustituye kernels/{conv,depthwise_conv,pooling,fully_connected,add,mul,
     softmax}.cpp por las versiones esp_nn (con #define ESP_NN 1). Los
     originales quedan en <lib>/extras/reference_kernels/.
Es idempotente. Requiere Python 3 con acceso a Internet (solo descargas de
github.com). Ejecutar DESPUES de tools/patch_tflite_lib.ps1.

Uso: python add_espnn_to_tflite_lib.py [--lib RUTA_LIBRERIA] [--cache DIR]
"""
import argparse
import io
import os
import re
import shutil
import sys
import urllib.request
import zipfile

ETM_SHA = "ecad84cbbba0f354053c03cbe42e9e66be5a4e33"
ESPNN_SHA = "c51cf5bc67771ded0a20bf8cdb77ca519ec2bc59"
ETM_URL = f"https://github.com/espressif/esp-tflite-micro/archive/{ETM_SHA}.zip"
ESPNN_URL = f"https://github.com/espressif/esp-nn/archive/{ESPNN_SHA}.zip"

KERNELS = ["add", "conv", "depthwise_conv", "fully_connected", "mul", "pooling", "softmax"]

# Fuentes de esp-nn tal como los lista su CMakeLists.txt
ESPNN_C_SRCS = [
    "src/activation_functions/esp_nn_relu_ansi.c",
    "src/basic_math/esp_nn_add_ansi.c",
    "src/basic_math/esp_nn_mul_ansi.c",
    "src/convolution/esp_nn_conv_ansi.c",
    "src/convolution/esp_nn_depthwise_conv_ansi.c",
    "src/fully_connected/esp_nn_fully_connected_ansi.c",
    "src/softmax/esp_nn_softmax_ansi.c",
    "src/softmax/esp_nn_softmax_opt.c",
    "src/pooling/esp_nn_avg_pool_ansi.c",
    "src/pooling/esp_nn_max_pool_ansi.c",
]
ESPNN_S3_SRCS = [
    "src/common/esp_nn_common_functions_esp32s3.S",
    "src/common/esp_nn_multiply_by_quantized_mult_esp32s3.S",
    "src/common/esp_nn_multiply_by_quantized_mult_ver1_esp32s3.S",
    "src/activation_functions/esp_nn_relu_s8_esp32s3.S",
    "src/basic_math/esp_nn_add_s8_esp32s3.S",
    "src/basic_math/esp_nn_mul_s8_esp32s3.S",
    "src/convolution/esp_nn_conv_esp32s3.c",
    "src/convolution/esp_nn_depthwise_conv_s8_esp32s3.c",
    "src/convolution/esp_nn_conv_s16_mult8_esp32s3.S",
    "src/convolution/esp_nn_conv_s8_mult8_1x1_esp32s3.S",
    "src/convolution/esp_nn_conv_s16_mult4_1x1_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s8_mult1_3x3_padded_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult1_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult1_3x3_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult1_3x3_no_pad_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult8_3x3_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult4_esp32s3.S",
    "src/convolution/esp_nn_depthwise_conv_s16_mult8_esp32s3.S",
    "src/fully_connected/esp_nn_fully_connected_s8_esp32s3.S",
    "src/pooling/esp_nn_max_pool_s8_esp32s3.S",
    "src/pooling/esp_nn_avg_pool_s8_esp32s3.S",
]
ESPNN_HEADERS = [
    "include/esp_nn.h", "include/esp_nn_ansi_c.h", "include/esp_nn_ansi_headers.h",
    "include/esp_nn_defs.h", "include/esp_nn_esp32.h", "include/esp_nn_esp32s3.h",
    "src/common/common_functions.h", "src/softmax/softmax_common.h",
]

S3_GUARD_TOP = '#include "sdkconfig.h"\n#ifdef CONFIG_IDF_TARGET_ESP32S3  /* PATCH Arduino: solo S3 */\n'
S3_GUARD_BOTTOM = '\n#endif  /* CONFIG_IDF_TARGET_ESP32S3 */\n'


def default_lib_dir():
    docs = os.path.join(os.path.expanduser("~"), "Documents")
    onedrive = os.environ.get("OneDrive")
    candidates = []
    if onedrive:
        candidates += [os.path.join(onedrive, "Documentos", "Arduino", "libraries", "TensorFlowLite_ESP32"),
                       os.path.join(onedrive, "Documents", "Arduino", "libraries", "TensorFlowLite_ESP32")]
    candidates += [os.path.join(docs, "Arduino", "libraries", "TensorFlowLite_ESP32"),
                   os.path.join(os.path.expanduser("~"), "Documentos", "Arduino", "libraries", "TensorFlowLite_ESP32")]
    for c in candidates:
        if os.path.isdir(c):
            return c
    return candidates[-1]


def fetch_zip(url, cache_path):
    if os.path.exists(cache_path):
        return zipfile.ZipFile(cache_path)
    print(f"descargando {url}")
    data = urllib.request.urlopen(url, timeout=120).read()
    with open(cache_path, "wb") as f:
        f.write(data)
    return zipfile.ZipFile(io.BytesIO(data))


def zip_read(z, suffix):
    for n in z.namelist():
        if n.endswith(suffix):
            return z.read(n).decode("utf-8")
    raise FileNotFoundError(suffix)


def flatten_includes(text):
    # <common_functions.h> / <esp_nn_defs.h> -> comillas (mismo directorio)
    return re.sub(r'#include\s*<(esp_nn[^>]*\.h|common_functions\.h)>', r'#include "\1"', text)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="\n") as f:
        f.write(text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib", default=default_lib_dir())
    ap.add_argument("--cache", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), ".cache"))
    a = ap.parse_args()
    lib = a.lib
    src = os.path.join(lib, "src")
    kdir = os.path.join(src, "tensorflow", "lite", "micro", "kernels")
    if not os.path.isfile(os.path.join(kdir, "conv.cpp")) and not os.path.isdir(os.path.join(src, "esp-nn")):
        sys.exit(f"No parece la libreria TensorFlowLite_ESP32: {lib}")
    os.makedirs(a.cache, exist_ok=True)
    etm = fetch_zip(ETM_URL, os.path.join(a.cache, f"esp-tflite-micro-{ETM_SHA[:8]}.zip"))
    nn = fetch_zip(ESPNN_URL, os.path.join(a.cache, f"esp-nn-{ESPNN_SHA[:8]}.zip"))

    # --- 2. esp-nn aplanado en src/esp-nn ---------------------------------
    out = os.path.join(src, "esp-nn")
    for rel in ESPNN_HEADERS + ESPNN_C_SRCS + ESPNN_S3_SRCS:
        text = flatten_includes(zip_read(nn, "/" + rel))
        name = os.path.basename(rel)
        if rel == "include/esp_nn.h":
            text = text.replace("#pragma once",
                                "#pragma once\n"
                                "// PATCH Arduino: sdkconfig.h no se incluye automaticamente y no existe la\n"
                                "// opcion de menuconfig CONFIG_NN_OPTIMIZED: se activa aqui.\n"
                                '#include "sdkconfig.h"\n'
                                "#ifndef CONFIG_NN_OPTIMIZED\n#define CONFIG_NN_OPTIMIZED 1\n#endif", 1)
        if rel in ESPNN_S3_SRCS:
            text = S3_GUARD_TOP + text + S3_GUARD_BOTTOM
        if rel.endswith(".c"):
            # esp-nn se compila en IDF con -O2; Arduino usa -Os
            text = '#pragma GCC optimize("O2")\n' + text
        if name == "esp_nn_multiply_by_quantized_mult_esp32s3.S":
            # Este .S se #incluye desde esp_nn_conv_s8_mult8_1x1_esp32s3.S; si Arduino
            # ademas lo ensambla suelto, el simbolo queda duplicado al enlazar.
            name += ".inc"
        if name == "esp_nn_conv_s8_mult8_1x1_esp32s3.S":
            text = text.replace('#include "esp_nn_multiply_by_quantized_mult_esp32s3.S"',
                                '#include "esp_nn_multiply_by_quantized_mult_esp32s3.S.inc"')
        write(os.path.join(out, name), text)
    print(f"[ok] esp-nn copiado en {out} ({len(ESPNN_HEADERS + ESPNN_C_SRCS + ESPNN_S3_SRCS)} archivos)")

    # --- 3. kernels esp_nn ------------------------------------------------
    backup = os.path.join(lib, "extras", "reference_kernels")
    os.makedirs(backup, exist_ok=True)
    for k in KERNELS:
        dst = os.path.join(kdir, k + ".cpp")
        text = zip_read(etm, f"/tensorflow/lite/micro/kernels/esp_nn/{k}.cc")
        text = text.replace("#include <esp_nn.h>", '#include "esp-nn/esp_nn.h"')
        # GCC 14 (C++) rechaza mezclar inicializadores designados y posicionales
        text = re.sub(r"(\.channels = [^,\n]+), 1(\s*\n\s*\})", r"\1, .extra = 1\2", text)
        text = re.sub(r"(\.height = filter_height), 0, 0\}", r"\1, .channels = 0, .extra = 0}", text)
        text = ("// PATCH Arduino: kernel esp_nn de esp-tflite-micro (" + ETM_SHA[:8] + ")\n"
                "#define ESP_NN 1\n" + text)
        if os.path.exists(dst) and "#define ESP_NN 1" not in open(dst).read():
            shutil.copy2(dst, os.path.join(backup, k + ".cpp"))
        write(dst, text)
    print(f"[ok] kernels {', '.join(KERNELS)} sustituidos por las versiones esp_nn "
          f"(originales en {backup})")
    print("Listo. Compila de nuevo el sketch (la primera vez tarda varios minutos).")


if __name__ == "__main__":
    main()
