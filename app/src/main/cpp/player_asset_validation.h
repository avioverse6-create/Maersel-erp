#pragma once
#include <android/asset_manager.h>
#include <android/log.h>
#include <cstdint>
#include <cstring>

namespace maersel_assets {
static inline bool probe(AAssetManager* manager, const char* path,
                         const char* signature, size_t signatureLength) {
    if (!manager) return false;
    AAsset* asset = AAssetManager_open(manager, path, AASSET_MODE_BUFFER);
    if (!asset) {
        __android_log_print(ANDROID_LOG_WARN, "MaerselAssets",
                            "MISSING asset: %s", path);
        return false;
    }
    const off_t length = AAsset_getLength(asset);
    unsigned char bytes[16] = {};
    const int read = AAsset_read(asset, bytes, sizeof(bytes));
    AAsset_close(asset);
    const bool valid = length >= static_cast<off_t>(signatureLength) &&
                       read >= static_cast<int>(signatureLength) &&
                       std::memcmp(bytes, signature, signatureLength) == 0;
    __android_log_print(valid ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
                        "MaerselAssets", "%s: %s (%ld bytes)",
                        valid ? "OK" : "INVALID", path,
                        static_cast<long>(length));
    return valid;
}

// RenderWare files are checked before a renderer attempts to consume them.
// DFF/TXD use a top-level chunk header; ANP3 and VER2 are package signatures.
static inline void validatePlayerPack(AAssetManager* manager) {
    const bool dff = probe(manager, "models/player/wmydrug.dff", "\x10\x00\x00\x00", 4);
    const bool txd = probe(manager, "textures/player/wmydrug.txd", "\x16\x00\x00\x00", 4);
    const bool ifp = probe(manager, "animations/ped.ifp", "ANP3", 4);
    const bool img = probe(manager, "animations/anim.img", "VER2", 4);
    __android_log_print(ANDROID_LOG_INFO, "MaerselAssets",
                        "Player resource pack: DFF=%d TXD=%d IFP=%d IMG=%d",
                        dff, txd, ifp, img);
}
} // namespace maersel_assets
