// JPEG -> escala de grises reducida -> 96x96 int8 (entrada del modelo).
//
// Pasos:
//  1. JPEGDEC decodifica SOLO la luminancia (Y) y con reduccion 1/2, 1/4 o 1/8
//     elegida segun el tamano del JPEG, de modo que la salida quede lo mas
//     cerca posible de 96 px sin bajar de ahi. Decodificar a 1/8 es casi
//     gratis (solo usa el coeficiente DC de cada bloque 8x8).
//  2. Reduccion final a 96x96 por media de area (box filter), que conserva
//     mas informacion que el vecino mas cercano.
//  3. Cuantizacion int8: el modelo person_detect usa escala 1/255 y
//     zero_point -128, asi que q = gris - 128.
#pragma once
#include <Arduino.h>

constexpr int MODEL_W = 96;
constexpr int MODEL_H = 96;
constexpr int MODEL_PIXELS = MODEL_W * MODEL_H;

struct ImageInfo {
  int      jpegWidth, jpegHeight;
  int      decodedWidth, decodedHeight;
  int      scaleDiv;         // 1, 2, 4 u 8
  uint32_t decodeMs;
  char     error[48];
};

class ImageProcessor {
 public:
  bool begin(size_t maxDecodedPixels);
  // out: MODEL_PIXELS valores int8. Devuelve false si el JPEG no se pudo decodificar.
  bool jpegToModelInput(const uint8_t* jpeg, size_t len, int8_t* out, ImageInfo& info);
  // Ultima imagen 96x96 en gris (para depuracion / vista previa web).
  const uint8_t* lastGray96() const { return gray96_; }

 private:
  uint8_t* gray_    = nullptr;   // imagen decodificada (PSRAM)
  size_t   grayCap_ = 0;
  uint8_t  gray96_[MODEL_PIXELS];

  void resizeToModel(int stride, int srcW, int srcH);
};
