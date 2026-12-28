#include <gtest/gtest.h>
#include "impl/HttpUploadServiceImpl.hpp"
#include "impl/AtsStorageServiceImpl.hpp"   // stub
#include "impl/RegistrationServiceImpl.hpp"
#include "impl/IoServiceImpl.hpp"           // stub
#include "esp_http_client.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

using namespace Arcana::Upload;
using namespace Arcana::Registration;

class HttpUploadServiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        http_test_reset();
        Arcana::Storage::AtsStorageServiceImpl::getInstance().test_reset();
        Arcana::Io::IoServiceImpl::getInstance().test_reset();

        // Dependencies are injected the way AppContainer::wireServices() does it.
        RegistrationServiceImpl::getInstance().input.Storage =
            &Arcana::Storage::AtsStorageServiceImpl::getInstance();
        auto& up = HttpUploadServiceImpl::getInstance();
        up.input.Storage = &Arcana::Storage::AtsStorageServiceImpl::getInstance();
        up.input.Registration = &RegistrationServiceImpl::getInstance();
        up.input.Io = &Arcana::Io::IoServiceImpl::getInstance();

        // Force-invalidate registration creds
        http_test_set_perform_result(ESP_FAIL);
        RegistrationServiceImpl::getInstance().refreshToken();
        http_test_reset();
    }

    // Card files, in the directory the mocked read port opens
    static std::string cardPath(const char* name) { return std::string(HOST_SDCARD_DIR "/") + name; }
    void writeFile(const char* name, const uint8_t* data, size_t len) {
        FILE* fp = fopen(cardPath(name).c_str(), "wb");
        ASSERT_NE(fp, nullptr) << "cannot write " << cardPath(name);
        EXPECT_EQ(fwrite(data, 1, len, fp), len);
        fclose(fp);
    }
    void removeFile(const char* name) { unlink(cardPath(name).c_str()); }

    static std::vector<uint8_t> uploaded() {
        int len = 0;
        const uint8_t* p = http_test_get_uploaded(&len);
        return {p, p + len};
    }
    static void respond(const char* body, int status) {
        http_test_set_response(reinterpret_cast<const uint8_t*>(body), (int)strlen(body), status);
    }
    // Registers the device with this upload token
    static void loadToken(const char* token) {
        uint8_t buf[256] = {0};
        auto& reg = RegistrationServiceImpl::getInstance();
        memcpy(buf, reg.deviceId(), 12);
        strcpy((char*)buf + 72, "broker.example.com");
        strcpy((char*)buf + 110, token);
        buf[218] = 0xCE; buf[219] = 0xED;
        auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
        storage.test_setLoadOk(true);
        storage.test_setLoadData(buf, 256);
        ASSERT_TRUE(reg.loadCredentials());
    }
};

// ── Singleton ───────────────────────────────────────────────────────────────

TEST_F(HttpUploadServiceTest, GetInstanceReturnsSingleton) {
    auto& a = HttpUploadServiceImpl::getInstance();
    auto& b = HttpUploadServiceImpl::getInstance();
    EXPECT_EQ(&a, &b);
}

TEST_F(HttpUploadServiceTest, ProgressInitiallyZero) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& p = svc.progress();
    EXPECT_EQ(p.bytesSent, 0u);
}

// ── uploadPendingFiles early-exit ──────────────────────────────────────────

TEST_F(HttpUploadServiceTest, UploadPendingFilesReturnsZeroWhenStorageNotReady) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    Arcana::Storage::AtsStorageServiceImpl::getInstance().test_setReady(false);
    EXPECT_EQ(svc.uploadPendingFiles(), 0);
}

TEST_F(HttpUploadServiceTest, UploadPendingFilesAllFailWithoutFiles) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(0);

    // No sensor.ats / device.ats files exist → all uploads fail
    removeFile("sensor.ats");
    removeFile("device.ats");

    // Token refresh will fail (http perform fails)
    http_test_set_perform_result(ESP_FAIL);
    EXPECT_EQ(svc.uploadPendingFiles(), 0);
}

// ── uploadFile early-exit ───────────────────────────────────────────────────

TEST_F(HttpUploadServiceTest, UploadFileNonexistentReturnsFalse) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    removeFile("nonexistent.ats");
    EXPECT_FALSE(svc.uploadFile("nonexistent.ats", "DEV001", "tok|9999|sig"));
}

TEST_F(HttpUploadServiceTest, UploadFileEmptyFileReturnsFalse) {
    // Create an empty file
    writeFile("empty.ats", nullptr, 0);

    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_FALSE(svc.uploadFile("empty.ats", "DEV001", "tok|9999|sig"));

    removeFile("empty.ats");
}

// ── Cancel handling ─────────────────────────────────────────────────────────

TEST_F(HttpUploadServiceTest, CancelDuringUploadStops) {
    // Create a file with some content
    uint8_t data[2048];
    memset(data, 0xAB, sizeof(data));
    writeFile("data.ats", data, sizeof(data));

    Arcana::Io::IoServiceImpl::getInstance().test_setCancelRequested(true);

    auto& svc = HttpUploadServiceImpl::getInstance();
    // Upload returns false because esp_http_client_open returns OK but the
    // cancel check inside the write loop trips. Acceptable: just verify no
    // crash and result is false.
    bool result = svc.uploadFile("data.ats", "DEV001", "tok|9999|sig");
    EXPECT_FALSE(result);

    Arcana::Io::IoServiceImpl::getInstance().test_setCancelRequested(false);
    removeFile("data.ats");
}

// ── Progress callback ──────────────────────────────────────────────────────

static int s_cbCalls = 0;
static void test_progress_cb(uint8_t /*current*/, uint8_t /*total*/,
                              uint32_t /*bytes*/, uint32_t /*totalBytes*/,
                              void* /*ctx*/) {
    s_cbCalls++;
}

TEST_F(HttpUploadServiceTest, ProgressCallbackInvocation) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    s_cbCalls = 0;
    svc.setProgressCallback(test_progress_cb, nullptr);
    SUCCEED();  // setter is no-op-tested; firing requires a real upload
}

TEST_F(HttpUploadServiceTest, ProgressCallbackFiresDuringUpload) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    s_cbCalls = 0;
    svc.setProgressCallback(test_progress_cb, nullptr);

    // Small file so the upload write loop runs at least once
    uint8_t data[2048];
    memset(data, 0xCC, sizeof(data));
    writeFile("progress.ats", data, sizeof(data));

    // queryServerOffset returns 0 (404)
    const char* body = "404";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body), 3, 404);

    (void)svc.uploadFile("progress.ats", "DEV001", "tok|9999|sig");

    // notifyProgress() should have invoked the callback at least once during
    // the write loop (covers HttpUploadServiceImpl.hpp L31-32 inline body).
    EXPECT_GT(s_cbCalls, 0);

    svc.setProgressCallback(nullptr, nullptr);
    removeFile("progress.ats");
}

TEST_F(HttpUploadServiceTest, SetProgressCallbackNullClears) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    svc.setProgressCallback(nullptr, nullptr);
    SUCCEED();
}

// ── queryServerOffset response parsing (via uploadFile path) ───────────────
//
// uploadFile() calls queryServerOffset() before opening the upload stream.
// The mock streams the queryServerOffset response, then streams the upload
// response. We use the same canned response for both — the queryServerOffset
// just needs to return *some* valid value (or 0 to start fresh).

TEST_F(HttpUploadServiceTest, UploadFileSizeMatchesServerSizeSkipsUpload) {
    // 100-byte file
    uint8_t data[100];
    memset(data, 0x42, sizeof(data));
    writeFile("done.ats", data, sizeof(data));

    // Server responds with {"size":100} → queryServerOffset returns 100,
    // which equals fileSize → upload returns true without uploading
    const char* json = "{\"size\":100}";
    http_test_set_response(reinterpret_cast<const uint8_t*>(json),
                           (int)strlen(json), 200);

    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_TRUE(svc.uploadFile("done.ats", "DEV001", "tok|9999|sig"));

    removeFile("done.ats");
}

TEST_F(HttpUploadServiceTest, UploadFileResume404TreatedAsZeroOffset) {
    // 200-byte file
    uint8_t data[200];
    memset(data, 0x55, sizeof(data));
    writeFile("new.ats", data, sizeof(data));

    // Server returns 404 → queryServerOffset returns 0 → full upload attempted.
    // The upload write loop will succeed against the same canned response.
    const char* body = "not found";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body),
                           (int)strlen(body), 404);

    auto& svc = HttpUploadServiceImpl::getInstance();
    // The same 404 answers the upload itself, so the file does not count as uploaded.
    EXPECT_FALSE(svc.uploadFile("new.ats", "DEV001", "tok|9999|sig"));
    EXPECT_EQ(uploaded(), std::vector<uint8_t>(data, data + sizeof(data)));
    EXPECT_STREQ(http_test_get_header("Content-Range"), "bytes 0-199/200");
    EXPECT_STREQ(http_test_get_header("Authorization"), "Bearer tok|9999|sig");

    removeFile("new.ats");
}

// ── TLS write stall (w==0) recovers after a few retries ──────────────────────
TEST_F(HttpUploadServiceTest, UploadFileWriteStallRecovers) {
    uint8_t data[200];
    memset(data, 0x33, sizeof(data));
    writeFile("stall.ats", data, sizeof(data));
    respond("{\"size\":0}", 200);
    http_test_set_write_stalls(2);   // first 2 writes stall (return 0), then resume
    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_TRUE(svc.uploadFile("stall.ats", "DEV001", "tok|9999|sig"));
    EXPECT_EQ(uploaded(), std::vector<uint8_t>(data, data + sizeof(data))) << "bytes lost or sent twice";
    removeFile("stall.ats");
}

// ── TLS write stalls past the 8× give-up threshold → upload aborts ───────────
TEST_F(HttpUploadServiceTest, UploadFileWriteStallGivesUp) {
    uint8_t data[200];
    memset(data, 0x77, sizeof(data));
    writeFile("stall8.ats", data, sizeof(data));
    const char* body = "not found";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body), (int)strlen(body), 404);
    http_test_set_write_stalls(10);  // 8 consecutive stalls → uploader gives up
    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_FALSE(svc.uploadFile("stall8.ats", "DEV001", "tok|9999|sig"));
    removeFile("stall8.ats");
}

// ── mid-stream SD read error aborts the upload ───────────────────────────────
TEST_F(HttpUploadServiceTest, UploadFileReadErrorAborts) {
    uint8_t data[2048];
    memset(data, 0x99, sizeof(data));
    writeFile("uprderr.ats", data, sizeof(data));
    const char* body = "not found";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body), (int)strlen(body), 404);
    Arcana::Storage::HostReadPort::sFailReadAt = 1024;   // read fails after 1 KB
    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_FALSE(svc.uploadFile("uprderr.ats", "DEV001", "tok|9999|sig"));
    Arcana::Storage::HostReadPort::sFailReadAt = -1;     // reset for other tests
    removeFile("uprderr.ats");
}

TEST_F(HttpUploadServiceTest, UploadFileResume500TreatedAsZeroOffset) {
    uint8_t data[150];
    memset(data, 0xAA, sizeof(data));
    writeFile("error.ats", data, sizeof(data));

    const char* body = "internal error";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body),
                           (int)strlen(body), 500);

    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_FALSE(svc.uploadFile("error.ats", "DEV001", "tok|9999|sig"));
    EXPECT_STREQ(http_test_get_header("Content-Range"), "bytes 0-149/150");

    removeFile("error.ats");
}

TEST_F(HttpUploadServiceTest, QueryServerOffsetOpenFailure) {
    uint8_t data[100];
    memset(data, 0xBB, sizeof(data));
    writeFile("openfail.ats", data, sizeof(data));

    // First query → connect fails → queryServerOffset returns 0
    http_test_set_open_result(ESP_FAIL);

    auto& svc = HttpUploadServiceImpl::getInstance();
    // The upload will then attempt to open for the actual POST and fail too,
    // returning false.
    EXPECT_FALSE(svc.uploadFile("openfail.ats", "DEV001", "tok|9999|sig"));

    removeFile("openfail.ats");
}

TEST_F(HttpUploadServiceTest, UploadFilePartialWriteFailure) {
    // 4KB file → write loop runs ~4 iterations
    uint8_t data[4096];
    memset(data, 0xCC, sizeof(data));
    writeFile("partial.ats", data, sizeof(data));

    // queryServerOffset returns 0 (404)
    const char* body = "404";
    http_test_set_response(reinterpret_cast<const uint8_t*>(body), 3, 404);

    // Fail the actual upload write after 1024 bytes
    http_test_set_write_fail_after(1024);

    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_FALSE(svc.uploadFile("partial.ats", "DEV001", "tok|9999|sig"));

    removeFile("partial.ats");
}

// ── uploadFile resume from server-reported offset ──────────────────────────

TEST_F(HttpUploadServiceTest, UploadFileResumesFromServerOffset) {
    // 200-byte file
    uint8_t data[200];
    for (size_t i = 0; i < sizeof(data); i++) data[i] = static_cast<uint8_t>(i);
    writeFile("resume.ats", data, sizeof(data));

    // Server says it has 50 bytes already → fseek(50), upload remaining 150
    const char* json = "{\"size\":50}";
    http_test_set_response(reinterpret_cast<const uint8_t*>(json),
                           (int)strlen(json), 200);

    auto& svc = HttpUploadServiceImpl::getInstance();
    EXPECT_TRUE(svc.uploadFile("resume.ats", "DEV001", "tok|9999|sig"));
    EXPECT_EQ(uploaded(), std::vector<uint8_t>(data + 50, data + 200)) << "only the missing part is sent";
    EXPECT_STREQ(http_test_get_header("Content-Range"), "bytes 50-199/200");

    removeFile("resume.ats");
}

// ── uploadPendingFiles loop body (multi-file iteration) ────────────────────

TEST_F(HttpUploadServiceTest, UploadPendingFilesIteratesMultipleFiles) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(3);  // stub will list pending0/1/2.ats

    // Create the pending files so fopen succeeds
    uint8_t data[100];
    memset(data, 0xEE, sizeof(data));
    writeFile("pending0.ats", data, sizeof(data));
    writeFile("pending1.ats", data, sizeof(data));
    writeFile("pending2.ats", data, sizeof(data));

    // Token refresh fails → uses empty token; the server still takes the files
    http_test_set_perform_result(ESP_FAIL);
    respond("{\"size\":0}", 200);

    EXPECT_EQ(svc.uploadPendingFiles(), 3);
    EXPECT_EQ(uploaded().size(), 300u);
    EXPECT_EQ(storage.mUploaded, (std::vector<uint32_t>{20260101, 20260102, 20260103}));
    EXPECT_FALSE(storage.test_isPaused()) << "recording must go on after the upload";

    removeFile("pending0.ats");
    removeFile("pending1.ats");
    removeFile("pending2.ats");
}

TEST_F(HttpUploadServiceTest, UploadPendingFilesCancelMidLoop) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(3);

    uint8_t data[2048];
    memset(data, 0xFA, sizeof(data));
    writeFile("pending0.ats", data, sizeof(data));
    writeFile("pending1.ats", data, sizeof(data));
    writeFile("pending2.ats", data, sizeof(data));

    Arcana::Io::IoServiceImpl::getInstance().test_setCancelRequested(true);

    respond("{\"size\":0}", 200);
    EXPECT_EQ(svc.uploadPendingFiles(), 0);
    EXPECT_EQ(uploaded().size(), 1024u) << "the upload stops after the chunk being sent";
    EXPECT_TRUE(storage.mUploaded.empty());
    EXPECT_FALSE(storage.test_isPaused());

    Arcana::Io::IoServiceImpl::getInstance().test_setCancelRequested(false);
    removeFile("pending0.ats");
    removeFile("pending1.ats");
    removeFile("pending2.ats");
}

// ── isTokenExpired branch coverage (via uploadPendingFiles) ────────────────
//
// isTokenExpired() is file-static so we can only exercise it through
// uploadPendingFiles → it's called on the registration token. To cover
// the parser branches we set up registration with various malformed tokens.

TEST_F(HttpUploadServiceTest, TokenWithoutPipeIsExpired) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(0);

    loadToken("INVALID_NO_PIPE");

    // Now uploadPendingFiles will see the bad token and call refreshToken
    http_test_set_perform_result(ESP_FAIL);
    (void)svc.uploadPendingFiles();
    EXPECT_EQ(http_test_get_perform_calls(), 1) << "an unusable token must be refreshed";
}

TEST_F(HttpUploadServiceTest, TokenWithZeroExpiryIsExpired) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(0);

    loadToken("device|0|sig");

    http_test_set_perform_result(ESP_FAIL);
    (void)svc.uploadPendingFiles();
    EXPECT_EQ(http_test_get_perform_calls(), 1) << "an unusable token must be refreshed";
}

TEST_F(HttpUploadServiceTest, TokenWithFutureExpiryIsValid) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    auto& storage = Arcana::Storage::AtsStorageServiceImpl::getInstance();
    storage.test_setReady(true);
    storage.test_setPendingCount(0);

    loadToken("device|4102444800|sig");   // the year 2100

    (void)svc.uploadPendingFiles();
    EXPECT_EQ(http_test_get_perform_calls(), 0) << "a valid token must not be refreshed";
}

TEST_F(HttpUploadServiceTest, UnwiredDependenciesFailSafely) {
    auto& svc = HttpUploadServiceImpl::getInstance();
    svc.input.Storage = nullptr;
    EXPECT_EQ(svc.uploadPendingFiles(), 0);
    EXPECT_FALSE(svc.uploadFile("x.ats", "dev", "tok"));
    svc.input.Storage = &Arcana::Storage::AtsStorageServiceImpl::getInstance();
    svc.input.Registration = nullptr;
    EXPECT_EQ(svc.uploadPendingFiles(), 0);
}
