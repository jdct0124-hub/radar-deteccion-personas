#include "image_proc.h"
#include "config.h"
#include <JPEGDEC.h>
#include <esp_heap_caps.h>
#include <new>

namespace {

// Contexto que recibe el callback de dibujo de JPEGDEC.
struct DrawCtx {
  uint8_t* dst;
  int      dstW, dstH;
  int      maxX, maxY;   // extension realmente escrita por el decoder
};

JPEGDEC* g_jpeg = nullptr;   // ~30 KB: se crea una vez en RAM interna

// JPEGDEC entrega bloques (MCU) ya reducidos; los copiamos al buffer gris.
int drawCallback(JPEGDRAW* d) {
  DrawCtx* ctx = static_cast<DrawCtx*>(d->pUser);
  if (d->iBpp != 8) return 0;   // pedimos EIGHT_BIT_GRAYSCALE; otra cosa es un error
  const uint8_t* src = reinterpret_cast<const uint8_t*>(d->pPixels);
  int usable = d->iWidthUsed > 0 ? d->iWidthUsed : d->iWidth;
  int w = min(usable, ctx->dstW - d->x);
  if (w <= 0) return 1;
  for (int y = 0; y < d->iHeight; y++) {
    int dy = d->y + y;
    if (dy >= ctx->dstH) break;
    memcpy(ctx->dst + dy * ctx->dstW + d->x, src + y * d->iWidth, w);
    ctx->maxY = max(ctx->maxY, dy + 1);
  }
  ctx->maxX = max(ctx->maxX, d->x + w);
  return 1;
}

// Mayor reduccion posible que deje la imagen >= 96 px en su lado menor.
int chooseScale(int w, int h, int* option) {
  int m = min(w, h);
  if (m >= MODEL_W * 8) { *option = JPEG_SCALE_EIGHTH;  return 8; }
  if (m >= MODEL_W * 4) { *option = JPEG_SCALE_QUARTER; return 4; }
  if (m >= MODEL_W * 2) { *option = JPEG_SCALE_HALF;    return 2; }
  *option = 0;
  return 1;
}

}  // namespace

// ---------------------------------------------------------------------------
bool ImageProcessor::begin(size_t maxDecodedPixels) {
  grayCap_ = maxDecodedPixels;
  gray_ = (uint8_t*)heap_caps_malloc(grayCap_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!gray_) gray_ = (uint8_t*)heap_caps_malloc(grayCap_, MALLOC_CAP_8BIT);
  if (!gray_) {
    Serial.printf("[img] ERROR: sin memoria para el buffer gris (%u bytes)\n", (unsigned)grayCap_);
    return false;
  }
  if (!g_jpeg) {
    void* mem = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    g_jpeg = mem ? new (mem) JPEGDEC() : new JPEGDEC();
  }
  Serial.printf("[img] decoder listo (JPEGDEC %u bytes, buffer gris %u KB)\n",
                (unsigned)sizeof(JPEGDEC), (unsigned)(grayCap_ / 1024));
  return g_jpeg != nullptr;
}

// ---------------------------------------------------------------------------
bool ImageProcessor::jpegToModelInput(const uint8_t* jpeg, size_t len, int8_t* out,
                                      ImageInfo& info) {
  info = {};
  uint32_t t0 = millis();

  if (!g_jpeg->openRAM(const_cast<uint8_t*>(jpeg), (int)len, drawCallback)) {
    int err = g_jpeg->getLastError();
    if (err == JPEG_UNSUPPORTED_FEATURE) {
      // JPEGDEC solo decodifica JPEG baseline (lo que generan ESP32-CAM e IP Webcam).
      strlcpy(info.error, "JPEG progresivo/no soportado", sizeof(info.error));
    } else {
      snprintf(info.error, sizeof(info.error), "JPEG no valido (err %d)", err);
    }
    return false;
  }
  info.jpegWidth  = g_jpeg->getWidth();
  info.jpegHeight = g_jpeg->getHeight();

  int option = 0;
  info.scaleDiv = chooseScale(info.jpegWidth, info.jpegHeight, &option);
  int dw = (info.jpegWidth  + info.scaleDiv - 1) / info.scaleDiv;
  int dh = (info.jpegHeight + info.scaleDiv - 1) / info.scaleDiv;
  if ((size_t)dw * dh > grayCap_) {
    g_jpeg->close();
    snprintf(info.error, sizeof(info.error), "imagen %dx%d demasiado grande", dw, dh);
    return false;
  }

  DrawCtx ctx = {gray_, dw, dh, 0, 0};
  memset(gray_, 0, (size_t)dw * dh);
  g_jpeg->setUserPointer(&ctx);
  g_jpeg->setPixelType(EIGHT_BIT_GRAYSCALE);
  int ok = g_jpeg->decode(0, 0, option | JPEG_LUMA_ONLY);
  int err = g_jpeg->getLastError();
  g_jpeg->close();
  if (!ok || ctx.maxX < MODEL_W / 2 || ctx.maxY < MODEL_H / 2) {
    snprintf(info.error, sizeof(info.error), "fallo al decodificar (err %d)", err);
    return false;
  }

  // Dimensiones reales escritas (por si el decoder redondea distinto).
  info.decodedWidth  = min(dw, ctx.maxX);
  info.decodedHeight = min(dh, ctx.maxY);
  // Si el ancho real es menor que dw, las filas siguen con stride dw: lo
  // manejamos leyendo con stride dw y anchura decodedWidth.
  resizeToModel(dw, info.decodedWidth, info.decodedHeight);

  for (int i = 0; i < MODEL_PIXELS; i++) out[i] = (int8_t)(gray96_[i] - 128);

  info.decodeMs = millis() - t0;
  return true;
}

// Box filter: media de todos los pixeles fuente que caen en cada pixel destino.
void ImageProcessor::resizeToModel(int stride, int srcW, int srcH) {
  int x0 = 0, y0 = 0, regionW = srcW, regionH = srcH;
#if CROP_CENTER_SQUARE
  int side = min(srcW, srcH);
  x0 = (srcW - side) / 2;
  y0 = (srcH - side) / 2;
  regionW = regionH = side;
#endif
  for (int oy = 0; oy < MODEL_H; oy++) {
    int sy0 = y0 + (oy * regionH) / MODEL_H;
    int sy1 = y0 + ((oy + 1) * regionH) / MODEL_H;
    if (sy1 <= sy0) sy1 = sy0 + 1;
    for (int ox = 0; ox < MODEL_W; ox++) {
      int sx0 = x0 + (ox * regionW) / MODEL_W;
      int sx1 = x0 + ((ox + 1) * regionW) / MODEL_W;
      if (sx1 <= sx0) sx1 = sx0 + 1;
      uint32_t sum = 0;
      for (int y = sy0; y < sy1; y++) {
        const uint8_t* row = gray_ + y * stride;
        for (int x = sx0; x < sx1; x++) sum += row[x];
      }
      uint32_t count = (uint32_t)(sy1 - sy0) * (sx1 - sx0);
      gray96_[oy * MODEL_W + ox] = (uint8_t)(sum / count);
    }
  }
}
