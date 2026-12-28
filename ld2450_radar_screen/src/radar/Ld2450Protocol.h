/*
 * Ld2450Protocol.h — Protocolo serie del HLK-LD2450 (sin dependencias de
 * Arduino: se prueba en el PC, ver test/host).
 *
 * Trama de datos (~20 Hz medido en placa; la ficha dice 10; 256000 8N1, LE):
 *     AA FF 03 00 | 3 x (X i16, Y i16, V i16, resolucion u16) | 55 CC  = 30 B
 *   X/Y en mm y V en cm/s. Signo propio del LD2450: bit15 = 1 -> positivo,
 *   bit15 = 0 -> negativo (NO es complemento a dos). Un hueco vacio llega
 *   con los 8 bytes a cero. La "resolucion" es el tamano de la puerta de
 *   distancia en mm, no una distancia ni una confianza.
 *
 * Trama de comando / ACK:
 *     FD FC FB FA | len u16 | palabra u16 | valor... | 04 03 02 01
 *   El ACK devuelve palabra = comando | 0x0100 y un estado u16 (0 = OK).
 *   Referencia cruzada: componente ld2450 de ESPHome.
 *
 * El parser NUNCA asume que una lectura trae una trama entera: acumula,
 * busca cabecera, valida cola y, si algo no cuadra, descarta UN byte y
 * vuelve a buscar. Asi una trama truncada no arrastra a la siguiente.
 */
#ifndef LD2450_PROTOCOL_H
#define LD2450_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

namespace ld2450 {

constexpr uint8_t kMaxTargets     = 3;
constexpr size_t  kDataFrameLen   = 30;
constexpr size_t  kMaxAckPayload  = 40;   /* el ACK mas largo (zonas) usa 28 */

namespace cmd {
constexpr uint8_t ENABLE_CONFIG   = 0xFF;
constexpr uint8_t DISABLE_CONFIG  = 0xFE;
constexpr uint8_t SINGLE_TARGET   = 0x80;
constexpr uint8_t MULTI_TARGET    = 0x90;
constexpr uint8_t QUERY_MODE      = 0x91;
constexpr uint8_t READ_FIRMWARE   = 0xA0;
constexpr uint8_t RESTART         = 0xA3;
constexpr uint8_t BLUETOOTH       = 0xA4;
}  // namespace cmd

struct RawTarget {
    int16_t  x;            /* mm, + a la derecha del sensor */
    int16_t  y;            /* mm, hacia delante             */
    int16_t  speed;        /* cm/s, < 0 = se acerca         */
    uint16_t resolution;   /* mm (puerta de distancia)      */
    bool     active;
};

struct DataFrame {
    RawTarget targets[kMaxTargets];
};

struct AckFrame {
    uint8_t command;                  /* palabra de comando que se confirma */
    bool    ok;                       /* estado == 0                        */
    uint8_t payloadLen;               /* bytes tras el campo len            */
    uint8_t payload[kMaxAckPayload];  /* palabra(2) estado(2) datos...      */
};

struct ParserStats {
    uint32_t bytesIn;
    uint32_t dataFrames;
    uint32_t ackFrames;
    uint32_t badFrames;        /* cabecera valida pero cola/longitud no */
    uint32_t discardedBytes;   /* bytes que no pertenecian a ninguna trama */
};

class ParserSink {
public:
    virtual ~ParserSink() = default;
    virtual void onDataFrame(const DataFrame& frame) = 0;
    virtual void onAckFrame(const AckFrame& ack) = 0;
};

class Parser {
public:
    void feed(const uint8_t* data, size_t len, ParserSink& sink);
    void reset();
    const ParserStats& stats() const { return stats_; }

private:
    static constexpr size_t kBufCap = 128;   /* > trama mas larga (50 B) */
    void parse(ParserSink& sink);
    void drop(size_t n);

    uint8_t     buf_[kBufCap] = {};
    size_t      len_          = 0;
    ParserStats stats_        = {};
};

int16_t  decodeSigned(uint8_t lo, uint8_t hi);
uint16_t decodeUnsigned(uint8_t lo, uint8_t hi);

/* Decodifica una trama de 30 bytes ya delimitada. false si cabecera o cola
 * no coinciden. */
bool decodeDataFrame(const uint8_t* frame, DataFrame& out);

/* Construye una trama de comando. Devuelve los bytes escritos, o 0 si no
 * cabe en outCap. */
size_t buildCommand(uint8_t command, const uint8_t* value, size_t valueLen,
                    uint8_t* out, size_t outCap);

/* "V2.01.01230622" a partir del ACK de READ_FIRMWARE. */
bool formatFirmwareVersion(const AckFrame& ack, char* out, size_t cap);

/* 1 = un objetivo, 2 = multi-objetivo, -1 si el ACK no es valido. */
int trackingModeFromAck(const AckFrame& ack);

}  // namespace ld2450

#endif  // LD2450_PROTOCOL_H
