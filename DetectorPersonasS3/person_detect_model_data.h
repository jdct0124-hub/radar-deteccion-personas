// Modelo "person_detect" de TensorFlow Lite Micro (Google).
//   - MobileNetV1 0.25, entrada 96x96x1 escala de grises, int8.
//   - Entrenado con Visual Wake Words (COCO): clase "persona" / "sin persona".
//   - 300 568 bytes, se queda en flash (const -> .rodata, mapeado en memoria).
// Fuente: ejemplo person_detection de la libreria TensorFlowLite_ESP32
// (tensorflow/tflite-micro, licencia Apache 2.0).
#pragma once

extern const unsigned char g_person_detect_model_data[];
extern const int g_person_detect_model_data_len;
