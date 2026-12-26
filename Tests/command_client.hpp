#pragma once
// Client side of the command channel for host tests: key exchange, then encrypted requests.
// The keys are derived here from the labels in the protocol, not from the firmware's
// CommandKeys.hpp; Tests/vectors/command_v2.txt (written by the Python client) pins both.
// -DARCANA_CONTROL_OLD speaks frame version 1 (one key for everything), for control runs
// against sources from before version 2.
#include <gtest/gtest.h>
#include <string>
#include <vector>
#include "CommandTypes.hpp"
#include "CryptoEngine.hpp"
#include "CryptoMac.hpp"
#include "EcdhShared.hpp"
#include "EspRng.hpp"
#include "FrameCodec.hpp"
#include "mbedtls/ecp.h"

namespace TestClient {

using Bytes = std::vector<uint8_t>;
using Arcana::Command::CryptoEngine;
using Arcana::Command::FrameCodec;

struct Response { uint8_t cluster = 0, command = 0, status = 0; Bytes payload; };

inline Bytes hkdf(const Bytes& ikm, const Bytes& salt, const std::string& info) {
    Bytes out(32);
    EXPECT_TRUE(Arcana::Crypto::HkdfSha256(ikm.data(), ikm.size(), salt.data(), salt.size(),
        reinterpret_cast<const uint8_t*>(info.data()), info.size(), out.data(), out.size()));
    return out;
}
inline Bytes seal(CryptoEngine& e, const Bytes& plain) {
    Bytes out(plain.size() + CryptoEngine::kOverhead);
    size_t n = 0;
    EXPECT_TRUE(e.Encrypt(plain.data(), plain.size(), out.data(), out.size(), n));
    return out;
}
inline bool open(CryptoEngine& e, const Bytes& in, Bytes& plain) {
    plain.assign(in.size(), 0);
    size_t n = 0;
    const bool ok = e.Decrypt(in.data(), in.size(), plain.data(), plain.size(), n);
    plain.resize(ok ? n : 0);
    return ok;
}
inline Bytes payloadOf(const Bytes& frame) {
    return frame.size() < FrameCodec::kOverhead ? Bytes{} : Bytes(frame.begin() + 7, frame.end() - 2);
}
inline Bytes frameOf(const Bytes& payload, uint8_t version, uint8_t flags = 1, uint8_t sid = 0) {
    Bytes f = {0xAC, 0xDA, version, flags, sid, uint8_t(payload.size()), uint8_t(payload.size() >> 8)};
    f.insert(f.end(), payload.begin(), payload.end());
    const uint16_t crc = FrameCodec::crc16(f.data(), f.size());
    f.push_back(uint8_t(crc));
    f.push_back(uint8_t(crc >> 8));
    return f;
}
// All lengths and values in these tests fit one varint byte, except as handled below.
inline Bytes request(uint8_t cluster, uint8_t command, const Bytes& payload = {}) {
    Bytes pb;
    if (cluster) { pb.push_back(0x08); pb.push_back(cluster); }
    if (command) { pb.push_back(0x10); pb.push_back(command); }
    if (!payload.empty()) {
        pb.push_back(0x1A);
        pb.push_back(uint8_t(payload.size()));
        pb.insert(pb.end(), payload.begin(), payload.end());
    }
    return pb;
}
inline Response parse(const Bytes& pb) {
    Response r;
    for (size_t i = 0; i + 1 < pb.size();) {
        const uint8_t tag = pb[i++];
        size_t v = 0;
        for (int shift = 0; i < pb.size(); shift += 7) {
            v |= size_t(pb[i] & 0x7F) << shift;
            if (!(pb[i++] & 0x80)) break;
        }
        if (tag == 0x08) r.cluster = uint8_t(v);
        if (tag == 0x10) r.command = uint8_t(v);
        if (tag == 0x18) r.status = uint8_t(v);
        if (tag == 0x22) { r.payload.assign(pb.begin() + i, pb.begin() + std::min(i + v, pb.size())); i += v; }
    }
    return r;
}

class Client {
public:
#ifdef ARCANA_CONTROL_OLD
    static constexpr uint8_t kVersion = 1;
#else
    static constexpr uint8_t kVersion = 2;
#endif
    explicit Client(Bytes commandKey, const Bytes& privateKey = {}) : mKey(std::move(commandKey)) {
        mbedtls_ecp_group_init(&mGroup);
        mbedtls_mpi_init(&mPrivate);
        mbedtls_ecp_point q;
        mbedtls_ecp_point_init(&q);
        EXPECT_EQ(mbedtls_ecp_group_load(&mGroup, MBEDTLS_ECP_DP_SECP256R1), 0);
        if (privateKey.empty()) {
            EXPECT_EQ(mbedtls_ecp_gen_keypair(&mGroup, &mPrivate, &q, Arcana::Crypto::EspRngCallback, nullptr), 0);
        } else {
            EXPECT_EQ(mbedtls_mpi_read_binary(&mPrivate, privateKey.data(), 32), 0);
            EXPECT_EQ(mbedtls_ecp_mul(&mGroup, &q, &mPrivate, &mGroup.G, Arcana::Crypto::EspRngCallback, nullptr), 0);
        }
        uint8_t raw[65];
        size_t n = 0;
        EXPECT_EQ(mbedtls_ecp_point_write_binary(&mGroup, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &n, raw, sizeof raw), 0);
        mPublic.assign(raw + 1, raw + 65);
        mbedtls_ecp_point_free(&q);
        EXPECT_EQ(mCommandKeyEngine.Init(mKey.data()), ESP_OK);
    }
    ~Client() { mbedtls_mpi_free(&mPrivate); mbedtls_ecp_group_free(&mGroup); }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    const Bytes& publicKey() const { return mPublic; }

    // Any request under the command key instead of a session.
    Bytes underCommandKey(const Bytes& pb, const Bytes& salt = {}) {
#ifdef ARCANA_CONTROL_OLD
        (void)salt;
        return frameOf(seal(mCommandKeyEngine, pb), 1);
#else
        Bytes s = salt;
        if (s.empty()) { s.resize(16); esp_fill_random(s.data(), s.size()); }
        CryptoEngine e;
        EXPECT_EQ(e.Init(hkdf(mKey, s, "ARCANA-HANDSHAKE-V2-C2D").data()), ESP_OK);
        const Bytes sealed = seal(e, pb);
        s.insert(s.end(), sealed.begin(), sealed.end());
        return frameOf(s, 2, 0x03);
#endif
    }
    Bytes keyExchange(const Bytes& salt = {}) { return underCommandKey(request(4, 1, mPublic), salt); }

    // The key exchange response without judging it.
    bool openHandshake(const Bytes& frame, Response& rsp) {
        Bytes payload = payloadOf(frame), plain;
#ifdef ARCANA_CONTROL_OLD
        if (!open(mCommandKeyEngine, payload, plain)) return false;
#else
        if (payload.size() < 28 || !(frame[3] & 0x02)) return false;
        CryptoEngine e;
        const Bytes salt(payload.begin(), payload.begin() + 16);
        EXPECT_EQ(e.Init(hkdf(mKey, salt, "ARCANA-HANDSHAKE-V2-D2C").data()), ESP_OK);
        if (!open(e, Bytes(payload.begin() + 16, payload.end()), plain)) return false;
#endif
        rsp = parse(plain);
        return true;
    }
    bool acceptKeyExchange(const Bytes& frame) {
        Response rsp;
        if (!openHandshake(frame, rsp) || rsp.status != 0 || rsp.payload.size() != 96) return false;
        const Bytes devicePub(rsp.payload.begin(), rsp.payload.begin() + 64);
        Bytes both = devicePub;
        both.insert(both.end(), mPublic.begin(), mPublic.end());
        uint8_t tag[32];
        Arcana::Crypto::HmacSha256(mKey.data(), mKey.size(), both.data(), both.size(), tag);
        if (memcmp(tag, rsp.payload.data() + 64, 32) != 0) return false;

        mbedtls_ecp_point peer;
        mbedtls_mpi z;
        mbedtls_ecp_point_init(&peer);
        mbedtls_mpi_init(&z);
        Bytes raw = {0x04};
        raw.insert(raw.end(), devicePub.begin(), devicePub.end());
        EXPECT_EQ(mbedtls_ecp_point_read_binary(&mGroup, &peer, raw.data(), raw.size()), 0);
        EXPECT_EQ(Arcana::Crypto::EcdhComputeShared(&mGroup, &z, &peer, &mPrivate, Arcana::Crypto::EspRngCallback, nullptr), 0);
        Bytes shared(32);
        EXPECT_EQ(mbedtls_mpi_write_binary(&z, shared.data(), 32), 0);
        mbedtls_mpi_free(&z);
        mbedtls_ecp_point_free(&peer);
#ifdef ARCANA_CONTROL_OLD
        const Bytes c2d = hkdf(shared, mKey, "ARCANA-SESSION"), d2c = c2d;
#else
        const Bytes c2d = hkdf(shared, mKey, "ARCANA-SESSION-V2-C2D"), d2c = hkdf(shared, mKey, "ARCANA-SESSION-V2-D2C");
#endif
        return mTx.Init(c2d.data()) == ESP_OK && mRx.Init(d2c.data()) == ESP_OK && mTxCheck.Init(c2d.data()) == ESP_OK;
    }

    Bytes command(uint8_t cluster, uint8_t cmd, const Bytes& payload = {}, uint8_t sid = 0) {
        return frameOf(seal(mTx, request(cluster, cmd, payload)), kVersion, 1, sid);
    }
    bool openResponse(const Bytes& frame, Response& rsp) {
        Bytes plain;
        if (!open(mRx, payloadOf(frame), plain)) return false;
        rsp = parse(plain);
        return true;
    }
    // True if this device frame was sealed with the key the client sends with.
    bool usesSendingKey(const Bytes& frame) {
        Bytes plain;
        return open(mTxCheck, payloadOf(frame), plain);
    }

private:
    Bytes mKey, mPublic;
    mbedtls_ecp_group mGroup;
    mbedtls_mpi mPrivate;
    CryptoEngine mCommandKeyEngine, mTx, mRx, mTxCheck;
};

} // namespace TestClient
