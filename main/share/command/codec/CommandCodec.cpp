#include "CommandCodec.hpp"
#include "FrameCodec.hpp"
#include "KeyExchangeManager.hpp"
#include "arcana_cmd.pb.h"
#include "esp_log.h"
#include <pb_encode.h>
#include <pb_decode.h>
#include <cstring>

static const char* TAG = "CommandCodec";

namespace Arcana {
namespace Command {

// Compile-time: ensure FrameCodec payload limit accommodates max encrypted response
static_assert(CommandCodec::kVersionNoticeLen == FrameCodec::kOverhead + 1);
static_assert(FrameCodec::kMaxPayloadLen >= arcana_CmdResponse_size + CryptoEngine::kOverhead,
              "kMaxPayloadLen must accommodate max encrypted response");

static bool IsKeyExchange(const CommandResponse& rsp) {
    return rsp.ClusterId == Cluster::Security && rsp.Command == SecurityCmd::KeyExchange;
}

uint8_t CommandCodec::WireVersion() const {
    return mEncryptionEnabled ? FrameCodec::kVersionEncrypted : FrameCodec::kVersion;
}

esp_err_t CommandCodec::Init() {
#ifdef CONFIG_CMD_ENCRYPTION_ENABLED
    mEncryptionEnabled = true;
    ESP_LOGI(TAG, "Encryption enabled");

    uint8_t key[CryptoEngine::kKeyLen];
    // LCOV_EXCL_START — IEC 62304 §5.5.3. CONFIG_CMD_ENCRYPTION_PSK is a
    // compile-time string baked into the binary; it's validated by the
    // build system and is always a 64-char hex string in production. The
    // HexToKey failure return is unreachable from any built binary.
    if (!CryptoEngine::HexToKey(CONFIG_CMD_ENCRYPTION_PSK, key)) {
        ESP_LOGE(TAG, "Invalid PSK hex string");
        return ESP_ERR_INVALID_ARG;
    }
    // LCOV_EXCL_STOP

    mHandshake.SetKey(key);

    mCryptoMutex = xSemaphoreCreateMutex();
    if (!mCryptoMutex) {
        ESP_LOGE(TAG, "Failed to create crypto mutex");
        return ESP_ERR_NO_MEM;
    }
#else
    mEncryptionEnabled = false;
    ESP_LOGI(TAG, "Encryption disabled");
#endif

    ESP_LOGI(TAG, "Initialized (protobuf + %s)",
             mEncryptionEnabled ? "AES-256-CCM" : "plaintext");
    return ESP_OK;
}

void CommandCodec::SetKey(const uint8_t key[CryptoEngine::kKeyLen]) {
    if (!mEncryptionEnabled) return;
    // Under the crypto lock: a key exchange could be running on another task.
    if (mCryptoMutex) xSemaphoreTake(mCryptoMutex, portMAX_DELAY);
    mHandshake.SetKey(key);
    if (mCryptoMutex) xSemaphoreGive(mCryptoMutex);
    // The ECDH manager as well (auth tag + HKDF salt use the same key).
    if (mKeyExchangeMgr) {
        mKeyExchangeMgr->SetPsk(key);
    }
    ESP_LOGI(TAG, "Command key replaced with per-device key");
}

bool CommandCodec::DecryptRequest(CommandSource source, uint16_t connId, bool handshake,
                                  const uint8_t* in, size_t inLen,
                                  uint8_t* plain, size_t plainBufSize, size_t& plainLen) {
    if (!handshake) {
        return mKeyExchangeMgr && mKeyExchangeMgr->DecryptWithSession(
            source, connId, in, inLen, plain, plainBufSize, plainLen);
    }
    if (mCryptoMutex) xSemaphoreTake(mCryptoMutex, portMAX_DELAY);
    const bool ok = mHandshake.Decrypt(in, inLen, plain, plainBufSize, plainLen);
    if (mCryptoMutex) xSemaphoreGive(mCryptoMutex);
    return ok;
}

bool CommandCodec::EncryptResponse(const CommandResponse& rsp, const uint8_t* plain, size_t plainLen,
                                   uint8_t* out, size_t outBufSize, size_t& outLen) {
    if (!IsKeyExchange(rsp)) {
        return mKeyExchangeMgr && mKeyExchangeMgr->EncryptWithSession(
            rsp.Source, rsp.ConnectionId, plain, plainLen, out, outBufSize, outLen);
    }
    if (mCryptoMutex) xSemaphoreTake(mCryptoMutex, portMAX_DELAY);
    const bool ok = mHandshake.Encrypt(plain, plainLen, out, outBufSize, outLen);
    if (mCryptoMutex) xSemaphoreGive(mCryptoMutex);
    return ok;
}

bool CommandCodec::EncodeVersionNotice(const uint8_t* data, size_t len,
                                       uint8_t* buf, size_t bufSize, size_t& outLen) const {
    if (len < FrameCodec::kOverhead || data[2] == WireVersion()) return false;
    const uint8_t* payload = nullptr;
    size_t payloadLen = 0;
    uint8_t flags = 0;
    uint8_t streamId = 0;
    if (!FrameCodec::Deframe(data, len, payload, payloadLen, flags, streamId, data[2]) ||
        streamId == FrameCodec::kSidReserved) {   // never answer a notice with a notice
        return false;
    }
    const uint8_t mine = WireVersion();
    ESP_LOGW(TAG, "Client speaks version %u, this device speaks version %u", data[2], mine);
    return FrameCodec::Frame(&mine, 1, buf, bufSize, outLen, FrameCodec::kFlagFin,
                             FrameCodec::kSidReserved, mine);
}

bool CommandCodec::DecodeRequest(CommandSource source, uint16_t connId,
                                  const uint8_t* data, size_t len,
                                  CommandRequest& out) {
    // Deframe: strip header + verify CRC
    const uint8_t* framePayload = nullptr;
    size_t framePayloadLen = 0;
    uint8_t flags = 0;
    uint8_t streamId = 0;
    if (!FrameCodec::Deframe(data, len, framePayload, framePayloadLen, flags, streamId, WireVersion())) {
        return false;
    }
    const bool handshake = (flags & FrameCodec::kFlagHandshake) != 0;

    const uint8_t* pbData = framePayload;
    size_t pbLen = framePayloadLen;
    uint8_t plainBuf[arcana_CmdRequest_size];

    // Decrypt if encryption is enabled
    if (mEncryptionEnabled) {
        size_t plainLen = 0;
        if (!DecryptRequest(source, connId, handshake, framePayload, framePayloadLen,
                            plainBuf, sizeof(plainBuf), plainLen)) {
            ESP_LOGW(TAG, "Decryption failed (%s)", handshake ? "key exchange" : "session");
            return false;
        }
        pbData = plainBuf;
        pbLen = plainLen;
    }

    // Decode protobuf
    arcana_CmdRequest msg = arcana_CmdRequest_init_zero;
    pb_istream_t stream = pb_istream_from_buffer(pbData, pbLen);
    if (!pb_decode(&stream, arcana_CmdRequest_fields, &msg)) {
        ESP_LOGW(TAG, "Protobuf decode failed: %s", PB_GET_ERROR(&stream));
        return false;
    }

    // Validate cluster and command range before narrowing cast
    if (msg.cluster > 0xFF) {
        ESP_LOGW(TAG, "Cluster out of range: 0x%x", (unsigned)msg.cluster);
        return false;
    }
    if (msg.command > 0xFF) {
        ESP_LOGW(TAG, "Command out of range: 0x%x", (unsigned)msg.command);
        return false;
    }

    // One key for one purpose: the command key opens key exchanges only, a session carries
    // everything else.
    const bool isKeyExchange = msg.cluster == static_cast<uint32_t>(Cluster::Security) &&
                               msg.command == SecurityCmd::KeyExchange;
    if (mEncryptionEnabled && isKeyExchange != handshake) {
        ESP_LOGW(TAG, "Command 0x%02x/0x%02x refused: needs %s", (unsigned)msg.cluster,
                 (unsigned)msg.command, isKeyExchange ? "a key exchange frame" : "a session");
        return false;
    }

    // Map to CommandRequest
    out.Source = source;
    out.ConnectionId = connId;
    out.ClusterId = static_cast<Cluster>(msg.cluster);
    out.Command = static_cast<uint8_t>(msg.command);
    out.PayloadLen = static_cast<uint16_t>(msg.payload.size);
    out.StreamId = streamId;
    out.Fin = (flags & FrameCodec::kFlagFin) != 0;
    if (msg.payload.size > 0 && msg.payload.size <= kMaxRequestPayload) {
        memcpy(out.Payload, msg.payload.bytes, msg.payload.size);
    } else if (msg.payload.size > kMaxRequestPayload) {
        // LCOV_EXCL_START — IEC 62304 §5.5.3. The protobuf payload field
        // (arcana_CmdRequest_payload_t) is itself capped at 128 bytes
        // matching kMaxRequestPayload, so a well-formed CmdRequest can
        // never have payload.size > kMaxRequestPayload. This branch
        // protects against a future protobuf schema bump that widens
        // the payload field without also widening kMaxRequestPayload.
        ESP_LOGW(TAG, "Request payload too large: %u", (unsigned)msg.payload.size);
        return false;
        // LCOV_EXCL_STOP
    }

    ESP_LOGD(TAG, "Decoded request: cluster=0x%02x cmd=0x%02x payload=%u bytes",
             msg.cluster, msg.command, (unsigned)msg.payload.size);
    return true;
}

bool CommandCodec::EncodeResponse(const CommandResponse& rsp,
                                   uint8_t* buf, size_t bufSize, size_t& outLen) {
    // Install the session before the response goes out. If that fails the client must not
    // believe in a session, so it gets an error.
    if (mEncryptionEnabled && IsKeyExchange(rsp) && rsp.Status == kStatusOk &&
        !(mKeyExchangeMgr && mKeyExchangeMgr->InstallPendingSession(rsp.Source, rsp.ConnectionId))) {
        CommandResponse failed = rsp;
        failed.Status = kStatusError;
        failed.PayloadLen = 0;
        return EncodeResponse(failed, buf, bufSize, outLen);
    }

    // Map CommandResponse to protobuf struct
    arcana_CmdResponse msg = arcana_CmdResponse_init_zero;
    msg.cluster = static_cast<uint32_t>(rsp.ClusterId);
    msg.command = static_cast<uint32_t>(rsp.Command);
    msg.status = rsp.Status;
    msg.payload.size = rsp.PayloadLen;
    if (rsp.PayloadLen > 0) {
        memcpy(msg.payload.bytes, rsp.Payload, rsp.PayloadLen);
    }

    // Encode protobuf
    uint8_t pbBuf[arcana_CmdResponse_size];
    pb_ostream_t stream = pb_ostream_from_buffer(pbBuf, sizeof(pbBuf));
    if (!pb_encode(&stream, arcana_CmdResponse_fields, &msg)) {
        // LCOV_EXCL_START — IEC 62304 §5.5.3. pb_encode failure on a
        // statically-sized destination buffer that exactly matches the
        // protobuf max size requires nanopb-internal corruption; the
        // guard exists for memory-corruption defense in depth.
        ESP_LOGW(TAG, "Protobuf encode failed: %s", PB_GET_ERROR(&stream));
        return false;
        // LCOV_EXCL_STOP
    }
    size_t pbLen = stream.bytes_written;

    // Inner buffer for pre-frame payload (encrypted or plaintext)
    // Max: protobuf + crypto overhead
    uint8_t innerBuf[arcana_CmdResponse_size + CryptoEngine::kOverhead];
    size_t innerLen = 0;

    // Encrypt if enabled
    if (mEncryptionEnabled) {
        if (!EncryptResponse(rsp, pbBuf, pbLen, innerBuf, sizeof(innerBuf), innerLen)) {
            ESP_LOGW(TAG, "Encryption failed, response dropped");
            return false;
        }
    } else {
        memcpy(innerBuf, pbBuf, pbLen);
        innerLen = pbLen;
    }

    // Frame: wrap inner payload with header + CRC
    uint8_t flags = rsp.Fin ? FrameCodec::kFlagFin : 0;
    if (mEncryptionEnabled && IsKeyExchange(rsp)) flags |= FrameCodec::kFlagHandshake;
    if (!FrameCodec::Frame(innerBuf, innerLen, buf, bufSize, outLen, flags,
                           rsp.StreamId, WireVersion())) {
        return false;
    }

    ESP_LOGD(TAG, "Encoded response: cluster=0x%02x cmd=0x%02x status=%d wire=%zu bytes",
             msg.cluster, msg.command, msg.status, outLen);
    return true;
}

} // namespace Command
} // namespace Arcana
