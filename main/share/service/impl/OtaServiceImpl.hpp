#pragma once

#include "OtaService.hpp"

namespace Arcana {

class OtaServiceImpl : public OtaService {
public:
    static OtaServiceImpl& getInstance();

    bool startUpdate(const char* host, uint16_t port,
                     const char* path, uint32_t expectedSize,
                     uint32_t expectedCrc32) override;

    uint8_t getProgress() const override { return mProgress; }
    bool isActive() const override { return mActive; }
    uint8_t getLastError() const override { return mLastError; }
    bool confirmRunningImage() override;

    /// trustedPub = raw P-256 x||y the image signature must verify against.
    /// Production uses getInstance() (Crypto::kFirmwarePub); host tests pass a
    /// throw-away key generated in the test.
    explicit OtaServiceImpl(const uint8_t* trustedPub) : mTrustedPub(trustedPub) {}

private:
    bool fail(uint8_t err);

    const uint8_t* mTrustedPub;
    volatile uint8_t mProgress = 0;
    volatile bool mActive = false;
    volatile uint8_t mLastError = kErrNone;
};

} // namespace Arcana
