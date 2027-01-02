<p align="center">
  <img src=".github/badges/architecture-service-mvvm-storage-gold-3b3b028a.svg" alt="Architecture">
  <img src=".github/badges/mcu-esp32-esp32-s3-e7352c-76b1ccb6.svg" alt="ESP32 / ESP32-S3">
  <img src=".github/badges/rtos-freertos-00a86b-a0b2fe1f.svg" alt="FreeRTOS">
  <img src=".github/badges/language-c-17-00599c-53d1fc37.svg" alt="C++">
  <img src=".github/badges/idf-v6-1-1-blue-846338f5.svg" alt="ESP-IDF">
  <img src=".github/badges/ble-bluedroid-dual-role-0082fc-0f47393a.svg" alt="BLE">
  <img src=".github/badges/crypto-aes-256-ccm-ecdh-8b5cf6-d21b7418.svg" alt="Crypto">
  <img src=".github/badges/license-mit-green-544c7119.svg" alt="License">
  <br>
  <img src=".github/badges/tests-37-37-passing-brightgreen.svg" alt="Tests: 37/37 host test executables (652 cases), 2026-12-28">
  <img src=".github/badges/coverage-95-8-lines-brightgreen.svg" alt="Coverage: 95.8% lines of host-test-linked sources, 2026-12-28">
  <img src=".github/badges/architecture-rating-9-1-10-blue-svg-394e4083.svg" alt="Architecture Rating">
</p>

<!-- agent-managed badges START -->
<p align="center">
  <a href="https://arcana.boo/sonarqube/dashboard?id=esp32-app"><img src=".github/badges/quality-gate-ok-brightgreen-7365c32e.svg" alt="Quality Gate"></a>
  <a href="https://arcana.boo/jenkins/job/esp32-app-pipeline-mb/job/main/"><img src=".github/badges/build-passing-brightgreen-f2a434e1.svg" alt="Build"></a>
</p>
<!-- agent-managed badges END -->
<!-- arch-rank START -->
<p align="center">
  <img src=".github/badges/arch-qube-100-0-100-blue-61d09e06.svg" alt="arch-qube">
  <img src=".github/badges/grade-a-brightgreen-1f1e6c73.svg" alt="Grade">
  <img src=".github/badges/arch-gate-pass-brightgreen-887cab17.svg" alt="Architecture Gate">
</p>
<!-- arch-rank END -->

<h1 align="center">Arcana Embedded ESP32</h1>

<p align="center">
  <strong>Modern C++17 IoT platform: Service Pattern + Observable Event System + Encrypted Command Pipeline</strong>
</p>

<p align="center">
  <a href="#architecture-evaluation">Evaluation</a> &bull;
  <a href="#system-architecture">Architecture</a> &bull;
  <a href="#service-pattern">Service Pattern</a> &bull;
  <a href="#appcontainer-lifecycle">AppContainer</a> &bull;
  <a href="#data-flow">Data Flow</a> &bull;
  <a href="#arcana-frame-protocol">Frame Protocol</a> &bull;
  <a href="#command-protocol">Command Protocol</a> &bull;
  <a href="#security">Security</a> &bull;
  <a href="#ble-dual-role">BLE</a> &bull;
  <a href="#observable-pattern">Observable</a> &bull;
  <a href="#supported-boards">Boards</a> &bull;
  <a href="#getting-started">Getting Started</a>
</p>

---

## Features

Every line below is checked on each CI build by arch-qube rule `readme-claims`
against [`docs/readme-claims.yaml`](docs/readme-claims.yaml): the named code must be
wired into the firmware and the named host tests must exist and pass. Lines marked
**Experimental** are compiled into the firmware but **not used on any path of the running
app** yet; the line says what is missing.

- **Service pattern + AppContainer lifecycle** — abstract service + `impl/`, typed Input/Output wiring, `wireServices → initHAL → wireViews → initServices → startServices`
- **Observable event system** — sync and async (queue + task) dispatch, RAII `Subscription`
- **Arcana Frame protocol** — magic + version + flags + stream ID + CRC-16, bounded payload length
- **Encrypted command pipeline** — nanopb protobuf + AES-256-CCM, one codec shared by BLE and MQTT; no command runs without a session
- **ECDH P-256 session keys** (forward secrecy) — HKDF-SHA256 derived, separate key for each direction, 4 session slots
- **Replay protection** — both sides accept a counter value once, per session; a recorded key exchange gives no usable session
- **Nonce exhaustion guard** — encryption refused once the TX counter reaches `UINT32_MAX`
- **TOFU device registration over HTTPS** — server key authenticated by company-key ECDSA signature before any credential is accepted
- **ArcanaTs time-series DB** — append-only `.ats` files, HW AES-256-CTR (`Esp32AesCtrCipher`) + CRC32
- **Power-fail-safe dual-FAT exFAT storage** — FAT mirror reconciled after power loss
- **HTTPS upload with resume** — Bearer token, resumes from the server-reported offset
- **MVVM display layer** — `MainViewModel` dirty flags + `MainView` render task
- **MQTT 5 command transport** — command topic filtered, oversize frames dropped; TLS with CA-bundle verification when `CONFIG_BROKER_URL` is `mqtts://` (the Kconfig default is plain `mqtt://127.0.0.1:1883`)
- **Dual-rate TimerService** — one `esp_timer`, BaseTimer derived by a counter divider
- **IoService buttons** — debounced keys: press+release = upload, during upload = cancel, hold 2 s = format SD
- **Task-watchdog freeze guard** — long loops feed the TWDT; last stage reported after reset
- **ESP32-S3 board support (DNESP32S3)** — XL9555 IO expander + internal die-temperature sensor drivers
- **BLE GATT server** — Environmental Sensing 0x181A with per-client notify subscriptions, command Write 0xFF10 / Notify 0xFF11, prepared and empty command writes refused, subscriptions dropped and advertising restarted on disconnect. *Needs hardware to verify (not covered by CI):* the radio itself — advertising, pairing, MTU truncation, Wi-Fi coexistence. The host tests run the real transport code against a fake Bluedroid API; the 2026-12-25 refactor (one handler per event) has not been re-verified on a board
- **BLE GATT client** (Experimental — not used by the app: nothing calls `BleGattClient::Connect()` and nothing subscribes to scan results; discovery, CCCD and notification handling are host-tested only) — reads Environmental Sensing from a remote sensor
- **WiFi + SNTP service** — boot join with 5 attempts, boots on without a network, rejoins when the link has been down for 5 minutes, `pool.ntp.org` time sync after the first join. *Needs hardware to verify (not covered by CI):* association, DHCP, real NTP answers. The host tests run the real service against a fake driver; the 2026-12-25 retry/rejoin code has not been run on a board
- **Signed A/B OTA firmware update** — https download (CA bundle), ECDSA-P256 signature trailer bound to board + version (`tools/sign_firmware.py`), downgrade refused; the boot slot is switched only after the signature, hash, version and IDF image check all pass, and any download/flash/verify failure aborts with the running slot unchanged; a new image is confirmed only after a clean start (`confirmRunningImage`), otherwise the bootloader rolls back. *Needs hardware to verify (not covered by CI):* real Wi-Fi/TLS download, the actual reboot into the new slot, and the bootloader rollback after a crash on first boot

Not implemented: UART and raw TCP transports (the frame layer would carry them, but no
transport code exists).

## Start here

| Task | Command / rule |
|---|---|
| AI coding agents (Claude Code, Codex, Cursor, Copilot, Gemini) | Read [`AGENTS.md`](AGENTS.md) first — it is the single source of the layering rules. A task is not done until `tools/arch-check.sh` exits 0. |
| New product | `tools/new-app.sh [--with-demo] <app-name> <dest-dir>` — copies the full layered skeleton + `AGENTS.md` + checks and installs the git hooks. Demo code is removed by default; add `--with-demo` to keep it. Do **not** copy individual folders into a new project: the rules and checks would not come along. |
| New service | `tools/new-service.sh <Name> [namespace]` |
| Fresh clone of this repo | Run `tools/install-hooks.sh` once (git does not install hooks on clone). |
| Architecture check | `tools/arch-check.sh` — needs Docker only; pulls the pinned arch-qube image (version in `tools/arch-qube.version`, kept current by Renovate) from public ghcr.io, no login. No Docker: use the `pipx` command in `AGENTS.md`. |
| No CI server needed | Run `tools/arch-check.sh` before every commit/PR (AI agents must run it before reporting done). If you do have CI, wire the same script in. |

## Architecture Score

| Dimension | Score | Notes |
|-----------|-------|-------|
| **Architecture Pattern** | 9.5/10 | 5-phase AppContainer lifecycle; MVVM display layer; TOFU provisioning; graceful storage degradation; single big `main/` component organised by layer (`service/transport/db/command/view/driver/core`) |
| **Security** | 9.5/10 | AES-256-CCM commands + ECDH PFS + replay protection + 7 attack mitigations; all device↔cloud transport now TLS (HTTPS registration/upload, MQTTS 8883); registration response on HW AES-256-CTR |
| **Protocol Design** | 9/10 | Unified Frame + protobuf across BLE/MQTT, shared frame format with STM32 (the command payloads differ) |
| **Extensibility** | 9/10 | New command = 1 class + 1 factory case; new service = abstract + impl |
| **Observable System** | 9/10 | Sync/async modes, RAII subscription, WeakObserver, 3 template variants |
| **Storage / Persistence** | 8/10 | ArcanaTs time-series DB, **HW AES-256-CTR** (`Esp32AesCtrCipher`, both ESP32 + ESP32-S3 have AES accelerators; ChaCha20 is the STM32-only path) + CRC32; storage is **power-fail-safe dual-FAT exFAT** (vendored SdFat over ESP-IDF sdspi block I/O) — abrupt power loss can never leave the card unmountable, and a single `.ats` is no longer capped at 4 GB; legacy single-FAT cards auto-migrate on boot; optional SD; graceful degradation |
| **Resource Efficiency** | 7/10 | ~12 async Observable tasks; MVVM render via task notification (zero idle cost); ESP-IDF 6.0 picolibc shrinks libc footprint |
| **Thread Safety** | 8/10 | Mutex-protected crypto sessions; std::string in queue (High issue) |
| **Testing** | 9/10 | 37 host test executables (652 gtest cases), all passing; **95.8% line coverage (4843/5057 lines)** measured 2026-12-28 by `Dockerfile.test` lcov — the denominator is only the sources linked into host tests: board drivers, LED/LCD and diagnostics are not built on host and not counted. BLE, WiFi/SNTP and OTA are, against fakes of the ESP-IDF API (no radio), and `AppContainer::run()` is booted on the host; its display and upload branches are not exercised. mbedtls fault-injection via linker `--wrap`, FlakyFilePort precise call-count injection, IEC 62304 §5.5.3 LCOV_EXCL annotations on defensive paths |
| **Toolchain** | 9/10 | ESP-IDF 6.0 / mbedtls 4.0 / picolibc / xtensa-esp-elf 15.2 — current stable LTS supported through Sep 2028; CI pinned to `espressif/idf:v6.1.1` |
| **Documentation** | 9.5/10 | Comprehensive README with data flows, protocol spec, security analysis |
| **Overall** | **9.1/10** | Mature IoT platform — strong security, MVVM, provisioning, persistent storage, **production-grade test coverage** and current toolchain. Limited only by minor polling/naming issues and a latent broker-side ACL bug |

---

## Architecture Evaluation

### Pros

| # | Strength | Details |
|---|----------|---------|
| 1 | **Service pattern with Input/Output wiring** | Services declare typed dependencies as struct fields; Controller wires Observable pointers at startup, achieving compile-time dependency injection without a DI framework. All 8 services (Timer, Sensor, BLE, MQTT, LED, LCD, Command, Bridge) follow this pattern consistently |
| 2 | **Task ownership rule** | Most services do not call `xTaskCreate` (exceptions: IoService, AtsStorageService — see Task Ownership Rule). Observable owns dispatch tasks; `esp_timer` owns periodic behavior. Concurrency management is centralized, not scattered across services |
| 3 | **Dual-rate TimerService** | Single `esp_timer` at 100ms with counter divider for 1000ms. Services choose FastTimer or BaseTimer based on their needs. Adding a new rate is one divider counter away |
| 4 | **Unified command pipeline** | BLE and MQTT share identical wire format (Frame + protobuf + AES-256-CCM). Single CommandCodec handles both transports |
| 5 | **Perfect Forward Secrecy** | ECDH P-256 session keys are independent of PSK; compromised PSK does not expose past sessions. Per-connection isolation (4 slots). A second KeyExchange on a BLE connection is rejected; over MQTT it replaces the session only once the new key has been used |
| 6 | **Two-stage event pipelines** | Sensor/Timer events flow: sync Observable (producer task) -> async Observable (dedicated dispatch task), cleanly decoupling producers from consumers |
| 7 | **4-phase Controller lifecycle** | `wireServices -> initHAL -> initServices -> startServices` with SNTP init between WiFi and service start. Late-wiring pattern for bridge inputs ensures dependencies are initialized first |
| 8 | **Protocol layering** | Frame (magic + CRC) / Encryption (AES-CCM) / Serialization (protobuf) -- each layer is independently testable and transport-agnostic |
| 9 | **Extensibility** | Adding a command = 1 header-only class + 1 factory switch case. Adding a service = abstract base + singleton impl + wire in Controller |
| 10 | **Sensor data fan-out** | Single `SensorDataEvents` Observable feeds 3 subscribers (BLE GATT notify, LCD display, MQTT JSON publish) with zero coupling between consumers. Adding a new subscriber is one `input.SensorDataEvents` wire |
| 11 | **Credentials separation** | WiFi SSID/password and MQTT broker IP stored in gitignored `sdkconfig.credentials`, auto-layered via CMake `SDKCONFIG_DEFAULTS`. No secrets in repository; `sdkconfig.credentials.example` provides template |
| 12 | **NTP time sync** | SNTP initialized after WiFi, before MQTT start. Non-blocking background sync ensures MQTT sensor payloads carry Unix epoch timestamps instead of boot-relative milliseconds |
| 13 | **Replay protection** | CryptoEngine tracks RX counter watermark per session; decrypted frames with counter <= last accepted are rejected. Each boot and each key exchange starts with new keys, so frames recorded earlier do not decrypt |
| 14 | **Defense-in-depth frame validation** | FrameCodec rejects zero-length payloads and payloads exceeding `kMaxPayloadLen` (300 bytes) before CRC check. Compile-time `static_assert` ensures limit accommodates max encrypted response (289 bytes). Rejects garbage at the earliest layer |
| 15 | **Value-semantic async events** | All types passed through async Observable queues are POD/value types. `MqttCommandEvent` uses fixed-size `uint8_t[298]` array (not pointer), eliminating use-after-free risk from MQTT buffer recycling |
| 16 | **Nonce exhaustion guard** | TX counter checked against `UINT32_MAX` before encryption; refuses to encrypt when counter exhausted, preventing nonce reuse that would break AES-CCM confidentiality. The persistent command key never encrypts directly: every key exchange message has its own salted key |
| 17 | **Mutex-protected crypto sessions** | `DecryptWithSession` / `EncryptWithSession` hold `KeyExchangeManager` mutex during the entire crypto operation. Eliminates raw-pointer use-after-free when `RemoveSession` races with decrypt/encrypt on another task |
| 18 | **BLE client slot thread safety** | `BleGattServer::mClientsMutex` serializes all `mClients[]` access across BTC task (GATTS events), sensor task (`NotifyTemperature`/`NotifyHumidity`), and command response task (`SendCommandResponse`). Prevents cross-core cache incoherence on dual-core ESP32 |
| 19 | **BLE Prepare Write rejection** | Command characteristic rejects `is_prep` writes with `ESP_GATT_REQ_NOT_SUPPORTED` and zero-length writes with `ESP_GATT_INVALID_ATTR_LEN`, preventing partial frame injection and protocol confusion |
| 20 | **Compile-time wire size validation** | `static_assert(kMaxPayloadLen >= arcana_CmdResponse_size + CryptoEngine::kOverhead)` in CommandCodec catches payload size mismatches at compile time. Guarantees FrameCodec limit always accommodates the largest legal encrypted response |
| 21 | **Protobuf field range validation** | Cluster and command values validated `<= 0xFF` after protobuf decode, before narrowing `static_cast`. Prevents attacker from sending `cluster=0x100` to truncate to `0x00` and bypass command dispatch |
| 22 | **MVVM display layer** | `MainViewModel` subscribes to Service Observables and transforms data into `LcdOutput` with per-field dirty flags (`DIRTY_SENSOR`, `DIRTY_STORAGE`, `DIRTY_TIME`), and hands toasts over once as `LcdEffect`. `MainView` owns a FreeRTOS render task that blocks on `ulTaskNotifyTake` — woken only when ViewModel has new data. Clean separation: ViewModel has no rendering code; MainView has no service subscriptions. Zero idle cost (no polling) |
| 23 | **WifiService encapsulates network** | `WifiService` abstract interface exposes `bringUp()` (join with retry + SNTP), `reconnectDue()` (link watchdog), `connect()`, `syncNtp()`, `isConnected()`. The implementation uses ESP-IDF's `protocol_examples_common` for the first join only and rejoins with `esp_wifi_connect()`; nothing else in the app sees either. `AppContainer::run()` calls `mWifi->bringUp()` before `startServices()` |
| 24 | **TOFU device provisioning** | `RegistrationService` implements Trust-On-First-Use: first boot sends `POST /api/register` to obtain MQTT credentials + `comm_key`, stored in `device.ats`. Subsequent boots load from storage. Device ID is MAC-based hex string. Credentials struct carries `mqttUser`, `mqttPass`, `mqttBroker`, `mqttPort`, `uploadToken`, `topicPrefix`, and 32-byte `commKey`. **Not wired yet:** the MQTT client still signs in with the compile-time `MQTT_SVC_USERNAME` / `MQTT_SVC_PASSWORD` and broker URL, not with the registered ones |
| 25 | **ArcanaTs time-series DB** | Custom append-only binary database. Single `.ats` file per day on SD (power-fail-safe dual-FAT exFAT, SPI), 4KB block writes (an ECG record is 28 bytes). Pluggable `ICipher` (ChaCha20 / AES-CTR / Null) and `IFilePort` (`ExFatFilePort` over SdFat) interfaces. CRC-32 integrity per block. Daily midnight file rotation. Permanent `device.ats` for lifecycle/credentials |
| 26 | **Graceful storage degradation** | `AppContainer::initHAL()` calls `mStorage->init_HAL()` without `ESP_ERROR_CHECK`. If SD init fails, `mStorage` is set to `nullptr`; all subsequent storage guards (`if (mStorage)`) skip storage-dependent logic. System continues without storage — BLE, MQTT, sensor, and command pipeline unaffected |
| 27 | **IoService button abstraction** | GPIO button state machine behind abstract interface. Button A (GPIO5 active-LOW): press+release → upload request; during upload → cancel. Button B (GPIO36 active-LOW): hold 2s → format SD. `armCancel()` / `disarmCancel()` let `AppContainer` control cancel semantics without IoService knowing upload state |
| 28 | **SensorData fan-out to 3 subscribers** | `output.DataEvents` now feeds `BleTransportService` (GATT notify), `MainViewModel` (MVVM display), and `MqttTransportService` (JSON publish). `AtsStorageService` does not store it: the daily file holds a synthetic 1 kHz ECG signal that stands in for a real front end. Adding a new subscriber is one `input.SensorDataEvents` wire in `wireServices()` |
| 29 | **Upload-then-reconnect flow** | HTTP file upload temporarily disconnects MQTT (`mqtt->stop()`), uploads all pending `.ats` files via `HttpUploadService`, then reconnects MQTT (`mqtt->start()`). Progress updates flow through `ViewModel::showToast()` via lambda callback — upload logic in AppContainer stays transport-agnostic |
| 30 | **Atomic Android-style layered restructure** | All 15 ESP-IDF components were collapsed into one big `main/` component organised by layer: `main/{service,transport,db,command,view,driver,core}/`. Discovery via `git log` is by feature, not by component name. Cross-layer encapsulation is enforced by code review (ESP-IDF used to enforce it via `REQUIRES`); single-component build is faster and the layout mirrors the Arcana Android app one-for-one |
| 31 | **Host-test coverage with fault injection** | 37 host test executables (`Tests/test_*.cpp`, 652 cases) build under Debian gcc:16 + libmbedtls-dev; lcov measured **95.8% (4843/5057 lines) on 2026-12-28** over host-linked sources only (board drivers are not compiled on host; the BLE and WiFi radio is a fake). Fault injection via two mechanisms: (a) `Tests/mocks/mbedtls_wrap.cpp` `__wrap_*` symbols on 13 mbedtls APIs driven by `g_fail_*` flags + counter-based `_after_n` injection; (b) `FlakyFilePort` test cipher driver with precise call-count failure points. Defensive RTOS-failure paths (queue full, mutex create, etc.) annotated with `LCOV_EXCL` per IEC 62304 §5.5.3 |
| 32 | **ESP-IDF 6.0 / mbedtls 4.0 compatibility shim** | Production crypto code (`CryptoEngine`, `KeyExchangeManager`, `Esp32AesCtrCipher`, `RegistrationServiceImpl`) uses `mbedtls/private/{aes,ccm,sha256,ecdh}.h` headers behind `#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS`. Avoids the multi-day PSA Crypto API rewrite that mbedtls 4.0 nominally requires while staying officially supported via the documented escape hatch. Host tests link Debian system mbedtls 2.28 via `Tests/mocks/mbedtls/private/*.h` redirector stubs that map back to legacy public headers — same source compiles in both environments |
| 33 | **EspRng wrapper bypasses PSA Crypto migration** | mbedtls 4.0 deleted the entire `mbedtls_entropy_*` and `mbedtls_ctr_drbg_*` API (PSA Crypto owns randomness now). `main/command/security/EspRng.hpp` provides a 10-line wrapper exposing `esp_fill_random()` (ESP32 hardware TRNG) under the legacy `int (*)(void*, unsigned char*, size_t)` f_rng callback signature. `mbedtls_ecp_gen_keypair` / `mbedtls_ecdh_compute_shared` continue to work unchanged, no PSA key handles, no `psa_crypto_init()` ceremony |
| 34 | **Editor-side clangd config** | `.clangd` at project root pins compile flags (`CompilationDatabase: ./build`, `Remove: [-m*, -f*]`) and suppresses the `attribute_not_type_attr` false positive that picolibc's `pthread.h` triggers in clangd's strict C++11 parser. GCC build is unaffected — pure LSP-side analyzer config. Same file is consumed by Eclipse (Espressif IDF plugin), VS Code, Neovim and any other clangd-backed editor |

### Cons

| # | Issue | Severity | Details | Location |
|---|-------|----------|---------|----------|
| 1 | **`SensorError` contains `std::string`** | **High** | `SensorError::Message` is `std::string`. Passing through FreeRTOS queue (`xQueueSend` does raw `memcpy`) would bypass copy constructor, causing double-free. Latent bug -- fires when sensor errors actually occur. `SensorErrorV` (variant version with `char[64]`) exists but is not used. Fix: switch to `SensorErrorV` | `SensorTypes.hpp:107` |
| 2 | **8 async Observables = 8 FreeRTOS tasks** | Medium | Each named Observable creates a task + queue. 8 Observables consume ~22 KB DRAM (stacks + TCBs + queues). On ESP32 with ~200 KB free DRAM this is ~11% just for event dispatch | All `new Observable<T>("name")` calls |
| 3 | **LED double queue hop** | Low | Each LED frame traverses two async queues: `esp_timer -> FastTimer queue -> LED callback -> LedObservable queue -> hardware callback`. Adds ~2ms latency per hop. Acceptable for LED cycling but would matter for latency-sensitive subscribers | `LedServiceImpl.cpp` |
| 4 | **`CommandService` naming inconsistency** | Low | Uses `Instance()` / `Start()` / `Stop()` (PascalCase) while all other services use `getInstance()` / `start()` / `stop()` (camelCase). Controller calls `mCommand->Start()` vs `mLed->start()` | `CommandService.hpp`, `Controller.cpp` |
| 5 | **Unnecessary `static_cast` to impl** | Low | `AppContainer` casts `*mBle` to `BleTransportServiceImpl&` (line 233) to call `server()`, which is `virtual` on the abstract base. Also casts `*mStorage` to `AtsStorageServiceImpl&` (line 79) to call `isReady()` — `isReady()` is not on the abstract interface, so the cast is forced. Both bypass the abstraction boundary | `AppContainer.cpp:79, 233` |
| 6 | **Duplicate Kconfig MQTT topics** | Low | `main/Kconfig.projbuild` (after the atomic restructure merged in the per-component menus) still defines BOTH `CMD_MQTT_CMD_TOPIC` / `CMD_MQTT_RSP_TOPIC` (from old CommandService/Kconfig) and `MQTT_SVC_CMD_TOPIC` / `MQTT_SVC_RSP_TOPIC` (from MqttService/Kconfig). Only the `MQTT_SVC_*` pair is referenced in source. The `CMD_*` pair is dead config | `main/Kconfig.projbuild:316,378` |
| 7 | **Blocking poll in `AppContainer::run()`** | Low | The upload monitor loop in `run()` calls `vTaskDelay(pdMS_TO_TICKS(500))` every iteration to check `io->isUploadRequested()`. This is a 2 Hz busy-poll: 2 context switches/sec wasted, and 500ms worst-case latency from button press to upload start. A semaphore or `xTaskNotifyGive` from `IoServiceImpl` would give immediate response and zero idle overhead | `AppContainer.cpp:run()` |
| 8 | **`AppContainer::run()` mixes init and runtime** | Low | The `run()` method contains both the entire startup sequence (wireServices through startServices) and the infinite upload event loop. If the upload loop ever needs to be refactored (e.g. to support cancellation, multiple upload types, or testing), the mixed concerns complicate extraction | `AppContainer.cpp:34` |
| 9 | **MQTT broker ACL mismatch — silent publish drops** | **High** (latent) | mosquitto-go-auth ACL grants `esp32-{mac}` user the namespace `/esp32-{mac}/#` (with leading slash), but firmware publishes to `arcana/sensor` and `arcana/rsp`. Broker returns PUBACK at QoS 1 (so ESP32 logs `MQTT_EVENT_PUBLISHED` and considers it successful), but the message is dropped at the ACL layer — verified via `Acl is false for user esp32-aabbccddeeff` in mosquitto debug log. Subscribers see nothing. Predates the IDF 6.0 work; surfaced during post-upgrade verification. Fix is either (a) per-device topic namespacing in firmware to match ACL, or (b) extending the broker ACL to grant `arcana/{cmd,rsp,sensor}` to device users | `MqttTransportServiceImpl.cpp:64`, broker `mqtt.acl` table |
| 10 | **`MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS` is an escape hatch** | Medium | The IDF 6.0 / mbedtls 4.0 firmware compatibility relies on the documented-but-discouraged `MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS` flag plus the `mbedtls/private/*.h` header path. mbedtls upstream may tighten or remove these in 5.x. The "real" long-term fix is migrating `CryptoEngine` (CCM), `KeyExchangeManager` (ECDH + HKDF + HMAC), `Esp32AesCtrCipher` (CTR), and `RegistrationServiceImpl` (ECDH) to PSA Crypto APIs. Estimated 1–3 days of focused work plus rewriting the `Tests/mocks/mbedtls_wrap.cpp` fault-injection layer | `main/command/security/`, `main/db/arcanats/security/` |

### Resolved Issues

| # | Issue | Resolution |
|---|-------|------------|
| 1 | Controller skips Bridge lifecycle | Bridge `init()` now called in `initServices()`. `init_HAL()` and `start()` intentionally skipped -- Bridge is purely reactive with no hardware or async tasks |
| 2 | MQTT demo code auto-disconnects | Removed all demo topics, unsubscribe-triggered disconnect, and dummy credentials. Clean MQTT5 client with auto-reconnect |
| 3 | Hardcoded WiFi/MQTT credentials | Moved to gitignored `sdkconfig.credentials` with CMake overlay |
| 4 | `MqttCommandEvent` use-after-free | Replaced raw pointer `const uint8_t* Data` with fixed-size value array `uint8_t Data[298]`. Handler validates `data_len <= kMaxDataLen` and `memcpy` into struct before async queue dispatch |
| 5 | No replay protection on encrypted commands | Added RX counter watermark in `CryptoEngine`. `Decrypt()` rejects frames with `counter <= mRxCounter`. Watermark updated only after successful decrypt+auth verify |
| 6 | KeyExchange duplicate request accepted | `PerformKeyExchange()` now checks for existing active session and pending session for same source/connId before ECDH computation. Prevents CPU exhaustion DoS and session overwrite race |
| 7 | Frame length field unbounded | Added `kMaxPayloadLen` constant and explicit bounds check in `FrameCodec::Deframe()`. Tightened from 512 to 300 bytes (max encrypted response = 289). `static_assert` validates at compile time |
| 8 | Zero-length payload accepted by FrameCodec | Added `len == 0` rejection in `Deframe()` before CRC validation |
| 9 | Silent event drops on Observable queue full | `Notify()` now checks `xQueueSend` return value and logs `ESP_LOGW` with Observable name when queue is full |
| 10 | TX counter overflow causes nonce reuse | `Encrypt()` rejects when `mTxCounter == UINT32_MAX`, preventing AES-CCM nonce reuse after 2^32 messages |
| 11 | `GetSession` returns dangling `CryptoEngine*` | Added `DecryptWithSession` / `EncryptWithSession` to `KeyExchangeManager` -- hold mutex during crypto operation. `CommandCodec` no longer uses raw pointer from `GetSession`; `SelectEngine` removed |
| 12 | BLE Prepare Write accepted as complete frame | Command write handler checks `param->write.is_prep` and rejects with `ESP_GATT_REQ_NOT_SUPPORTED`. Prevents BLE partial write from being processed as full command frame |
| 13 | Protobuf cluster/cmd truncation bypass | `CommandCodec::DecodeRequest` validates `msg.cluster <= 0xFF` and `msg.command <= 0xFF` after protobuf decode, before narrowing `static_cast`. Prevents silent truncation of out-of-range values |
| 14 | `mClients` cross-thread access without mutex | Added `mClientsMutex` to `BleGattServer`. All `mClients` access (CONNECT/DISCONNECT/CCCD handlers, `NotifyTemperature`, `NotifyHumidity`, `SendCommandResponse`, `GetConnectionCount`) protected by mutex |
| 15 | Zero-length BLE CMD write returns GATT_OK | Command write handler rejects `len==0` with `ESP_GATT_INVALID_ATTR_LEN` error response instead of silently acknowledging |
| 16 | `kMaxPayloadLen` too generous (512 bytes) | Tightened to 300 bytes. Max legitimate encrypted payload = 289 bytes (277 protobuf + 12 crypto overhead). Added `static_assert` in `CommandCodec.cpp` for compile-time validation |
| 17 | Dead code: `uploadMonTask` static function | Removed in commit `287c977`. The static `uploadMonTask` was never passed to `xTaskCreate` (the inline poll in `AppContainer::run()` is the actual implementation). Also removed unused `int clen` variable in `HttpUploadServiceImpl.cpp` |
| 18 | `mqtt5.bin` would not build under ESP-IDF 6.0 | mbedtls 4.0 moved legacy crypto headers (`aes.h`, `ccm.h`, `ecdh.h`, `sha256.h`, `entropy.h`, `ctr_drbg.h`) into `mbedtls/private/` and gates them behind `MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS`. `mbedtls_entropy_*` and `mbedtls_ctr_drbg_*` were removed entirely. Resolved in commits `eb02a76` (firmware), `54d8f6b` (CI), `d865117` (host tests): updated 5 source files to private headers + define guard, replaced ctr_drbg with `EspRng` wrapper around `esp_fill_random()`, added `Tests/mocks/mbedtls/private/*.h` redirector stubs for system mbedtls 2.28 |
| 19 | Host tests had no infrastructure | Built up from zero starting at commit `9e11332`. State at that time: 21 host tests in Tests/ (now 37, see Testing row), gtest framework, mbedtls fault injection via linker `--wrap`, `FlakyFilePort` for ICipher/IFilePort failure paths, Sonar then reported 100.0% line coverage (since superseded — 94.2% on 2026-12-10). Fault-injection design: counter-based `_after_n` flags for "succeed N times then fail on call N+1" patterns |
| 20 | Daily `.ats` silently truncated at 2 GB | `VfsFilePort` used stdio `fseek/ftell` whose signed 32-bit `long` breaks past 2^31 — each day's ECG file (~2.4 GB) lost its last hours. Replaced the storage + upload read path with a raw-FatFs `FatFsFilePort` (`f_open`/`f_size`/`f_lseek`/`f_read`, `FSIZE_t` unsigned 32-bit → FAT32 4 GB single-file ceiling). Hardware-validated: a `20260609.ats` grew cleanly to 2.40 GB, decrypted intact past the 2^31 boundary. Commits `8d4ae42` (storage) + `7feb88f` (upload) |
| 21 | DNESP32S3 had no upload-trigger button | GPIO button A is unusable on this board (GPIO5 = camera D1, phantom events) so it was disabled — leaving no way to start an upload. The four physical keys sit on the XL9555 I2C expander; bound **KEY2** (mask `0x2000`) as button A via a new `BOARD_BUTTON_A_XL9555` path in `IoServiceImpl` that polls `Xl9555::readInputs()`. The classic ESP32 (GPIO5) path is untouched. Commit `7c8b9bb` |
| 22 | WAN uploads stalled at 0 % (PMTU blackhole) | HTTPS upload to the WAN server delivered zero body bytes while handshake + small GETs succeeded. Root cause: the site gateway's WAN MTU (1359) with no TCP MSS clamping + lwIP's lack of PMTU-blackhole detection (full-size 1480 B segments died silently). Fixed device-side with `CONFIG_LWIP_TCP_MSS=1280` + `TCP_SND_BUF/WND` 5760→46080, and a robust write loop (retry on `esp_http_client_write`==0 / EINPROGRESS, partial-write handling, `cfg.timeout_ms` 30 s→5 s). Fleet-wide fix is an MSS clamp on the gateway. Commit `9f75bc9` |
| 23 | MQTT ran in clear text (plain 1883) | Connection, credentials and telemetry were on plain `mqtt://...:1883`. Added `cfg.broker.verification.crt_bundle_attach` so an `mqtts://arcana.boo:8883` URL verifies the broker's Let's Encrypt cert — connection now inside TLS. Commit `bb82120` |
| 24 | Registration failed + used software ChaCha20 | The device POSTed `http://arcana.boo:8088` directly, but :8088 is loopback-only behind nginx → registration always failed and no per-device token was issued. Now POSTs `https://arcana.boo/api/register` (nginx 443, `crt_bundle_attach`) — device registers, persists per-device MQTT creds + upload token. Response crypto also migrated ChaCha20 → **HW AES-256-CTR** (`Esp32AesCtrCipher`): request carries a `cipher` field, server defaults to ChaCha20 when absent so STM32 (no AES HW) is unaffected. Commit `64afc26` |
| 25 | Command encryption off + ECDH key exchange broken on hardware | The command channel shipped with `CONFIG_CMD_ENCRYPTION_ENABLED=n` (plaintext) and, when enabled, **every** `Security::KeyExchange` failed at runtime with `HKDF failed` (status `0xFF`). Root cause: `KeyExchangeManager::HmacSha256` used the `mbedtls_md` HMAC layer, which on IDF 6.0 / mbedtls 4.0 dispatches through PSA Crypto and returns an error when `psa_crypto_init()` has not run. The host tests (Debian mbedtls 2.28, no PSA) passed, so the regression was invisible until run on-target. Fixed by reimplementing HMAC-SHA256 as manual RFC 2104 ipad/opad over the raw `mbedtls/private/sha256.h` primitive (HW-accelerated, PSA-free, the same primitive `CryptoEngine` uses), and enabled `CONFIG_CMD_ENCRYPTION_ENABLED=y` by default (256-bit PSK is a per-deployment provisioning secret, not committed). **Hardware-validated** over BLE: ECDH P-256 handshake → PSK-authenticated session key (HKDF-SHA256) → AES-256-CCM `Ping`/`fw_version` round-trip, device log `Session installed` / `Session removed`. New `tools/ble_crypto_test.py` is the matching ESP32 BLE client (AES-256-CCM + protobuf + ECDH; the node `ble-cmd-test` is ChaCha20+binary for STM32). `main/share/command/security/KeyExchangeManager.cpp`, `sdkconfig.defaults` |
| 26 | Command key was a fleet-wide static PSK | The command-channel key was `CONFIG_CMD_ENCRYPTION_PSK` — one secret baked into every device's flash, so dumping one device's image compromised the whole fleet's key exchange. Now the compile-time PSK is only a **bootstrap key for unregistered devices**; once a device registers it switches to a **per-device key**: `commKey = HKDF-SHA256(ECDH(device, server), salt=deviceId[:8], "ARCANA-COMM")`, derived identically on device and server, persisted on the device (ATS `CREDS` record enlarged 232→264) and re-derived on demand server-side from `COMPANY_PRIV` for authorized operators (`GET /api/device/<id>/key`). On boot the device re-keys the command channel (`KeyExchangeManager::SetPsk` / `CommandCodec::SetKey`); a device that registered before the server supported ECDH re-registers once to obtain a `commKey`. The commKey HKDF uses the shared `Crypto::HmacSha256` (Issue 25 fix) so it matches the Python server byte-for-byte. **Hardware-validated** end-to-end: operator with the server-fetched per-device key completes the ECDH command round-trip; the old bootstrap PSK is rejected (`Decrypt/auth failed`). `RegistrationServiceImpl.cpp`, `ArcanaTsSchema.hpp`, `AppContainer.cpp`, `CryptoMac.hpp` |
| 27 | ECG samples dropped under SD-write contention | Daily `.ats` files varied 1–8 % in size between full 24 h days. Block-timestamp analysis showed it wasn't recording gaps but **dropped samples**: the daily DB ran in IoT mode (`OverflowPolicy::Drop` + single shared `slowBuf`, no double-buffer), so while a 4 KB block was being flushed to the (shared-SPI, contended) SD card, incoming 1 kHz ECG records had nowhere to go and were discarded. Compounded by the storage task sitting at `IDLE+1` — starved by render/app tasks on the APP core. Switched the ECG stream to the ATS DB's designed **medical mode**: `OverflowPolicy::Block` (flush-then-retry backpressure, zero loss) + a dedicated double-buffer on the primary channel (`primaryChannel=0`, `primaryBufA/B`), and raised `kPrioStorage` IDLE+1→5. **Hardware-validated**: 44 s continuous capture with `fail=0` every second and a net **1000.1 rec/s = exactly the 1 kHz nominal, 0 % loss** (was 922–992/s). Per-second rate still jitters (871–1182) as the buffer absorbs SD stalls and catches up — but nothing is dropped. **Phase 2** then split the path into a producer (1 kHz sampler) + consumer (SD writer) across a **deep ring** (FreeRTOS queue, 2048 records ≈ 2 s, allocated in **PSRAM** so it doesn't starve the internal heap — a plain internal queue of that size aborts `ESP_ERR_NO_MEM` once the radios are up) so the sampler never pauses even while the writer is stalled. Validated: `fail=0` and `qfull=0` over 50 s with the ring oscillating 24–269 deep (never near 2048) at a net 999.5 rec/s. `AtsStorageServiceImpl.cpp`, `TaskPriorities.hpp` |
| 28 | Card written by the device, **unreadable on macOS/Windows** after power loss | The device read its own FAT32/exFAT card fine, but pulling it to a Mac after an abrupt power-off showed catastrophic corruption (invalid root cluster, missing allocation bitmap, unmountable). Root cause traced by host-side fuzzing: stock **single-FAT exFAT is not power-fail-safe** — a torn metadata write during a cut can destroy the shared root/bitmap sector. Fix: replaced ESP-IDF FAT32 (`esp_vfs_fat`, broken exFAT on this SPI host) with **exFAT via vendored SdFat** (ESP-IDF `sdspi` inits the card → a `FsBlockDeviceInterface` feeds SdFat's ExFatLib), then added a **power-fail-safe dual-FAT** layer in the vendored SdFat: format writes two FATs + two allocation bitmaps, and `commit()` flushes the inactive copy then **atomically flips the `ActiveFat` bit in a single boot-sector write** (excluded from the boot checksum) before resyncing — so the volume always reflects the last committed state. Mount reseed copies only up to the high-water cluster. **Host power-loss fuzzing** (hundreds of trials, killed mid-write, cross-checked with macOS `fsck_exfat`) drove catastrophic corruption to **0** (residual is a benign fsck-repairable bitmap). Legacy single-FAT cards auto-migrate to dual-FAT on boot. **Hardware-verified end-to-end**: cut power mid-ECG → pull card → macOS auto-mounts `/Volumes/ARCANA` with the 58 MB `sensor.ats` (ATS2 magic) intact. Uses only standard exFAT spec fields (`NumberOfFats`/`ActiveFat`, opened by Microsoft in 2019), not the TFAT transaction method. `components/SdFat/` (ExFatFormatter/ExFatPartition), `ExFatFilePort`, `EspIdfBlockDev`, `AtsStorageServiceImpl.cpp` |

### Trade-offs

| Decision | Trade-off | Rationale |
|----------|-----------|-----------|
| Bluedroid (not NimBLE) | ~400 KB Flash | Dual-role GATT Server+Client with mature API |
| `std::function` callbacks | ~40 bytes per subscriber | Type erasure flexibility; StaticObservable available for zero-heap |
| Manual HKDF + HMAC over raw SHA-256 | ~50 lines of code | `MBEDTLS_HKDF_C` not enabled in default sdkconfig; the `mbedtls_md` HMAC layer fails at runtime on IDF 6.0 (PSA dispatch without `psa_crypto_init`), so HMAC is built directly on the `mbedtls_sha256` primitive (see Resolved Issue 25) |
| nanopb (not full protobuf) | Manual `.options` file | 10x smaller than protobuf-c, fits embedded constraints |
| Singleton pattern | Global state | Natural fit for hardware peripherals (BLE, sensor); single instance enforced |
| Custom Frame (not COBS/SLIP) | 9 bytes overhead | Includes version + flags + stream ID + magic for protocol detection; CRC covers entire frame |
| 1 task per async Observable | 2-3 KB RAM per Observable | Clean decoupling; alternative would be shared thread pool with priority inversion risk |
| Task-backed command-response queue (ESP32-S3 only) | ~4.3 KB queue + 4 KB task | Responses are delivered on a dedicated task (`cmdrsp`, depth 16) so a slow BLE/MQTT transmit never blocks command intake/execution — a new command can arrive and be answered while a prior response is still going out. The classic ESP32 keeps the synchronous send path to save the RAM (`#if CONFIG_IDF_TARGET_ESP32S3` in `CommandDispatcher`) |
| TimerTypes in ObservableSensor | Foundation component grows | Avoids circular dependency between `main/` and component layer |
| MQTT5 (not 3.1.1) | Slightly larger client | Supports user properties, reason codes, topic aliases for future use |
| ESP-IDF 6.0 with `mbedtls/private/*` shim (not full PSA Crypto rewrite) | Future mbedtls 5.x may break the escape hatch (Cons #10) | Saves 1–3 days of focused crypto rewrite + host-test fault-injection rewrite. PSA migration is recoverable later if upstream ever forces it |
| Atomic 15→1 component restructure (single `main/`) | Lost ESP-IDF's per-component `REQUIRES`-based encapsulation enforcement | Layout flexibility (Android-style feature folders), faster single-component build, easier `git log -- main/<layer>/` archaeology. Cross-layer hygiene now enforced by code review, not the build system |
| Picolibc (not newlib) | Toolchain-side clangd false positives in `pthread.h` | IDF 6.0 default. Smaller binary, faster init. False positives suppressed via `.clangd` Diagnostics filter (Pros #34) |

### Transport Compatibility

| Transport | Status | Notes |
|-----------|--------|-------|
| **BLE GATT** | Supported (logic host-tested; radio hardware-verified only) | Write to 0xFF10, Notify on 0xFF11 |
| **MQTT** | Supported | MQTTS (TLS, CA-bundle verified) when `CONFIG_BROKER_URL` is `mqtts://…` such as `arcana.boo:8883` — the Kconfig default is plain `mqtt://127.0.0.1:1883`; binary payload on `arcana/cmd` / `arcana/rsp`. Telemetry published as JSON on `arcana/sensor` |
| **HTTPS** | Supported | Registration `POST /api/register` + `.ats` upload `POST /upload/...` via nginx 443 (Bearer token, Content-Range resume) |
| **UART** | Not implemented | No UART transport code; the frame layer (packet boundaries + CRC) could carry it |
| **TCP Raw Socket** | Not implemented | No TCP transport code; the frame layer (length-delimited framing) could carry it |

---

## System Architecture

```mermaid
graph TB
    subgraph APP["APPLICATION LAYER"]
        Timer["TimerService<br/>(Arcana::Timer)<br/>esp_timer →<br/>FastTimer 100ms<br/>BaseTimer 1000ms"]
        Sensor["SensorService<br/>(Arcana::Sensor)<br/>DhtSensor →<br/>DataEvents · ErrorEvents<br/>[RTOS Task]"]
        Led["LedService<br/>(Arcana::Led)<br/>Input: TimerEvents<br/>Output: LedObservable"]
        Lcd["LcdService<br/>(Arcana::Lcd)<br/>SSD1306 OLED I2C"]
        Ble["BleTransportService<br/>(Arcana::Ble)<br/>BleGap · GattServer · GattClient"]
        Mqtt["MqttTransportService<br/>(Arcana::Mqtt)<br/>MQTT5 Client<br/>SensorData → JSON<br/>CommandEvents · ConnectionStatus"]
        RgbLed["RgbLed (WS2812B)"]
        Bridge["CommandBridgeService<br/>BLE cmds + MQTT cmds<br/>Responses + Connections"]
        Command["CommandService<br/>(Arcana::Command)<br/>CommandDispatcher EventQueue‹10›<br/>CommandFactory 9 ICommand impls<br/>CommandCodec Frame+PB+AES-256<br/>KeyExchangeManager ECDH P-256"]
    end

    Timer -->|BaseTimer| Led
    Led --> RgbLed
    Sensor -->|DataEvents| Ble
    Sensor -->|DataEvents| Lcd
    Sensor -->|DataEvents| Mqtt
    Ble -->|"ConnectionEvents<br/>CommandWriteEvents"| Bridge
    Mqtt -->|"CommandEvents<br/>ConnectionStatus"| Bridge
    Bridge --> Command
    Command -->|ResponseEvents| Bridge

    subgraph PROTO["PROTOCOL LAYER"]
        direction LR
        P1["Application<br/>CommandRequest / CommandResponse"] --> P2["Serialization<br/>nanopb protobuf"]
        P2 --> P3["Encryption<br/>AES-256-CCM<br/>counter:4 · cipher · tag:8"]
        P3 --> P4["Framing<br/>magic:2 · ver:1 · flags:1<br/>sid:1 · len:2 · payload · crc:2"]
        P4 --> P5["Transport<br/>BLE / MQTT"]
    end

    Command --> P1

    subgraph SYS["SYSTEM LAYER"]
        WiFi["WiFi (esp_wifi)"]
        BT["Bluedroid BLE Stack<br/>GAP · GATTS · GATTC"]
        Coex["WiFi + BLE Coexistence"]
    end

    WiFi --> Coex
    BT --> Coex

    subgraph HW["FreeRTOS KERNEL + ESP32 HARDWARE<br/>520KB SRAM / 4MB Flash / RMT / GPIO"]
        RTOS["FreeRTOS Kernel"]
        ESP32["ESP32 Hardware"]
    end

    Coex --> RTOS
    RTOS --> ESP32
```

### Component Map

| Component | Namespace | Service | Role |
|-----------|-----------|---------|------|
| `ObservableSensor` | `Arcana::Sensor` | `SensorService` | Observable pattern, sensor base, DHT driver, shared types |
| `BleService` | `Arcana::Ble` | `BleTransportService` | BLE GAP, GATT server/client, transport layer |
| `CommandService` | `Arcana::Command` | `CommandService` | Command pattern with protobuf + AES-256-CCM + ECDH |
| `MqttService` | `Arcana::Mqtt` | `MqttTransportService` | MQTT5 client transport layer |
| `RgbLed` | `Arcana::Led` | `LedService` | WS2812B RGB LED strip via RMT peripheral |
| `OledDisplay` | `Arcana::Lcd` | `LcdService`, `MainViewModel`, `MainView` | SSD1306 OLED I2C display + MVVM layer |
| `ArcanaTs` | `Arcana::Ats` | — | Time-series DB engine: ChaCha20/AES-CTR, CRC32, pluggable ICipher/IFilePort |
| `AtsStorageService` | `Arcana::Storage` | `AtsStorageService` | Daily `.ats` files on SD card (synthetic ECG signal) + credentials persistence |
| `WifiService` | `Arcana::Wifi` | `WifiService` | WiFi join/retry/rejoin + SNTP sync; wraps `protocol_examples_common` |
| `IoService` | `Arcana::Io` | `IoService` | GPIO button state machine (Button A: upload/cancel, Button B: format) |
| `OtaService` | `Arcana` | `OtaService` | A/B OTA: https download → size + optional CRC-32 → ECDSA signature/board/version verify → slot swap → confirm after clean start, else bootloader rollback (ESP32-S3 16 MB table) |
| `RegistrationService` | `Arcana::Registration` | `RegistrationService` | TOFU device provisioning: HTTP POST → MQTT credentials stored in device.ats |
| `HttpUploadService` | `Arcana::Upload` | `HttpUploadService` | HTTP upload of pending `.ats` files to server; progress callback |
| `LogService` | `Arcana` | — | Structured logging with ATS/device/serial appenders |
| `main/` | `Arcana` / `Arcana::Timer` | `AppContainer`, `TimerService`, `CommandBridgeService` | App entry, 5-phase lifecycle orchestration, timer, command bridge |

### Component Dependency Graph

```mermaid
graph TD
    Main["main<br/>AppContainer, TimerService, CommandBridge"] --> esp_timer
    Main --> CS["CommandService"]
    Main --> RGB["RgbLed"]
    Main --> MQTT["MqttService"]
    Main --> PEC["protocol_examples_common<br/>WiFi helpers"]

    CS --> mbedtls["mbedtls<br/>AES-256-CCM, ECDH, HMAC, SHA-256"]
    CS --> esp_hw["esp_hw_support<br/>CRC-16 ROM acceleration"]
    CS --> BLE["BleService"]
    CS --> OS_r1["ObservableSensor (reused)"]
    CS --> nanopb["nanopb<br/>managed component"]

    BLE --> bt["bt (Bluedroid)"]
    BLE --> nvs["nvs_flash"]
    BLE --> evt["esp_event"]
    BLE --> OS["ObservableSensor<br/>foundation component"]

    OS --> freertos
    OS --> et2["esp_timer"]
    OS --> drv["driver"]

    RGB --> drv2["driver<br/>RMT for WS2812B"]
    RGB --> et3["esp_timer"]
    RGB --> OS_r2["ObservableSensor (reused)"]

    MQTT --> mqtt["mqtt (esp_mqtt)"]
    MQTT --> OS_r3["ObservableSensor (reused)"]
```

---

## Service Pattern

Every service follows a consistent abstract base / Meyer's singleton implementation pattern:

```cpp
// Abstract base (in component include/)
class XxxService {
public:
    struct Input  { Observable<SomeEvent>* Events = nullptr; };  // dependencies
    struct Output { Observable<MyEvent>*   Data   = nullptr; };  // publications

    Input  input;
    Output output;

    virtual esp_err_t init_HAL() = 0;   // Phase 1: hardware peripherals
    virtual esp_err_t init()     = 0;   // Phase 2: subscriptions + logic
    virtual esp_err_t start()    = 0;   // Phase 3: activate
    virtual void      stop()     = 0;   // Deactivate
};

// Implementation (Meyer's singleton)
class XxxServiceImpl : public XxxService {
public:
    static XxxService& getInstance();   // singleton access
    // ... override all four lifecycle methods
private:
    XxxServiceImpl();                   // allocates output Observables
};
```

### Service Map

| Service | Input | Output | Task Ownership |
|---------|-------|--------|----------------|
| **TimerService** | (none) | `FastTimer` (100ms), `BaseTimer` (1000ms) | `esp_timer` fires at fast rate; counter divider produces base rate |
| **SensorService** | (none) | `DataEvents`, `ErrorEvents`, `Sensor*` | ObservableSensor creates FreeRTOS task |
| **BleTransportService** | `SensorDataEvents` | `ConnectionEvents`, `CommandWriteEvents` | Bluedroid stack tasks |
| **MqttTransportService** | `SensorDataEvents` | `CommandEvents`, `ConnectionStatus` | esp_mqtt_client task |
| **LedService** | `TimerEvents` | `LedObservable` | No own task; timer-driven |
| **LcdService** | (hardware) | display handle | No own task; provides `Ssd1306` to MVVM |
| **MainViewModel** | `SensorData`, `StorageStats`, `BaseTimer` | `LcdOutput` (dirty-flagged), `LcdEffect` (toast, once) | No own task; notifies MainView render task |
| **MainView** | `MainViewModel*`, `Ssd1306*` | (renders to display) | Owns `"LcdView"` FreeRTOS task (2048B, blocks on notify) |
| **CommandService** | `Sensor*` | `ResponseEvents`, `KeyExchangeMgr`, `Factory` | EventQueue creates async task |
| **CommandBridgeService** | 8 fields (BLE+MQTT+Command) | (none) | Purely reactive (subscription callbacks) |
| **WifiService** | (none) | (none; imperative) | esp_wifi internal tasks; `bringUp()` is a synchronous call |
| **AtsStorageService** | (none; makes a synthetic ECG signal itself) | `StatsEvents` | Writer task stores it on SD; `isReady()` for boot sync |
| **IoService** | (GPIO) | (none; polled flags) | Owns GPIO poll task (100ms interval) |
| **RegistrationService** | (none; HTTP) | `Credentials` | Imperative HTTP POST; no own task |
| **HttpUploadService** | (none; HTTP) | (progress callback) | Imperative HTTP upload; progress via callback |
| **OtaService** | (none; HTTP) | (none) | OTA partition write |
| **DiagnosticService** | `TimerEvents` | (logs) | No own task; timer-triggered logging |

### Task Ownership Rule

**Goal: ServiceImpl does not call `xTaskCreate`.** Most task lifecycle is owned by the
mechanisms below. Current exceptions (as of 2026-12-10): `IoServiceImpl::start()` (key-poll
task), `AtsStorageServiceImpl` (two pinned storage tasks via `xTaskCreatePinnedToCore`),
`MainView` / `BootSplash` (render tasks) and the `RgbLed` driver (`rgb_cycle` task).

| Task Source | Mechanism | Example |
|-------------|-----------|---------|
| `Observable<T>("name")` | Named constructor creates FreeRTOS task + queue | `"TimerSvc FastTimer"`, `"TimerSvc BaseTimer"`, `"LedSvc Observable"` |
| `EventQueue<T, N>` | `Start()` creates FreeRTOS task | CommandDispatcher async queue |
| `ObservableSensor` | Base class creates sensor reading task | `"sensor_0"` |
| `esp_timer` | ESP-IDF timer task fires callbacks | TimerServiceImpl periodic tick |
| ESP-IDF stacks | Internal tasks | Bluedroid, WiFi, MQTT client |

---

## AppContainer Lifecycle

`AppContainer` (`main/AppContainer.cpp`) is a Meyer's singleton that orchestrates all services through a 5-phase lifecycle, followed by an inline upload-monitor loop:

```mermaid
flowchart TD
    A["app_main()"] --> B["nvs_flash_init()"]
    B --> C["esp_netif_init()"]
    C --> D["esp_event_loop_create_default()"]
    D --> E["AppContainer::getInstance().run()"]
    E --> F["wireServices()<br/>Phase 0: get singletons, wire I/O pointers"]
    F --> G["initHAL()<br/>Phase 1: hardware peripherals<br/>(SD fail → mStorage = nullptr)"]
    G --> H["wireViews()<br/>Phase 1.5: MVVM wiring (after HAL)"]
    H --> I["initServices()<br/>Phase 2: subscriptions + logic<br/>late-wire Bridge inputs"]
    I --> J["mWifi->bringUp()<br/>join (5 attempts), then SNTP sync (up to 10s)"]
    J --> L["startServices()<br/>Phase 3: activate all services<br/>MVVM render task start"]
    L --> M["Wait for AtsStorage ready<br/>(device.ats needed for TOFU)"]
    M --> N["RegistrationService::doRegistration()<br/>TOFU: load or POST /api/register"]
    N --> O["Upload monitor loop<br/>(main task, 500ms poll)"]
```

### Phase 0: wireServices()

Gets singleton references and wires Observable I/O pointers between services:

```
mTimer   = &TimerServiceImpl::getInstance()
mSensor  = &SensorServiceImpl::getInstance()
mLed     = &LedServiceImpl::getInstance()
mBle     = &BleTransportServiceImpl::getInstance()
mMqtt    = &MqttTransportServiceImpl::getInstance()
mBridge  = &CommandBridgeServiceImpl::getInstance()
mCommand = &CommandService::Instance()
mStorage = &AtsStorageServiceImpl::getInstance()
mWifi    = &WifiServiceImpl::getInstance()
mIo      = &IoServiceImpl::getInstance()
mOta     = &OtaServiceImpl::getInstance()
mReg     = &RegistrationServiceImpl::getInstance()
mUpload  = &HttpUploadServiceImpl::getInstance()
mDiag    = &DiagnosticServiceImpl::getInstance()

// Wire dependencies via Input structs
mStorage->input.SensorDataEvents = mSensor->output.DataEvents   // not used yet: storage does not subscribe
mLed->input.TimerEvents          = mTimer->output.BaseTimer
mDiag->input.TimerEvents         = mTimer->output.BaseTimer
mBle->input.SensorDataEvents     = mSensor->output.DataEvents
mMqtt->input.SensorDataEvents    = mSensor->output.DataEvents
```

Output Observables are allocated in constructors, so pointers are valid here. `mSensor->output.Sensor` (the chip driver) is not: `init_HAL()` creates it, so `mCommand->input.Sensor` is wired in Phase 2. Bridge wiring also happens in Phase 2 because it depends on `init()` populating BLE/MQTT/Command output Observables.

### Phase 1: initHAL()

```
mTimer->init_HAL()     // esp_timer_create(periodic callback)
mSensor->init_HAL()    // DhtSensor static instance, output.Sensor = &dht
mBle->init_HAL()       // BleService::Init(), sets output Observable pointers
mLed->init_HAL()       // RgbLed RMT channel setup
mLcd->init_HAL()       // SSD1306 OLED I2C initialization
mMqtt->init_HAL()      // reads Kconfig topic
mStorage->init_HAL()   // SPI SD card mount (dual-FAT exFAT); on failure: mStorage = nullptr
mIo->init_HAL()        // GPIO config for Button A (GPIO5) + Button B (GPIO36)
```

Note: `mStorage->init_HAL()` is not wrapped in `ESP_ERROR_CHECK`. SD failure nulls `mStorage`; system continues without storage.

### Phase 1.5: wireViews()

Called after `initHAL()` so display hardware exists before wiring:

```
sViewModel.input.SensorData    = mSensor->output.DataEvents
sViewModel.input.StorageStats  = mStorage ? mStorage->output.StatsEvents : nullptr
sViewModel.input.BaseTimer     = mTimer->output.BaseTimer

sMainView.input.viewModel  = &sViewModel
sMainView.input.display    = &mLcd->getDisplay()
```

### Phase 2: initServices()

```
mTimer->init()         // computes base divider (base_ms / fast_ms)
mSensor->init()        // subscribes DhtSensor events → service Observables
mBle->init()           // subscribes to SensorDataEvents for GATT notifications
mCommand->input.Sensor = mSensor->output.Sensor   // late-wired: set by init_HAL()
mCommand->init()       // creates KeyExchangeManager, Factory, Dispatcher

// Late wiring: Bridge inputs depend on BLE/MQTT/Command init outputs
mBridge->input.BleConnectionEvents    = mBle->output.ConnectionEvents
mBridge->input.BleCommandWriteEvents  = mBle->output.CommandWriteEvents
mBridge->input.MqttCommandEvents      = mMqtt->output.CommandEvents
mBridge->input.MqttConnectionStatus   = mMqtt->output.ConnectionStatus
mBridge->input.CommandResponseEvents  = mCommand->output.ResponseEvents
mBridge->input.KeyExchangeMgr         = mCommand->output.KeyExchangeMgr
mBridge->input.Factory                = mCommand->output.Factory
mBridge->input.MqttTransport          = mMqtt
mBridge->input.BleServer              = &mBle->server()

mBridge->init()        // subscribes to all event streams
mLed->init()           // subscribes to TimerEvents + own LedObservable
mLcd->init()           // hardware only; no subscriptions (MVVM owns subscriptions)
mMqtt->init()          // subscribes to SensorDataEvents, publishes JSON
mDiag->init()          // subscribes to BaseTimer for periodic logging
mStorage->init()       // semaphore + mutex init (if SD present)
mIo->init()            // GPIO interrupt or poll setup
```

### Phase 3: startServices()

```
mTimer->start()        // esp_timer_start_periodic (100ms)
mSensor->start()       // ObservableSensor FreeRTOS task starts reading
mBle->start()          // BLE advertising begins
mCommand->Start()      // CommandDispatcher async queue task starts
mLed->start()          // sets mRunning=true
mLcd->start()          // sets mRunning=true, shows startup screen
mMqtt->start()         // MQTT5 client connects to broker
mDiag->start()         // diagnostic logging begins
mStorage->start()      // ATS write task starts (if SD present)
mIo->start()           // GPIO poll task starts (100ms interval)

sMainView.start()      // LcdView render task created
sViewModel.init(sMainView.taskHandle())  // ViewModel subscribes, notifies render task
```

---

## Data Flow

### Timer -> LED Cycling

```mermaid
flowchart TD
    A["esp_timer periodic callback<br/>every 100ms, timer task context"] --> B["TimerServiceImpl::<br/>periodic_timer_callback()"]
    B --> C["output.FastTimer→Notify<br/>async: TimerSvc FastTimer 3072B"]
    C --> D["LedServiceImpl<br/>subscribed in init"]
    D --> E{"mRunning?"}
    E -->|Yes| F["build LedFrame<br/>cycle color index"]
    F --> G["output.LedObservable→Notify<br/>async: LedSvc Observable 3072B"]
    G --> H["LedServiceImpl self-subscription"]
    H --> I["RgbLed::SetColor + Show<br/>RMT peripheral"]
    B --> J["every 10th tick"]
    J --> K["output.BaseTimer→Notify<br/>sync: TimerSvc BaseTimer"]
    K --> L["future subscribers at 1000ms rate"]
```

### Sensor -> BLE + LCD + MQTT (Fan-out)

```mermaid
flowchart TD
    A["ObservableSensor task<br/>periodic ReadHardware"] --> B["DhtSensor::ReadHardware<br/>GPIO bit-banging, critical section"]
    B --> C["mDataObservable.Notify<br/>sync, sensor task"]
    C --> D["SensorServiceImpl<br/>subscribed in init"]
    D --> E["output.DataEvents→Notify<br/>async: SensorSvc DataEvents"]
    E --> F["BleTransportServiceImpl"]
    E --> G["MainViewModel<br/>(MVVM)"]
    E --> H["MqttTransportServiceImpl"]
    F --> F1["BleGattServer::<br/>UpdateTemperature / UpdateHumidity"]
    F1 --> F2["esp_ble_gatts_send_indicate<br/>per client"]
    G --> G1["LcdOutput dirty flags<br/>DIRTY_SENSOR set"]
    G1 --> G2["xTaskNotifyGive → MainView<br/>diff-render to SSD1306"]
    H --> H1["snprintf JSON<br/>temperature, humidity, timestamp"]
    H1 --> H2["esp_mqtt_client_publish<br/>arcana/sensor"]
```

### Synthetic ECG -> SD card

```mermaid
flowchart TD
    A["Producer task<br/>synthetic ECG, 1 kHz, 8 channels"] --> B["ring buffer<br/>28-byte records"]
    B --> C["Writer task<br/>ArcanaTsDb::append()"]
    C --> D["SD card, daily .ats file<br/>4KB block, AES-256-CTR encrypted"]
```

### BLE Command -> Response

```mermaid
sequenceDiagram
    participant Client as BLE Client
    participant GATT as BleGattServer
    participant Bridge as CommandBridgeService
    participant Codec as CommandCodec
    participant Cmd as CommandService
    participant Resp as ResponseEvents

    Client->>GATT: Write to 0xFF10
    GATT->>Bridge: CommandWriteEvents→Notify (sync)
    Bridge->>Codec: DecodeRequest()
    Note over Codec: Deframe → Decrypt → pb_decode
    Codec-->>Bridge: CommandRequest
    Bridge->>Cmd: HandleRequest()
    Note over Cmd: Dispatcher → Factory::Create → ICommand::Execute
    Cmd->>Resp: ResponseEvents→Notify (sync)
    Resp->>Bridge: subscribed in init
    Bridge->>Codec: EncodeResponse()
    Note over Codec: pb_encode → Encrypt → Frame
    Codec-->>GATT: SendCommandResponse()
    GATT->>Client: Notify on 0xFF11
```

### MQTT Command -> Response

```mermaid
sequenceDiagram
    participant Broker as MQTT Broker
    participant Handler as esp_mqtt handler
    participant Bridge as CommandBridgeService
    participant Pipeline as Decode/Dispatch
    participant Mqtt as MqttTransportService

    Broker->>Handler: Message on arcana/cmd
    Handler->>Bridge: CommandEvents→Notify (async)
    Bridge->>Pipeline: Same decode/dispatch as BLE
    Pipeline-->>Mqtt: publish("arcana/rsp", framed_response)
```

### BLE Disconnect -> Session Cleanup

```mermaid
flowchart LR
    A["BLE disconnect event"] --> B["ConnectionEvents→Notify"]
    B --> C["CommandBridgeServiceImpl<br/>subscribed in init"]
    C --> D["KeyExchangeManager::<br/>RemoveSession(BLE, connId)"]
```

---

## Arcana Frame Protocol

Every Arcana packet -- whether plaintext or encrypted -- is wrapped in a Frame for transport integrity.

### Wire Layout

```
Offset:  0     1     2     3     4     5     6     7        7+N   7+N+1
       +-----+-----+-----+-----+-----+-----+-----+--------+-----+-----+
       | 0xAC| 0xDA| Ver | Flg | SID |  Length LE | Payload|  CRC-16 LE|
       +-----+-----+-----+-----+-----+-----+-----+--------+-----+-----+
       |<- Magic ->| Ver |     |     |<-- 2B  -->|<- N B ->|<-- 2B  -->|
       |                                                    |
       |<----------------- CRC-16 covers ------------------>|
```

| Field | Offset | Size | Value | Description |
|-------|--------|------|-------|-------------|
| **Magic** | 0 | 2 | `0xAC 0xDA` | "Arcana Data" identifier |
| **Version** | 2 | 1 | `0x01` / `0x02` | `0x01`: registration and plaintext commands. `0x02`: encrypted commands |
| **Flags** | 3 | 1 | bitfield | Bit 0: FIN (last frame in stream); bit 1: key exchange (version 2 only); bits 2-7 reserved (must be 0) |
| **Stream ID** | 4 | 1 | `0x00-0xFF` | Stream identifier for request-response correlation |
| **Length** | 5 | 2 | LE uint16 | Payload length (excludes header and CRC) |
| **Payload** | 7 | N | -- | Encrypted: `[counter:4][cipher][tag:8]`; key exchange: `[salt:16]` in front of that; Plaintext: raw protobuf |
| **CRC-16** | 7+N | 2 | LE uint16 | `esp_crc16_le(0, magic..payload)` (hardware-accelerated on ESP32) |

- **Header**: 7 bytes (Magic + Version + Flags + Stream ID + Length)
- **Trailer**: 2 bytes (CRC-16)
- **Total overhead**: 9 bytes
- **CRC scope**: Magic through end of Payload (excludes the CRC itself)

### Stream ID Ranges

| Range | Usage |
|-------|-------|
| `0x00` | One-shot (no stream, default) |
| `0x01-0x7F` | Client-initiated (client assigns, server echoes) |
| `0x80-0xFE` | Server-initiated push |
| `0xFF` | Version notice: payload is the one version this device speaks |

### Stream Lifecycle

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Server

    Note over C,S: Sync (Ping)
    C->>S: [FIN, SID=0x01] Request
    S->>C: [FIN, SID=0x01] Response (stream complete)

    Note over C,S: Async multi-response (BleScan, future)
    C->>S: [FIN, SID=0x02] Scan Request
    S->>C: [SID=0x02] ACK (Fin=0, more to come)
    S->>C: [SID=0x02] Scan Result 1
    S->>C: [SID=0x02] Scan Result 2
    S->>C: [FIN, SID=0x02] Scan Done (stream complete)
```

### Max Wire Sizes

| Direction | Protobuf Max | + Crypto (12B) | + Frame (9B) | Total |
|-----------|-------------|----------------|--------------|-------|
| Request   | 143 B       | 155 B          | **164 B**    | 164 B |
| Response  | 277 B       | 289 B          | **298 B**    | 298 B |

### FrameCodec API

```cpp
namespace Arcana::Command {

class FrameCodec {
public:
    static constexpr uint8_t  kMagic[2] = {0xAC, 0xDA};
    static constexpr uint8_t  kVersion  = 0x01;
    static constexpr size_t   kOverhead = 9;   // 7 header + 2 CRC
    static constexpr uint8_t  kFlagFin  = 0x01;
    static constexpr uint8_t  kSidNone  = 0x00;

    // Wrap payload into frame (flags defaults to FIN, streamId defaults to 0)
    static bool Frame(const uint8_t* payload, size_t payloadLen,
                      uint8_t* out, size_t outBufSize, size_t& outLen,
                      uint8_t flags = kFlagFin, uint8_t streamId = kSidNone);

    // Unwrap frame, verify magic + version + CRC, return payload + flags + streamId
    static bool Deframe(const uint8_t* frame, size_t frameLen,
                        const uint8_t*& payload, size_t& payloadLen,
                        uint8_t& flags, uint8_t& streamId);
};

}
```

---

## Command Protocol

### Overview

The CommandService provides a **unified binary command pipeline** shared by BLE and MQTT. Both channels use identical framed protobuf wire format. AES-256-CCM encryption is on in `sdkconfig.defaults`; a build without it accepts plaintext commands.

```mermaid
flowchart TB
    BLE["BLE Write (0xFF10)"] --> Deframe
    MQTT["MQTT (arcana/cmd)"] --> Deframe

    Deframe["FrameCodec::Deframe<br/>verify magic + version + CRC-16"]
    Deframe --> Decode["CommandCodec.DecodeRequest<br/>counter:4 · ciphertext:N · tag:8 → protobuf<br/>session key; command key only for KeyExchange"]
    Decode --> Dispatch["CommandDispatcher (EventQueue)<br/>CommandFactory.Create()"]
    Dispatch --> Execute["ICommand.Execute()<br/>→ CommandResponse"]
    Execute --> Encode["CommandCodec.EncodeResponse<br/>protobuf → counter:4 · ciphertext:N · tag:8"]
    Encode --> Frame["FrameCodec::Frame<br/>wrap with magic + version + length + CRC-16"]

    Frame --> BLEOut["BLE Notify (0xFF11)"]
    Frame --> MQTTOut["MQTT (arcana/rsp)"]
```

### Cluster + Command Dispatch

Commands follow a **Matter/ZCL-style two-layer dispatch**: a `Cluster` identifies the domain, and a `Command` ID selects the operation within that cluster.

| Cluster | ID | Command | ID | Type | Description |
|---------|----|---------|----|------|-------------|
| **System** | `0x00` | Ping | `0x01` | Sync | Returns timestamp (microseconds since boot) |
| | | GetDeviceInfo | `0x02` | Sync | Chip model, IDF version, free heap, MAC |
| **Sensor** | `0x01` | GetData | `0x01` | Sync | Current temperature + humidity |
| | | SetNotifyInterval | `0x02` | Sync | Change sensor polling interval: 1000–60000 ms (same range as the Kconfig option), otherwise status `0x02` and no change. Kept until the next reboot |
| **Ble** | `0x02` | GetStatus | `0x01` | Sync | Connected clients, advertising state |
| | | SetDeviceName | `0x02` | Sync | Update BLE device name (until the next reboot; not persisted) |
| | | Scan | `0x03` | **Async** | Trigger a BLE scan; the response carries the duration used, scan results are not returned |
| **Mqtt** | `0x03` | GetStatus | `0x01` | Sync | MQTT connection state |
| **Security** | `0x04` | KeyExchange | `0x01` | Sync | ECDH P-256 key exchange (requires encryption) |
| **Ota** | `0x05` | StartUpdate | `0x01` | **Async** | Begin firmware update (host/port/path/size/crc32); runs in background task, ends in reset |
| | | GetProgress | `0x02` | Sync | Poll update state: `{active, percent}` |

### Status Codes

| Code | Name | Description |
|------|------|-------------|
| `0x00` | OK | Success |
| `0x01` | UnknownCommand | Cluster or command not recognized |
| `0x02` | InvalidParam | Payload validation failed |
| `0x03` | Busy | Resource busy (e.g., scan in progress) |
| `0xFF` | Error | Generic error |

### Wire Format (Protobuf)

```protobuf
// arcana_cmd.proto
message CmdRequest {
  uint32 cluster = 1;    // Cluster domain (System=0, Sensor=1, Ble=2, Mqtt=3, Security=4)
  uint32 command = 2;    // Command ID within cluster
  bytes  payload = 3;    // max 128 bytes
}

message CmdResponse {
  uint32 cluster = 1;    // Cluster domain (echo)
  uint32 command = 2;    // Command ID (echo)
  uint32 status  = 3;    // 0 = OK
  bytes  payload = 4;    // max 256 bytes
}
```

### Complete Wire Encoding

```
Plaintext:     Frame v1( protobuf_bytes )
Encrypted:     Frame v2( [counter:4 LE][AES-CCM(protobuf_bytes)][tag:8] )
Key exchange:  Frame v2, flag 0x02( [salt:16][counter:4 = 0][AES-CCM(protobuf_bytes)][tag:8] )
```

---

## Protocol Samples

### Sample 1: Plaintext Ping Request

System::Ping -- cluster=0x00, command=0x01, no payload.

**Protobuf encoding** (4 bytes):
```
08 00        <- field 1 (cluster) varint = 0x00
10 01        <- field 2 (command) varint = 0x01
             <- field 3 (payload) omitted (empty)
```

**Framed wire** (13 bytes):
```
Offset  Hex                          Description
------  ---------------------------  -----------
 0-1    AC DA                        Magic "Arcana Data"
 2      01                           Version 1
 3      01                           Flags (FIN=1)
 4      00                           Stream ID (0 = one-shot)
 5-6    04 00                        Length = 4 (LE)
 7-10   08 00 10 01                  Payload (protobuf)
 11-12  xx xx                        CRC-16 (LE, computed over bytes 0..10)
```

### Sample 2: Encrypted Ping Request

Same Ping request in a session, as in `Tests/vectors/command_v2.txt`.

**Inner protobuf** (2 bytes, the zero cluster is omitted): `10 01`

**Encrypted payload** (14 bytes = 4 counter + 2 ciphertext + 8 tag):
```
00 00 00 00              <- TX counter = 0 (LE uint32), the first message of the session
fe a1                    <- AES-256-CCM ciphertext (same length as plaintext)
eb de 71 a3 d0 c5 9a d2  <- Authentication tag (8 bytes)
```

**Framed wire** (23 bytes):
```
Offset  Hex                                            Description
------  ---------------------------------------------  -----------
 0-1    AC DA                                          Magic
 2      02                                             Version 2
 3      01                                             Flags (FIN=1)
 4      00                                             Stream ID (0 = one-shot)
 5-6    0E 00                                          Length = 14 (LE)
 7-10   00 00 00 00                                    Counter (LE)
 11-12  FE A1                                          Ciphertext
 13-20  EB DE 71 A3 D0 C5 9A D2                        Auth tag (8B)
 21-22  E2 7F                                          CRC-16 (LE)
```

### Sample 3: Security::KeyExchange Request

The KeyExchange request carries a 64-byte P-256 public key, encrypted with a key that is derived from the command key and the salt in the message.

**Inner protobuf** (70 bytes):
```
08 04              <- cluster = 0x04 (Security)
10 01              <- command = 0x01 (KeyExchange)
1A 40 ...          <- payload = 64 bytes (client public key: X||Y)
```

**Encrypted payload** (98 bytes = 16 salt + 4 counter + 70 ciphertext + 8 tag)

**Framed wire** (107 bytes; the response is 139 bytes, so BLE needs an ATT MTU of at least 142):
```
AC DA 02 03 00 62 00  Magic + Version 2 + Flags(FIN, key exchange) + SID(0) + Length=98 (LE)
[encrypted_payload: 98 bytes]
xx xx                 CRC-16 (LE)
```

### Decode/Encode Flow Summary

```mermaid
flowchart TB
    subgraph RX["RECEIVE (Decode)"]
        direction TB
        R1["Raw bytes from BLE/MQTT"]
        R1 --> R2["FrameCodec::Deframe()<br/>Check magic 0xAC 0xDA · version<br/>Read flags + stream ID + length<br/>Verify CRC-16"]
        R2 --> R3["payload pointer + length + flags + streamId"]
        R3 --> R4["CommandCodec::DecodeRequest()<br/>Encrypted: session key, or salted key for KeyExchange<br/>Strip counter:4, decrypt, verify tag:8<br/>Decode protobuf"]
        R4 --> R5["CommandRequest struct"]
    end

    subgraph TX["SEND (Encode)"]
        direction TB
        S1["CommandResponse struct"]
        S1 --> S2["CommandCodec::EncodeResponse()<br/>Encode protobuf<br/>If encrypted: AES-256-CCM<br/>→ counter:4 · ciphertext:N · tag:8"]
        S2 --> S3["FrameCodec::Frame()<br/>Header: 0xAC 0xDA · version · flags · SID · length<br/>Copy payload · Append CRC-16"]
        S3 --> S4["Send framed bytes via BLE/MQTT"]
    end
```

---

## Security

### Encryption (AES-256-CCM)

`CMD_ENCRYPTION_ENABLED`: `y` in `sdkconfig.defaults` (the Kconfig default is `n`).

| Parameter | Value |
|-----------|-------|
| Algorithm | AES-256-CCM (via mbedtls) |
| Key size | 256-bit (32 bytes) |
| Auth tag | 8 bytes |
| Nonce | 13 bytes (9-byte SHA-256 derived prefix + 4-byte LE counter) |
| Keys | One per direction and session; one per key exchange message. Never two messages with the same key and nonce |
| Wire overhead | 12 bytes (4B counter + 8B tag); key exchange 28 bytes (+ 16B salt) |
| Command key | `CMD_ENCRYPTION_PSK` (64 hex chars) until registration, then the per-device key. The Kconfig default is a public placeholder: set your own before you ship. The build warns while the placeholder is set |

### ECDH P-256 Key Exchange

Provides **Perfect Forward Secrecy** -- per-connection session keys are derived independently from the PSK. If the PSK is compromised, past session traffic remains protected.

```mermaid
sequenceDiagram
    participant Client
    participant Server as Server (ESP32)

    Client->>Server: KeyExchange request under HKDF(PSK, random salt, "ARCANA-HANDSHAKE-V2-C2D")
    Note right of Client: payload = [client_pub_x:32][y:32]

    Note over Server: Generate server keypair (P-256)
    Note over Server: ECDH → shared_secret (32 bytes)
    Note over Server: key C2D = HKDF-SHA256(ikm=shared_secret, salt=PSK, info="ARCANA-SESSION-V2-C2D")
    Note over Server: key D2C = HKDF-SHA256(ikm=shared_secret, salt=PSK, info="ARCANA-SESSION-V2-D2C")
    Note over Server: auth_tag = HMAC-SHA256(PSK, server_pub || client_pub)

    Note over Server: Install session
    Server->>Client: KeyExchange response under HKDF(PSK, new random salt, "ARCANA-HANDSHAKE-V2-D2C")
    Note left of Server: payload = [server_pub:64][auth_tag:32]

    Client->>Server: Commands under key C2D
    Server->>Client: Responses under key D2C
```

### Session Management

| Property | Value |
|----------|-------|
| Max concurrent sessions | 4 (3 BLE + 1 MQTT) |
| Session key derivation | HKDF-SHA256, one key per direction (manual impl, MBEDTLS_HKDF_C not available) |
| Auth tag | HMAC-SHA256(PSK, server_pub \|\| client_pub) -- 32 bytes |
| Without a session | Only KeyExchange is accepted. Any other command is dropped without an answer |
| KeyExchange response | Own salted key. If no session could be installed it carries status `Error` |
| KeyExchange replay | The last 8 salts are refused. An older recording, or one from before a reboot, starts a key exchange that only the holder of the client's private key can finish |
| New KeyExchange over MQTT | MQTT does not report that a client has gone, so a new one is allowed. The old session ends when the first command under the new key arrives |
| Client of another version | Gets a plaintext notice (stream ID `0xFF`) with the version this device speaks |
| BLE disconnect | Session automatically removed via ConnectionEvents subscription |
| Thread safety | FreeRTOS mutex protects session table across BLE/MQTT tasks |

### Integrity Protection by Mode

| Mode | Encryption Auth | Frame CRC-16 | Protection Level |
|------|----------------|--------------|------------------|
| Plaintext | None | Yes | Corruption detection |
| Key exchange | AES-CCM tag (8B) | Yes | Tampering + corruption |
| Session Encrypted | AES-CCM tag (8B) | Yes | Tampering + corruption + PFS |

### Updating from Command Protocol Version 1

Version 2 uses a separate key per direction and executes commands only inside a session.
Firmware up to 1.7.1 speaks version 1, so **firmware and clients must be updated together**. There is no switch that allows version 1.

| Device | Client | Result |
|--------|--------|--------|
| Version 2 | Version 2 | Works |
| Version 2 | Version 1 | Nothing is executed. The device logs the version and answers with the version notice; the old tools print a deframe error |
| Version 1 | Version 2 | The device drops the frame and does not answer; the tools say to check the firmware version |

Update these together: the firmware, `tools/arcana_cmd_proto.py`, `ble_crypto_test.py`,
`mqtt_crypto_test.py`, `mqtt_monitor.py`, and any client of your own. The command key (PSK or
per-device key), registration, the plaintext protocol and the GATT and MQTT names stay as they
are, and devices do not have to register again. A client of your own can check itself against
the known answers in `Tests/vectors/command_v2.txt`, which the firmware tests and the Python
tools use too.

---

## BLE Dual-Role

### GATT Server -- Environmental Sensing (0x181A)

| Characteristic | UUID | Properties | Format |
|---------------|------|------------|--------|
| Temperature | 0x2A6E | Read + Notify | `int16_t` (Celsius * 100) |
| Humidity | 0x2A6F | Read + Notify | `uint16_t` (% * 100) |
| Sensor Status | 0xFF01 | Read | `uint8_t` |
| Command | 0xFF10 | Write | Binary (framed protobuf or encrypted) |
| Response | 0xFF11 | Notify | Binary (framed protobuf or encrypted) |

**Features:**
- Attribute table approach (`esp_ble_gatts_create_attr_tab`), 14 attributes total
- CCCD state kept per client, 3 slots. Advertising is restarted on disconnect only, not while a client is connected, so in practice one central at a time
- Automatic re-advertising after client disconnect
- Observable for connection events and command writes
- Server advertises a preferred ATT MTU of 517 (`esp_ble_gatt_set_local_mtu`)

**MTU note (verified on hardware):** a Response notify can only carry `ATT_MTU - 3`
bytes. At the BLE default `ATT_MTU = 23` that is 20 bytes, so a response longer than
20 bytes is silently truncated (`BT_GATT: attribute value too long, truncated to 20`).
Example: the System::Ping response is 21 bytes (9 frame + 12 protobuf incl. the 8-byte
µs timestamp) and loses its last byte at default MTU. Only the **central** can raise the
MTU — after it requests an MTU exchange (e.g. nRF Connect's *Request MTU* → 247) the full
21 bytes arrive intact. The device already supports up to 517, so no firmware change is
needed; clients sending responses > 20 bytes should negotiate a larger MTU on connect.

To verify BLE receive end-to-end without a custom client: connect, enable notify on
0xFF11, and write the plaintext Ping frame `AC DA 01 01 00 04 00 08 00 10 01 F8 3F` to
0xFF10 — the device logs `Command write … → Executing cluster=0x00 cmd=0x01 (source=0)`
and notifies the Ping response on 0xFF11.

### GATT Client -- Remote Sensor Discovery (Experimental)

Not used by the running app: the sequence below starts at `BleGattClient::Connect()`, which
nothing calls yet.

```mermaid
flowchart LR
    A["Scan"] --> B["Connect"]
    B --> C["MTU Negotiation"]
    C --> D["Service Discovery"]
    D --> E["Characteristic Discovery"]
    E --> F["CCCD Discovery"]
    F --> G["Register for Notify"]
    G --> H["Write CCCD"]
    H --> I["Receive Notifications"]
```

### GAP -- Advertising & Scanning

| Parameter | Value |
|-----------|-------|
| ADV Type | `ADV_TYPE_IND` (connectable undirected) |
| ADV Interval | 20-40 ms |
| Scan Type | Active |
| Scan Interval / Window | 50 ms / 30 ms |
| Device Name | `ARCANA-ESP32S3` on both targets (configurable via Kconfig) |
| Appearance | Generic Sensor (0x0540) |

### BLE + WiFi Coexistence

Both WiFi and BLE run simultaneously via ESP-IDF's software coexistence manager (`CONFIG_ESP_COEX_SW_COEXIST_ENABLE`). The MQTT5 client operates over WiFi while BLE handles local sensor communication.

---

## Observable Pattern

### Construction Modes

| Mode | Constructor | Dispatch | Task Created? |
|------|-------------|----------|---------------|
| **Synchronous** | `Observable<T>()` | In caller's thread | No |
| **Asynchronous** | `Observable<T>("name")` | Dedicated FreeRTOS task + queue | Yes |

Asynchronous mode is used for all service-level Observables (decouples producers from consumers). Synchronous mode is used for hardware-level callbacks within components.

### Variants

| Variant | Heap | Callback Type | Max Subscribers | Use Case |
|---------|------|---------------|-----------------|----------|
| `Observable<T>` | Yes | `std::function` | Unlimited | General use |
| `Observable<T, N>` | Yes | `std::function` | N (compile-time) | Bounded resources |
| `StaticObservable<T, N>` | No | Function pointer | N (compile-time) | Memory-constrained |

### Utilities

| Utility | Purpose |
|---------|---------|
| `Subscription<T>` | RAII guard, auto-unsubscribes on destruction |
| `EventQueue<T, N>` | Standalone FreeRTOS queue + task (used by CommandDispatcher) |
| `WeakObserver<T, Owner>` | Wraps `std::weak_ptr`, skips expired observers |
| `Subject<Events...>` | Variadic base for components emitting multiple event types |

### Event Hierarchy (SensorTypes)

```mermaid
graph TD
    IModel["IModel<br/>interface, runtime type ID without RTTI"]
    IModel --> SensorData["SensorData<br/>Value, Temperature, Humidity, Quality, Timestamp"]
    IModel --> SensorError["SensorError<br/>ErrorCode, Message"]
    IModel --> ThresholdEvent["ThresholdEvent<br/>High/Low, Value, Threshold"]
    IModel --> LifecycleEvent["LifecycleEvent<br/>Started/Stopped/Initialized/Deinitialized"]
```

---

## Task Architecture

| Task | Stack | Priority | Owner | Created By |
|------|-------|----------|-------|------------|
| `"TimerSvc FastTimer"` | 3072 | 5 | Observable | TimerServiceImpl constructor |
| `"TimerSvc BaseTimer"` | 3072 | 5 | Observable | TimerServiceImpl constructor |
| `"sensor_0"` | 4096 (Kconfig) | 5 | ObservableSensor | ObservableSensor::Start() |
| `"SensorSvc DataEvents"` | 2048 | 5 | Observable | SensorServiceImpl constructor |
| `"SensorSvc ErrorEvents"` | 2048 | 5 | Observable | SensorServiceImpl constructor |
| `"LedSvc Observable"` | 3072 | 5 | Observable | LedServiceImpl constructor |
| `"MqttSvc CommandEvents"` | 2048 | 5 | Observable | MqttTransportServiceImpl constructor |
| `"MqttSvc ConnStatus"` | 2048 | 5 | Observable | MqttTransportServiceImpl constructor |
| `"LcdView"` | 2048 | 2 | MainView | `MainView::start()` |
| IoService poll task | 2048 (est) | 5 | IoServiceImpl | `IoServiceImpl::start()` |
| CommandDispatcher | 4096 (Kconfig) | 5 | EventQueue | CommandService::Start() |
| BT Controller | (internal) | High | Bluedroid | BleService::Init() |
| BT Host | (internal) | High | Bluedroid | BleService::Init() |
| WiFi | (internal) | -- | esp_wifi | WifiServiceImpl::connect() |
| MQTT Client | (internal) | -- | esp_mqtt | MqttTransportService::start() |
| esp_timer | (internal) | 22 | esp_timer | System startup |
| main task | 4096 (app_main default) | 1 | AppContainer | app_main (upload monitor loop) |

---

## Supported Boards

The firmware targets two boards from one codebase. CMake selects the board
implementation by `IDF_TARGET`; all platform-independent logic lives in
`main/share/` and each board contributes a `BoardConfig.hpp` + `Board.cpp`
factory (display + sensor) plus any board-only HAL drivers.

| | **ESP32 DevKit** (classic) | **ALIENTEK DNESP32S3** |
|---|---|---|
| Target | `esp32` (Xtensa LX6, dual-core) | `esp32s3` (Xtensa LX7, dual-core) |
| Module | ESP32-WROOM | ESP32-S3-WROOM-1 **N16R8** |
| Flash / PSRAM | 4 MB / — | 16 MB / 8 MB Octal PSRAM |
| Display | SSD1306 OLED (I²C, 128×64) | ST7789 SPI LCD (320×240, SPILCD socket) |
| Environment sensor | DHT11/DHT22 (GPIO15) | S3 internal die-temperature sensor¹ |
| IO expander | — | XL9555 (16-bit, I²C0) — keys, LCD/camera power, beeper |
| SD card | SDSPI (CLK4/MOSI32/MISO17/CS27 @ 4 MHz) | SDSPI onboard TF slot (CLK12/MOSI11/MISO13/CS2 @ 20 MHz, ~1.1 MB/s) |
| Buttons | A=GPIO5, B=GPIO36 | A disabled², B=BOOT key (IO0) |
| Partition table | 4 MB factory-only | 16 MB **A/B OTA** (ota_0/ota_1 + 7.9 MB FAT) |
| Flash/monitor | external USB-UART | native USB-C (USB-Serial-JTAG) or CH340 |

¹ The DNESP32S3 has no wirable ambient temp/humidity sensor — the U4 DHT
socket only reaches the LCD DC line or the BOOT key — so the sensor pipeline
is fed by the chip's internal temperature sensor (reads above ambient).
² KEY0–3 sit behind the XL9555 expander; GPIO5 is the camera's D1 line.

Full DNESP32S3 pin map, mux-conflict matrix, OV5640 camera and ESP-Prog-2
notes: [`docs/DNESP32S3-pinmap.md`](docs/DNESP32S3-pinmap.md).

## Getting Started

### Prerequisites

- [ESP-IDF v6.0.3+](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/get-started/)
- An ESP32 or ESP32-S3 development board (see [Supported Boards](#supported-boards))

### Build & Flash

```bash
git clone https://github.com/jrjohn/arcana-embedded-esp32.git
cd arcana-embedded-esp32

# Set up ESP-IDF environment
source ~/.espressif/v6.0.3/esp-idf/export.sh

# Configure credentials (required on first clone)
cp sdkconfig.credentials.example sdkconfig.credentials
# Edit sdkconfig.credentials with your Wi-Fi and MQTT settings

# --- Classic ESP32 DevKit ---
idf.py set-target esp32          # default; sdkconfig.defaults applies
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor

# --- ALIENTEK DNESP32S3 ---
idf.py set-target esp32s3        # picks up sdkconfig.defaults.esp32s3 + board dir
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor   # native USB-C

# NOTE: switching the OTA partition layout (esp32 <-> esp32s3) requires a
# one-time `idf.py erase-flash` so stale NVS/app data does not linger.
```

Per-board pin assignments, flash size and PSRAM come from `IDF_TARGET`-gated
Kconfig defaults and `sdkconfig.defaults.<target>` — no manual menuconfig
needed to switch boards.

### Credentials

Wi-Fi and MQTT broker settings are stored in `sdkconfig.credentials` which is **gitignored**.

| File | Purpose | Git |
|------|---------|-----|
| `sdkconfig.defaults` | Base config (BT, partition, etc.) | Committed |
| `sdkconfig.credentials.example` | Template for credentials | Committed |
| `sdkconfig.credentials` | **Your Wi-Fi SSID/password, MQTT broker IP** | **Gitignored** |
| `sdkconfig` | Full generated config (build output) | Gitignored |

`CMakeLists.txt` loads `sdkconfig.defaults` then overlays `sdkconfig.credentials` automatically. Values in credentials override the placeholder defaults in Kconfig.

### Configuration

```bash
idf.py menuconfig
```

| Menu | Option | Default |
|------|--------|---------|
| **Arcana Timer** | Fast Interval | 100 ms |
| | Base Interval | 1000 ms |
| **RGB LED** | GPIO Pin | 26 |
| | Number of LEDs | 3 |
| | Cycle Interval | 1000 ms |
| **Observable Sensor** | DHT Type | DHT11 |
| | GPIO Pin | 15 (esp32) / -1 disabled (esp32s3 uses internal tsens) |
| | Read Interval | (Kconfig) |
| **ATS Storage** | SD SPI pins | per-target (esp32: 4/32/17/27 · esp32s3: 12/11/13/2) |
| | SD SPI max freq | 4 MHz (esp32) / 20 MHz (esp32s3) |
| | Boot benchmark | OFF |
| **BLE Service** | Device Name | `ARCANA-ESP32S3` |
| | Max Connections | 3 |
| **Command Service** | Encryption (AES-256-CCM) | ON (`sdkconfig.defaults`) |
| | PSK (64 hex chars) | `0011...EEFF` (public placeholder, replace it) |
| **MQTT Service** | Cmd Topic | `arcana/cmd` |
| | Rsp Topic | `arcana/rsp` |
| **MQTT Configuration** | Broker URL | (via `sdkconfig.credentials`) |
| **WiFi** | SSID / Password | (via `sdkconfig.credentials`) |

---

## Project Structure

```
arcana-embedded-esp32/
+-- components/
|   +-- ObservableSensor/            # Foundation: Observable, sensor, shared types
|   |   +-- include/
|   |   |   +-- Observable.hpp           # Observable<T,N>, EventQueue, StaticObservable
|   |   |   +-- ObservableSensor.hpp     # Sensor base with RTOS task
|   |   |   +-- SensorTypes.hpp          # IModel, SensorData, std::variant events
|   |   |   +-- SensorService.hpp        # Abstract service base
|   |   |   +-- SensorServiceImpl.hpp    # Meyer's singleton impl
|   |   |   +-- DhtSensor.hpp            # DHT11/DHT22 GPIO bit-bang driver
|   |   |   +-- TimerTypes.hpp           # TimerTick struct (shared)
|   |   +-- ObservableSensor.cpp
|   |   +-- SensorServiceImpl.cpp
|   |   +-- DhtSensor.cpp
|   |   +-- CMakeLists.txt / Kconfig
|   |
|   +-- BleService/                  # BLE dual-role transport
|   |   +-- include/
|   |   |   +-- BleService.hpp           # BLE facade
|   |   |   +-- BleTransportService.hpp  # Abstract service base
|   |   |   +-- BleTransportServiceImpl.hpp
|   |   |   +-- BleGattServer.hpp        # GATT Server (Env Sensing + Command)
|   |   |   +-- BleGattClient.hpp        # GATT Client (scan + connect)
|   |   |   +-- BleGap.hpp              # GAP advertising + scanning
|   |   |   +-- BleTypes.hpp / BleUuids.hpp
|   |   +-- src/
|   |   |   +-- BleService.cpp / BleTransportServiceImpl.cpp
|   |   |   +-- BleGattServer.cpp / BleGattClient.cpp / BleGap.cpp
|   |   +-- CMakeLists.txt / Kconfig
|   |
|   +-- CommandService/              # Command pipeline + crypto
|   |   +-- include/
|   |   |   +-- CommandService.hpp       # Singleton facade
|   |   |   +-- CommandDispatcher.hpp    # EventQueue async dispatch
|   |   |   +-- CommandFactory.hpp       # Cluster+Command -> ICommand
|   |   |   +-- CommandTypes.hpp         # Enums, Request/Response structs
|   |   |   +-- CommandCodec.hpp         # Protobuf + AES-256-CCM codec
|   |   |   +-- FrameCodec.hpp          # Frame/Deframe: magic + ver + CRC-16
|   |   |   +-- CryptoEngine.hpp        # AES-256-CCM encrypt/decrypt
|   |   |   +-- KeyExchangeManager.hpp  # ECDH P-256, session management
|   |   |   +-- ICommand.hpp            # Command interface
|   |   |   +-- commands/               # 9 ICommand implementations
|   |   +-- src/
|   |   |   +-- CommandService.cpp / CommandFactory.cpp / CommandDispatcher.cpp
|   |   |   +-- CommandCodec.cpp / CryptoEngine.cpp / KeyExchangeManager.cpp
|   |   |   +-- arcana_cmd.pb.c         # nanopb generated
|   |   +-- proto/
|   |   |   +-- arcana_cmd.proto / arcana_cmd.options
|   |   +-- CMakeLists.txt / Kconfig / idf_component.yml
|   |
|   +-- MqttService/                 # MQTT5 transport
|   |   +-- include/
|   |   |   +-- MqttTransportService.hpp
|   |   |   +-- MqttTransportServiceImpl.hpp
|   |   +-- MqttTransportServiceImpl.cpp
|   |   +-- CMakeLists.txt / Kconfig
|   |
|   +-- RgbLed/                      # WS2812B LED strip via RMT
|   |   +-- include/
|   |   |   +-- RgbLed.hpp               # RMT driver
|   |   |   +-- LedService.hpp           # Abstract service base
|   |   |   +-- LedServiceImpl.hpp       # Meyer's singleton impl
|   |   +-- RgbLed.cpp / LedServiceImpl.cpp
|   |   +-- CMakeLists.txt / Kconfig
|   |
|   +-- ArcanaTs/                    # Time-series DB engine
|   |   +-- include/
|   |   |   +-- ats/ArcanaTsDb.hpp        # Core DB: append, query, rotate
|   |   |   +-- ats/ICipher.hpp / IMutex.hpp / IFilePort.hpp  # Interfaces
|   |   |   +-- ChaCha20.hpp / ChaCha20Cipher.hpp / NullCipher.hpp
|   |   |   +-- Esp32AesCtrCipher.hpp / FreeRtosMutex.hpp / VfsFilePort.hpp
|   |   +-- src/ (ArcanaTsDb.cpp, VfsFilePort.cpp)
|   |   +-- CMakeLists.txt
|   |
|   +-- AtsStorageService/           # SD card time-series storage
|   |   +-- include/
|   |   |   +-- AtsStorageService.hpp        # Abstract base
|   |   |   +-- impl/AtsStorageServiceImpl.hpp
|   |   +-- CMakeLists.txt
|   |
|   +-- WifiService/                 # WiFi + SNTP
|   |   +-- include/
|   |   |   +-- WifiService.hpp / impl/WifiServiceImpl.hpp
|   |   +-- WifiServiceImpl.cpp / CMakeLists.txt
|   |
|   +-- IoService/                   # GPIO button service
|   |   +-- include/
|   |   |   +-- IoService.hpp / impl/IoServiceImpl.hpp
|   |   +-- CMakeLists.txt
|   |
|   +-- OtaService/                  # OTA firmware update
|   |   +-- include/OtaService.hpp / impl/OtaServiceImpl.hpp
|   |   +-- OtaServiceImpl.cpp / CMakeLists.txt
|   |
|   +-- RegistrationService/         # TOFU device provisioning
|   |   +-- include/
|   |   |   +-- RegistrationService.hpp / impl/RegistrationServiceImpl.hpp
|   |   +-- CMakeLists.txt
|   |
|   +-- HttpUploadService/           # HTTP file upload
|   |   +-- include/
|   |   |   +-- HttpUploadService.hpp / impl/HttpUploadServiceImpl.hpp
|   |   +-- CMakeLists.txt
|   |
|   +-- LogService/                  # Structured logging (ATS + serial appenders)
|       +-- include/ (Log.hpp, EventCodes.hpp, AtsAppender.hpp, ...)
|       +-- CMakeLists.txt
|
+-- main/
|   +-- app_main.cpp                     # Entry: NVS + netif + event loop + AppContainer::run()
|   +-- AppContainer.hpp / AppContainer.cpp  # 5-phase lifecycle orchestration
|   +-- TimerService.hpp                 # Abstract base (esp_timer periodic ticks)
|   +-- impl/TimerServiceImpl.hpp / .cpp # Meyer's singleton impl
|   +-- CommandBridgeService.hpp         # Abstract base (glue service)
|   +-- impl/CommandBridgeServiceImpl.hpp / .cpp
|   +-- DiagnosticService.hpp / impl/DiagnosticServiceImpl.hpp / .cpp
|   +-- CMakeLists.txt / Kconfig.projbuild / idf_component.yml
|
+-- partitions.csv                       # Custom partition table (~4MB app)
+-- sdkconfig.defaults                   # Base config (committed)
+-- sdkconfig.credentials.example        # Credentials template (committed)
+-- sdkconfig.credentials                # Your Wi-Fi/MQTT secrets (gitignored)
+-- sdkconfig                            # Generated full config (gitignored)
+-- CMakeLists.txt                       # Project config (MINIMAL_BUILD)
+-- README.md
```

---

## Adding a New Command

```cpp
// 1. Add command ID to the appropriate cluster namespace in CommandTypes.hpp
namespace SensorCmd {
    static constexpr uint8_t GetData           = 0x01;
    static constexpr uint8_t SetNotifyInterval = 0x02;
    static constexpr uint8_t Calibrate         = 0x03;  // NEW
}

// 2. Create header-only command
class CalibrateCommand : public ICommand {
public:
    CommandResponse Execute(const CommandRequest& req) override {
        CommandResponse rsp;
        rsp.Source = req.Source;
        rsp.ConnectionId = req.ConnectionId;
        rsp.ClusterId = Cluster::Sensor;
        rsp.Command = SensorCmd::Calibrate;
        rsp.Status = kStatusOk;
        // Fill rsp.Payload...
        return rsp;
    }
};

// 3. Add to CommandFactory::Create() switch
case Cluster::Sensor:
    switch (cmd) {
    case SensorCmd::Calibrate:
        return std::make_unique<CalibrateCommand>();
    // ...
    }
```

---

## Verification

1. **Build**: `idf.py build`
2. **LED Cycling**: 3 WS2812B LEDs cycle colors at 100ms intervals via FastTimer (timer-driven)
3. **BLE Sensor**: Use nRF Connect to scan for `ARCANA-ESP32S3`, subscribe to Temperature/Humidity notifications
4. **BLE Command**: Write framed binary to 0xFF10, receive framed response on 0xFF11
5. **MQTT Command**: Publish framed binary to `arcana/cmd`, subscribe to `arcana/rsp`
6. **Frame Validation**: Send garbage bytes (wrong magic / bad CRC), verify `FrameCodec::Deframe` rejects
7. **Encryption**: Send a command without a KeyExchange, verify that it is not executed
8. **Key Exchange**: Send KeyExchange (Security/0x01) with client P-256 public key, verify session-encrypted subsequent commands
9. **Session Cleanup**: Disconnect BLE, verify session removed, the next command needs a new KeyExchange

### RAM budget and safe flashing

Host tests and arch-check cannot see memory. After every firmware build:

```bash
tools/ram-budget.sh build        # .data+.bss vs tools/ram-budget.conf; also checks TWDT panic is on
```

Flash a board only through the safe flasher (full-flash backup, DTR/RTS held low, boot check):

```bash
tools/flash-safe.py -p /dev/ttyUSB0 --dry-run          # print the plan
tools/flash-safe.py -p /dev/ttyUSB0                    # backup -> write -> verify boot
tools/flash-safe.py --check-log boot.log               # judge a captured boot log
```

It passes only when the boot log shows `All services running` and
`MEM internal_free=<n>` with `<n>` ≥ 40960 (`--min-internal-free`), and always prints the
rollback command (`esptool write-flash 0x0 flash-backups/<chip>-<size>-<UTC>.bin`).
See AGENTS.md §6.

---

## Roadmap

- [x] Type-safe Observable template (dynamic + static + async)
- [x] RAII Subscription guard + WeakObserver
- [x] IModel polymorphic events + std::variant alternative
- [x] EventQueue async dispatch
- [x] **Service pattern (abstract base + Input/Output + 5-phase lifecycle)**
- [x] **AppContainer orchestration (wire -> initHAL -> wireViews -> init -> start)**
- [x] **TimerService (esp_timer periodic ticks via Observable)**
- [x] BLE GATT Server (Environmental Sensing 0x181A)
- [ ] BLE GATT Client (code + host tests exist; the app never connects to a remote sensor)
- [x] WiFi + BLE coexistence
- [x] ObservableSensor -> BLE bridge
- [x] **Unified Command Pipeline (BLE + MQTT)**
- [x] **nanopb Protobuf wire format**
- [x] **AES-256-CCM encryption**
- [x] **ECDH P-256 key exchange (Perfect Forward Secrecy)**
- [x] **Per-connection session keys (4 slots)**
- [x] **Frame Protocol (magic + version + flags + stream ID + CRC-16)**
- [x] **RGB LED service (timer-driven, no own task)**
- [x] **MVVM display layer (MainViewModel + MainView, dirty-flag diffing)**
- [x] **WifiService (encapsulated WiFi + SNTP, link watchdog)**
- [x] **ArcanaTs time-series DB (HW AES-256-CTR encrypted, CRC32, daily rotation)**
- [x] **AtsStorageService (SD card time series of a synthetic ECG signal, graceful degradation)**
- [x] **IoService (GPIO buttons: upload trigger, cancel, SD format)**
- [x] **RegistrationService (TOFU device provisioning)**
- [x] **HttpUploadService (upload .ats files, progress callback)**
- [x] **Signed A/B OTA firmware update** (host-tested: accept/reject/abort/confirm; reboot + bootloader rollback verified on hardware only)
- [ ] UART transport (frame layer ready)
- [ ] BLE bonding & SMP pairing
- [ ] Runtime statistics dashboard
- [x] Host tests for BLE GATT and WiFi/SNTP (radio behaviour stays hardware-verified only)
- [x] Signed OTA images (application-level signature check; ESP32 Secure Boot itself is not enabled)

---

## Contributing

Contributions are welcome! Please feel free to submit a Pull Request.

1. Fork the repository
2. Create your feature branch (`git checkout -b feature/AmazingFeature`)
3. Commit your changes (`git commit -m 'Add some AmazingFeature'`)
4. Push to the branch (`git push origin feature/AmazingFeature`)
5. Open a Pull Request

---

## License

This project is published under the MIT License (no `LICENSE` file is committed to the repository yet).

---

## Acknowledgments

- Inspired by [Arcana Embedded STM32](https://github.com/jrjohn/arcana-embedded-stm32) architecture
- FreeRTOS by Amazon Web Services
- ESP-IDF by Espressif Systems
- Bluetooth SIG Environmental Sensing Service specification
- nanopb by Petteri Aimonen
- mbedtls by Arm (via ESP-IDF)

---

<p align="center">
  Made with care for embedded systems developers
</p>
