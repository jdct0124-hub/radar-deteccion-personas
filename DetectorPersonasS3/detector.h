// Inferencia con TensorFlow Lite Micro: modelo person_detect (96x96x1 int8).
// Salida: 2 clases cuantizadas (sin persona / persona) -> se convierten a %.
#pragma once
#include <Arduino.h>

struct DetectionResult {
  bool     ok;
  float    personScore;     // 0.0 .. 1.0
  float    noPersonScore;   // 0.0 .. 1.0
  uint32_t inferMs;
};

class PersonDetector {
 public:
  // Carga el modelo, reserva la arena y prepara el interprete.
  bool begin();
  // Buffer de entrada del modelo (96*96 int8): rellenarlo y llamar a run().
  int8_t* inputBuffer() const { return input_; }
  DetectionResult run();

  size_t arenaSize() const { return arenaSize_; }
  size_t arenaUsed() const;
  bool   arenaInPsram() const { return arenaInPsram_; }
  int    inputWidth() const { return inputW_; }
  int    inputHeight() const { return inputH_; }

 private:
  int8_t* input_ = nullptr;
  size_t  arenaSize_ = 0;
  bool    arenaInPsram_ = false;
  int     inputW_ = 0, inputH_ = 0;
};
