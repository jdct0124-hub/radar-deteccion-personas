#include "Ld2450Protocol.h"

#include <stdio.h>
#include <string.h>

namespace ld2450 {

namespace {
constexpr uint8_t kDataHead[4] = {0xAA, 0xFF, 0x03, 0x00};
constexpr uint8_t kDataTail[2] = {0x55, 0xCC};
constexpr uint8_t kCmdHead[4]  = {0xFD, 0xFC, 0xFB, 0xFA};
constexpr uint8_t kCmdTail[4]  = {0x04, 0x03, 0x02, 0x01};
constexpr size_t  kAckOverhead = 4 + 2 + 4;   /* cabecera + len + cola */
}  // namespace

int16_t decodeSigned(uint8_t lo, uint8_t hi) {
    int16_t mag = (int16_t)(((uint16_t)(hi & 0x7F) << 8) | lo);
    return (hi & 0x80) ? mag : (int16_t)-mag;
}

uint16_t decodeUnsigned(uint8_t lo, uint8_t hi) {
    return (uint16_t)(lo | ((uint16_t)hi << 8));
}

bool decodeDataFrame(const uint8_t* f, DataFrame& out) {
    if (memcmp(f, kDataHead, 4) != 0 || memcmp(f + 28, kDataTail, 2) != 0)
        return false;
    for (uint8_t i = 0; i < kMaxTargets; i++) {
        const uint8_t* t = f + 4 + i * 8;
        RawTarget& r = out.targets[i];
        bool empty = true;
        for (int k = 0; k < 8; k++) empty = empty && t[k] == 0;
        r.x          = decodeSigned(t[0], t[1]);
        r.y          = decodeSigned(t[2], t[3]);
        r.speed      = decodeSigned(t[4], t[5]);
        r.resolution = decodeUnsigned(t[6], t[7]);
        r.active     = !empty;
    }
    return true;
}

size_t buildCommand(uint8_t command, const uint8_t* value, size_t valueLen,
                    uint8_t* out, size_t outCap) {
    size_t total = kAckOverhead + 2 + valueLen;
    if (out == nullptr || total > outCap || valueLen > 250) return 0;
    size_t n = 0;
    memcpy(out, kCmdHead, 4); n += 4;
    out[n++] = (uint8_t)(2 + valueLen);
    out[n++] = 0x00;
    out[n++] = command;
    out[n++] = 0x00;
    if (valueLen) { memcpy(out + n, value, valueLen); n += valueLen; }
    memcpy(out + n, kCmdTail, 4); n += 4;
    return n;
}

bool formatFirmwareVersion(const AckFrame& a, char* out, size_t cap) {
    if (!a.ok || a.command != cmd::READ_FIRMWARE || a.payloadLen < 12 || cap < 16)
        return false;
    const uint8_t* v = a.payload + 6;
    snprintf(out, cap, "V%u.%02X.%02X%02X%02X%02X",
             v[1], v[0], v[5], v[4], v[3], v[2]);
    return true;
}

int trackingModeFromAck(const AckFrame& a) {
    if (!a.ok || a.command != cmd::QUERY_MODE || a.payloadLen < 5) return -1;
    uint8_t m = a.payload[4];
    return (m == 1 || m == 2) ? m : -1;
}

/* ── Parser ───────────────────────────────────────────────────────────── */

void Parser::reset() {
    len_   = 0;
    stats_ = ParserStats{};
}

void Parser::drop(size_t n) {
    if (n >= len_) { len_ = 0; return; }
    memmove(buf_, buf_ + n, len_ - n);
    len_ -= n;
}

void Parser::feed(const uint8_t* data, size_t len, ParserSink& sink) {
    stats_.bytesIn += (uint32_t)len;
    while (len > 0) {
        size_t room  = kBufCap - len_;
        size_t chunk = len < room ? len : room;
        memcpy(buf_ + len_, data, chunk);
        len_ += chunk; data += chunk; len -= chunk;
        parse(sink);
        if (len_ == kBufCap) {             /* imposible si parse() avanza; red */
            stats_.discardedBytes += 1;    /* de seguridad contra bucle eterno */
            drop(1);
        }
    }
}

void Parser::parse(ParserSink& sink) {
    while (len_ >= 4) {
        if (memcmp(buf_, kDataHead, 4) == 0) {
            if (len_ < kDataFrameLen) return;            /* esperar resto */
            DataFrame f;
            if (decodeDataFrame(buf_, f)) {
                stats_.dataFrames++;
                drop(kDataFrameLen);
                sink.onDataFrame(f);
            } else {
                stats_.badFrames++;
                drop(1);                                 /* resincronizar */
            }
            continue;
        }
        if (memcmp(buf_, kCmdHead, 4) == 0) {
            if (len_ < 6) return;
            size_t plen = decodeUnsigned(buf_[4], buf_[5]);
            if (plen < 2 || plen > kMaxAckPayload) {
                stats_.badFrames++;
                drop(1);
                continue;
            }
            size_t total = kAckOverhead + plen;
            if (len_ < total) return;
            if (memcmp(buf_ + 6 + plen, kCmdTail, 4) != 0) {
                stats_.badFrames++;
                drop(1);
                continue;
            }
            AckFrame a;
            a.payloadLen = (uint8_t)plen;
            memcpy(a.payload, buf_ + 6, plen);
            a.command = a.payload[0];
            a.ok = plen >= 4 && a.payload[1] == 0x01 &&
                   a.payload[2] == 0x00 && a.payload[3] == 0x00;
            stats_.ackFrames++;
            drop(total);
            sink.onAckFrame(a);
            continue;
        }
        stats_.discardedBytes++;
        drop(1);
    }
}

}  // namespace ld2450
