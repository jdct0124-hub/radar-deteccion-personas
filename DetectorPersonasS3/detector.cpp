#include "detector.h"
#include "person_detect_model_data.h"
#include "config.h"

#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include <esp_heap_caps.h>

namespace {

// person_detect necesita ~123 KB con ESP-NN (81 KB de tensores + scratch de
// las convoluciones). Dejamos margen. Ver ARENA_IN_PSRAM en config.h.
constexpr size_t ARENA_BYTES = 136 * 1024;
constexpr int    PERSON_INDEX = 1;
constexpr int    NO_PERSON_INDEX = 0;

tflite::MicroErrorReporter    g_errorReporter;
const tflite::Model*          g_model = nullptr;
tflite::MicroInterpreter*     g_interpreter = nullptr;
tflite::MicroMutableOpResolver<5> g_resolver;
uint8_t*                      g_arena = nullptr;

float dequantize(int8_t q, const TfLiteTensor* t) {
  return (q - t->params.zero_point) * t->params.scale;
}

}  // namespace

bool PersonDetector::begin() {
  g_model = tflite::GetModel(g_person_detect_model_data);
  if (g_model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.printf("[tflm] ERROR: modelo schema v%lu, esperado v%d\n",
                  (unsigned long)g_model->version(), TFLITE_SCHEMA_VERSION);
    return false;
  }

  arenaSize_ = ARENA_BYTES;
#if ARENA_IN_PSRAM
  g_arena = (uint8_t*)heap_caps_malloc(arenaSize_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  arenaInPsram_ = (g_arena != nullptr);
#endif
  if (!g_arena) {
    g_arena = (uint8_t*)heap_caps_malloc(arenaSize_, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    arenaInPsram_ = false;
  }
  if (!g_arena) {   // sin sitio en RAM interna: ultimo recurso, PSRAM
    g_arena = (uint8_t*)heap_caps_malloc(arenaSize_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    arenaInPsram_ = true;
  }
  if (!g_arena) {
    Serial.printf("[tflm] ERROR: sin memoria para la arena (%u KB)\n", (unsigned)(arenaSize_ / 1024));
    return false;
  }

  // Solo los operadores que usa MobileNetV1-0.25 (menos flash que AllOpsResolver).
  g_resolver.AddAveragePool2D();
  g_resolver.AddConv2D();
  g_resolver.AddDepthwiseConv2D();
  g_resolver.AddReshape();
  g_resolver.AddSoftmax();

  static tflite::MicroInterpreter interpreter(g_model, g_resolver, g_arena, arenaSize_,
                                              &g_errorReporter);
  g_interpreter = &interpreter;

  if (g_interpreter->AllocateTensors() != kTfLiteOk) {
    Serial.println("[tflm] ERROR: AllocateTensors() fallo (arena insuficiente?)");
    return false;
  }

  TfLiteTensor* in = g_interpreter->input(0);
  if (in->type != kTfLiteInt8 || in->dims->size != 4) {
    Serial.println("[tflm] ERROR: el modelo no tiene entrada int8 [1,h,w,1]");
    return false;
  }
  inputH_ = in->dims->data[1];
  inputW_ = in->dims->data[2];
  input_  = in->data.int8;

  // El preprocesado hace q = gris - 128, valido cuando el rango completo del
  // pixel (0..255) se mapea al rango completo int8 (-128..127). Es el caso de
  // este modelo: scale 2/255 y zero_point -1 (entrada real en [-1, 1]), igual
  // que hace el ejemplo oficial (input ^ 0x80). Solo avisamos si difiere.
  float fullRangeScale = in->params.scale * 255.0f;   // ~1 (rango [0,1]) o ~2 ([-1,1])
  if (fabsf(fullRangeScale - 1.0f) > 0.05f && fabsf(fullRangeScale - 2.0f) > 0.05f) {
    Serial.printf("[tflm] AVISO: cuantizacion de entrada inesperada (scale=%g zp=%ld)\n",
                  in->params.scale, (long)in->params.zero_point);
  }

  Serial.printf("[tflm] modelo person_detect cargado: %d bytes en flash, entrada %dx%dx%d\n",
                g_person_detect_model_data_len, inputW_, inputH_, in->dims->data[3]);
  Serial.printf("[tflm] arena %u KB en %s, usados %u KB\n", (unsigned)(arenaSize_ / 1024),
                arenaInPsram_ ? "PSRAM" : "RAM interna", (unsigned)(arenaUsed() / 1024));
  return true;
}

size_t PersonDetector::arenaUsed() const {
  return g_interpreter ? g_interpreter->arena_used_bytes() : 0;
}

DetectionResult PersonDetector::run() {
  DetectionResult r = {};
  if (!g_interpreter) return r;

  uint32_t t0 = millis();
  if (g_interpreter->Invoke() != kTfLiteOk) {
    Serial.println("[tflm] ERROR: Invoke() fallo");
    return r;
  }
  r.inferMs = millis() - t0;

  TfLiteTensor* out = g_interpreter->output(0);
  r.personScore   = dequantize(out->data.int8[PERSON_INDEX], out);
  r.noPersonScore = dequantize(out->data.int8[NO_PERSON_INDEX], out);
  r.ok = true;
  return r;
}
