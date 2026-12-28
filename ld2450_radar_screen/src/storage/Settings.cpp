#include "Settings.h"

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#include "../config/Config.h"

namespace settings {

namespace {

constexpr uint16_t kMagic   = 0x2450;
constexpr uint8_t  kVersion = 1;     /* subir si cambia SettingsData */
constexpr char     kKey[]   = "cfg";

struct Blob {
    uint16_t     magic;
    uint8_t      version;
    uint8_t      reserved;
    SettingsData data;
    uint32_t     checksum;
};

portMUX_TYPE s_lock     = portMUX_INITIALIZER_UNLOCKED;
SettingsData s_live     = defaultSettings();
SettingsData s_saved    = defaultSettings();
uint32_t     s_revision = 1;

/* FNV-1a sobre todo el blob menos el checksum. El blob se pone a cero con
 * memset antes de rellenarlo, asi el relleno entre campos es determinista. */
uint32_t checksumOf(const Blob& b) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&b);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(Blob, checksum); i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

void setLive(const SettingsData& s) {
    portENTER_CRITICAL(&s_lock);
    if (!sameSettings(s_live, s)) { s_live = s; s_revision++; }
    portEXIT_CRITICAL(&s_lock);
}

}  // namespace

LoadResult begin() {
    Preferences p;
    LoadResult result = LoadResult::FIRST_BOOT;
    SettingsData loaded = defaultSettings();
    if (!p.begin(NVS_NAMESPACE, /*readOnly=*/false)) {
        result = LoadResult::NVS_ERROR;
    } else if (p.isKey(kKey)) {
        Blob b;
        memset(&b, 0, sizeof b);
        size_t n = p.getBytes(kKey, &b, sizeof b);
        bool ok = n == sizeof b && b.magic == kMagic && b.version == kVersion &&
                  b.checksum == checksumOf(b) && isValid(b.data);
        if (ok) { loaded = b.data; result = LoadResult::OK; }
        else    { result = LoadResult::CORRUPT; }
    }
    if (result != LoadResult::NVS_ERROR) p.end();

    portENTER_CRITICAL(&s_lock);
    s_live  = loaded;
    s_saved = loaded;
    s_revision++;
    portEXIT_CRITICAL(&s_lock);
    return result;
}

SettingsData get() {
    portENTER_CRITICAL(&s_lock);
    SettingsData s = s_live;
    portEXIT_CRITICAL(&s_lock);
    return s;
}

void set(const SettingsData& s) { setLive(sanitize(s)); }

bool save() {
    SettingsData snap = get();
    portENTER_CRITICAL(&s_lock);
    bool changed = !sameSettings(snap, s_saved);
    portEXIT_CRITICAL(&s_lock);
    if (!changed) return true;

    Blob b;
    memset(&b, 0, sizeof b);
    b.magic    = kMagic;
    b.version  = kVersion;
    b.data     = snap;
    b.checksum = checksumOf(b);

    Preferences p;
    if (!p.begin(NVS_NAMESPACE, false)) return false;
    bool ok = p.putBytes(kKey, &b, sizeof b) == sizeof b;
    p.end();
    if (ok) {
        portENTER_CRITICAL(&s_lock);
        s_saved = snap;
        s_revision++;            /* el indicador "sin guardar" tambien cambia */
        portEXIT_CRITICAL(&s_lock);
    }
    return ok;
}

void revert() {
    portENTER_CRITICAL(&s_lock);
    SettingsData s = s_saved;
    portEXIT_CRITICAL(&s_lock);
    setLive(s);
}

void resetDefaults() { setLive(defaultSettings()); }

bool dirty() {
    portENTER_CRITICAL(&s_lock);
    bool d = !sameSettings(s_live, s_saved);
    portEXIT_CRITICAL(&s_lock);
    return d;
}

uint32_t revision() {
    portENTER_CRITICAL(&s_lock);
    uint32_t r = s_revision;
    portEXIT_CRITICAL(&s_lock);
    return r;
}

const char* loadResultName(LoadResult r) {
    switch (r) {
        case LoadResult::OK:         return "NVS OK";
        case LoadResult::FIRST_BOOT: return "DEFAULTS";
        case LoadResult::CORRUPT:    return "CORRUPTA>DEF";
        default:                     return "ERROR NVS";
    }
}

}  // namespace settings
