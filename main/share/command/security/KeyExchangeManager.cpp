#include "KeyExchangeManager.hpp"
#include "CommandKeys.hpp"
#include "EspRng.hpp"
#include "esp_log.h"

// mbedtls 4.0 (IDF 6.0+) gates the legacy mbedtls_* low-level crypto APIs
// behind this macro. Define BEFORE pulling in the private headers.
// Note: mbedtls_entropy_* / mbedtls_ctr_drbg_* are GONE in 4.0 (PSA Crypto
// owns randomness now); we wrap esp_fill_random() via EspRng.hpp instead.
#ifndef MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#endif
#include "mbedtls/ecp.h"
#include "EcdhShared.hpp"
#include <cstring>

static const char* TAG = "KeyExchangeMgr";

namespace Arcana {
namespace Command {

KeyExchangeManager::KeyExchangeManager() = default;

KeyExchangeManager::~KeyExchangeManager() {
    if (mMutex) {
        vSemaphoreDelete(mMutex);
    }
}

esp_err_t KeyExchangeManager::Init(const uint8_t psk[CryptoEngine::kKeyLen]) {
    memcpy(mPsk, psk, CryptoEngine::kKeyLen);
    mMutex = xSemaphoreCreateMutex();
    if (!mMutex) {
        ESP_LOGE(TAG, "Failed to create mutex");
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Initialized (max %d sessions)", kMaxSessions);
    return ESP_OK;
}

void KeyExchangeManager::SetPsk(const uint8_t psk[CryptoEngine::kKeyLen]) {
    if (mMutex) xSemaphoreTake(mMutex, portMAX_DELAY);
    memcpy(mPsk, psk, CryptoEngine::kKeyLen);
    // Drop every session/pending — they were authenticated under the old PSK.
    for (auto& s : mSessions) {
        s.Active = false;
    }
    mPending.Valid = false;
    if (mMutex) xSemaphoreGive(mMutex);
    ESP_LOGI(TAG, "PSK replaced (per-device key); sessions cleared");
}

KeyExchangeManager::Session* KeyExchangeManager::Find(CommandSource source, uint16_t connId,
                                                      bool candidate) {
    for (auto& s : mSessions) {
        if (s.Active && s.Candidate == candidate && s.Source == source && s.ConnId == connId) {
            return &s;
        }
    }
    return nullptr;
}

KeyExchangeManager::Session* KeyExchangeManager::FreeSlot(bool candidate) {
    Session* free = nullptr;
    int established = 0;
    for (auto& s : mSessions) {
        if (!s.Active) {
            free = &s;
        } else if (!s.Candidate) {
            ++established;
        }
    }
    return (candidate || established < kMaxSessions) ? free : nullptr;
}

void KeyExchangeManager::Promote(Session& candidate) {
    if (Session* old = Find(candidate.Source, candidate.ConnId, false)) {
        old->Active = false;
    }
    candidate.Candidate = false;
    ESP_LOGI(TAG, "Session replaced: source=%d connId=%u",
             static_cast<int>(candidate.Source), candidate.ConnId);
}

bool KeyExchangeManager::PerformKeyExchange(CommandSource source, uint16_t connId,
                                             const uint8_t clientPub[64],
                                             uint8_t serverPub[64], uint8_t authTag[32]) {
    xSemaphoreTake(mMutex, portMAX_DELAY);
    const bool inSession = source != CommandSource::MQTT && Find(source, connId, false);
    const bool inProgress = mPending.Valid &&
                            mPending.Source == source &&
                            mPending.ConnId == connId &&
                            xTaskGetTickCount() - mPending.StagedAt < kPendingLifetime;
    xSemaphoreGive(mMutex);
    if (inSession || inProgress) {
        ESP_LOGW(TAG, "Session already %s for source=%d connId=%u, rejecting KE",
                 inSession ? "active" : "pending", static_cast<int>(source), connId);
        return false;
    }

    uint8_t shared[32];
    if (!ComputeShared(clientPub, serverPub, shared)) {
        return false;
    }

    // Session keys: HKDF(ikm = shared, salt = PSK), one label per direction.
    PendingSession pending;
    if (!DeriveKey(shared, sizeof(shared), mPsk, sizeof(mPsk), kInfoSessionC2D, pending.RxKey) ||
        !DeriveKey(shared, sizeof(shared), mPsk, sizeof(mPsk), kInfoSessionD2C, pending.TxKey)) {
        return false; // LCOV_EXCL_LINE — DeriveKey only fails for a label over 255 bytes
    }

    // Auth tag: HMAC-SHA256(PSK, serverPub || clientPub)
    uint8_t authData[2 * kPubKeyLen];
    memcpy(authData, serverPub, kPubKeyLen);
    memcpy(authData + kPubKeyLen, clientPub, kPubKeyLen);
    Crypto::HmacSha256(mPsk, sizeof(mPsk), authData, sizeof(authData), authTag);

    pending.Valid = true;
    pending.Source = source;
    pending.ConnId = connId;
    pending.StagedAt = xTaskGetTickCount();
    xSemaphoreTake(mMutex, portMAX_DELAY);
    mPending = pending;
    xSemaphoreGive(mMutex);

    ESP_LOGI(TAG, "Key exchange computed for source=%d connId=%u",
             static_cast<int>(source), connId);
    return true;
}

bool KeyExchangeManager::ComputeShared(const uint8_t clientPub[64], uint8_t serverPub[64],
                                       uint8_t shared[32]) {
    // RNG: hardware TRNG via esp_fill_random (no need to seed CTR_DRBG —
    // mbedtls 4.0 removed the CTR_DRBG / entropy modules in favour of PSA).
    int ret = 0;

    // Setup ECP group
    mbedtls_ecp_group grp;
    mbedtls_mpi d;           // server private key
    mbedtls_ecp_point Q;     // server public key
    mbedtls_ecp_point Qp;    // client public key
    mbedtls_mpi z;            // shared secret

    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d);
    mbedtls_ecp_point_init(&Q);
    mbedtls_ecp_point_init(&Qp);
    mbedtls_mpi_init(&z);

    bool ok = false;

    do {
        ret = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1);
        if (ret != 0) {
            ESP_LOGE(TAG, "ecp_group_load failed: -0x%04x", (unsigned)-ret);
            break;
        }

        // Generate server keypair
        ret = mbedtls_ecp_gen_keypair(&grp, &d, &Q,
                                       Crypto::EspRngCallback, nullptr);
        if (ret != 0) {
            ESP_LOGE(TAG, "ecp_gen_keypair failed: -0x%04x", (unsigned)-ret);
            break;
        }

        // Load client public key (raw x||y, 32 bytes each, big-endian)
        ret = mbedtls_mpi_read_binary(&Qp.MBEDTLS_PRIVATE(X), clientPub, 32);
        if (ret != 0) break;
        ret = mbedtls_mpi_read_binary(&Qp.MBEDTLS_PRIVATE(Y), clientPub + 32, 32);
        if (ret != 0) break;
        ret = mbedtls_mpi_lset(&Qp.MBEDTLS_PRIVATE(Z), 1);
        if (ret != 0) break;

        // Validate client public key
        ret = mbedtls_ecp_check_pubkey(&grp, &Qp);
        if (ret != 0) {
            ESP_LOGE(TAG, "Invalid client public key: -0x%04x", (unsigned)-ret);
            break;
        }

        // Compute shared secret. 不用 mbedtls_ecdh_compute_shared —— IDF 6.0.2
        // 移除了 mbedtls/private/ecdh.h,理由與替代做法見 EcdhShared.hpp。
        ret = Crypto::EcdhComputeShared(&grp, &z, &Qp, &d,
                                        Crypto::EspRngCallback, nullptr);
        if (ret != 0) {
            ESP_LOGE(TAG, "ecdh shared-secret failed: -0x%04x", (unsigned)-ret);
            break;
        }

        ret = mbedtls_mpi_write_binary(&z, shared, 32);
        if (ret != 0) break;

        // Export server public key to bytes (x||y)
        ret = mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(X), serverPub, 32);
        if (ret != 0) break;
        ret = mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(Y), serverPub + 32, 32);
        if (ret != 0) break;

        ok = true;
    } while (false);

    // Cleanup
    mbedtls_mpi_free(&z);
    mbedtls_ecp_point_free(&Qp);
    mbedtls_ecp_point_free(&Q);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&grp);

    return ok;
}

bool KeyExchangeManager::InstallPendingSession(CommandSource source, uint16_t connId) {
    xSemaphoreTake(mMutex, portMAX_DELAY);

    if (!mPending.Valid || mPending.Source != source || mPending.ConnId != connId) {
        xSemaphoreGive(mMutex);
        ESP_LOGW(TAG, "No pending session for source=%d connId=%u",
                 static_cast<int>(source), connId);
        return false;
    }

    mPending.Valid = false;

    const bool replaces = Find(source, connId, false) != nullptr;
    Session* slot = replaces ? Find(source, connId, true) : nullptr;   // an unused candidate
    if (!slot) {
        slot = FreeSlot(replaces);
    }
    if (!slot) {
        xSemaphoreGive(mMutex);
        ESP_LOGE(TAG, "No free session slot");
        return false;
    }

    slot->Active = false;
    if (slot->Rx.Init(mPending.RxKey) != ESP_OK || slot->Tx.Init(mPending.TxKey) != ESP_OK) {
        xSemaphoreGive(mMutex);
        ESP_LOGE(TAG, "Session CryptoEngine init failed");
        return false;
    }
    slot->Active = true;
    slot->Candidate = replaces;
    slot->Source = source;
    slot->ConnId = connId;
    xSemaphoreGive(mMutex);

    ESP_LOGI(TAG, "Session %s: source=%d connId=%u", replaces ? "waiting" : "installed",
             static_cast<int>(source), connId);
    return true;
}

bool KeyExchangeManager::HasSession(CommandSource source, uint16_t connId) {
    xSemaphoreTake(mMutex, portMAX_DELAY);
    const bool found = Find(source, connId, false) != nullptr;
    xSemaphoreGive(mMutex);
    return found;
}

bool KeyExchangeManager::DecryptWithSession(CommandSource source, uint16_t connId,
                                             const uint8_t* in, size_t inLen,
                                             uint8_t* plain, size_t plainBufSize, size_t& plainLen) {
    xSemaphoreTake(mMutex, portMAX_DELAY);
    bool ok = false;
    // The candidate first: only a message under its own key gets through.
    if (Session* next = Find(source, connId, true)) {
        ok = next->Rx.Decrypt(in, inLen, plain, plainBufSize, plainLen);
        if (ok) Promote(*next);
    }
    if (!ok) {
        Session* current = Find(source, connId, false);
        ok = current && current->Rx.Decrypt(in, inLen, plain, plainBufSize, plainLen);
    }
    xSemaphoreGive(mMutex);
    return ok;
}

bool KeyExchangeManager::EncryptWithSession(CommandSource source, uint16_t connId,
                                             const uint8_t* plain, size_t plainLen,
                                             uint8_t* out, size_t outBufSize, size_t& outLen) {
    xSemaphoreTake(mMutex, portMAX_DELAY);
    Session* current = Find(source, connId, false);
    const bool ok = current && current->Tx.Encrypt(plain, plainLen, out, outBufSize, outLen);
    xSemaphoreGive(mMutex);
    return ok;
}

void KeyExchangeManager::RemoveSession(CommandSource source, uint16_t connId) {
    xSemaphoreTake(mMutex, portMAX_DELAY);

    for (auto& s : mSessions) {
        if (s.Active && s.Source == source && s.ConnId == connId) {
            s.Active = false;
            ESP_LOGI(TAG, "Session removed: source=%d connId=%u",
                     static_cast<int>(source), connId);
        }
    }

    // Also invalidate pending if it matches
    if (mPending.Valid && mPending.Source == source && mPending.ConnId == connId) {
        mPending.Valid = false;
    }

    xSemaphoreGive(mMutex);
}

} // namespace Command
} // namespace Arcana
