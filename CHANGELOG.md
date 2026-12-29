# Changelog

## [2.0.2](https://github.com/jrjohn/arcana-embedded-esp32/compare/v2.0.1...v2.0.2) (2026-12-29)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.8.4 ([#80](https://github.com/jrjohn/arcana-embedded-esp32/issues/80)) ([a386ed9](https://github.com/jrjohn/arcana-embedded-esp32/commit/a386ed9fc1600b71f55a4ba675781e9e06880ef6))

## [2.0.1](https://github.com/jrjohn/arcana-embedded-esp32/compare/v2.0.0...v2.0.1) (2026-12-28)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.8.1 ([#75](https://github.com/jrjohn/arcana-embedded-esp32/issues/75)) ([0538b47](https://github.com/jrjohn/arcana-embedded-esp32/commit/0538b47909a94794799bcfd92cf8061f1fdb1225))

## [2.0.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.7.1...v2.0.0) (2026-12-26)


### ⚠ BREAKING CHANGES

* **command:** protocol version 2 with separate keys per direction ([#73](https://github.com/jrjohn/arcana-embedded-esp32/issues/73))

### Bug Fixes

* **command:** protocol version 2 with separate keys per direction ([#73](https://github.com/jrjohn/arcana-embedded-esp32/issues/73)) ([50de967](https://github.com/jrjohn/arcana-embedded-esp32/commit/50de9678df32141870c22e1f458684ee080741ea))

## [1.7.1](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.7.0...v1.7.1) (2026-12-25)


### Bug Fixes

* GetData 與 SetNotifyInterval 指令拿不到感測器,間隔下限改為 1000 ms ([#71](https://github.com/jrjohn/arcana-embedded-esp32/issues/71)) ([728d998](https://github.com/jrjohn/arcana-embedded-esp32/commit/728d998c11e07cfc5ba9d638ed73e7b5d7a3c9a1))

## [1.7.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.6.3...v1.7.0) (2026-12-25)


### Features

* BLE GATT 伺服器與 WiFi/SNTP 移除 Experimental,補主機測試並修正 WiFi 重連 ([#69](https://github.com/jrjohn/arcana-embedded-esp32/issues/69)) ([f4d6d21](https://github.com/jrjohn/arcana-embedded-esp32/commit/f4d6d2173d0fd1269efec7bf1e1abbccd57e1fb4))

## [1.6.3](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.6.2...v1.6.3) (2026-12-22)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.7.7 ([#67](https://github.com/jrjohn/arcana-embedded-esp32/issues/67)) ([776c705](https://github.com/jrjohn/arcana-embedded-esp32/commit/776c7054eb8c9f352f06c65b45bc8ba637c78875))

## [1.6.2](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.6.1...v1.6.2) (2026-12-21)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.7.6 ([#65](https://github.com/jrjohn/arcana-embedded-esp32/issues/65)) ([cd60afe](https://github.com/jrjohn/arcana-embedded-esp32/commit/cd60afe8deb2b69d93ac0cd2ca8dddd3a3ed6177))

## [1.6.1](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.6.0...v1.6.1) (2026-12-20)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.7.3 ([#60](https://github.com/jrjohn/arcana-embedded-esp32/issues/60)) ([eb1fc08](https://github.com/jrjohn/arcana-embedded-esp32/commit/eb1fc0845d0316ddc2c20691c57ff56c6c52344d))

## [1.6.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.5.4...v1.6.0) (2026-12-20)


### Features

* **ota:** OTA 轉正 —— 真正的 OtaServiceImpl 在 host 上測下載→驗簽→寫入→切換/中止 ([#61](https://github.com/jrjohn/arcana-embedded-esp32/issues/61)) ([2622542](https://github.com/jrjohn/arcana-embedded-esp32/commit/26225421b87007091933ccde39fa844e63beccf8))

## [1.5.4](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.5.3...v1.5.4) (2026-12-11)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.7.2 ([#57](https://github.com/jrjohn/arcana-embedded-esp32/issues/57)) ([8724d27](https://github.com/jrjohn/arcana-embedded-esp32/commit/8724d2754f5c839de4032ba46d310c02a29ef2a9))

## [1.5.3](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.5.2...v1.5.3) (2026-12-10)


### Bug Fixes

* **ota:** OTA 加上韌體簽章驗證並改走 HTTPS ([#54](https://github.com/jrjohn/arcana-embedded-esp32/issues/54)) ([c4c0f70](https://github.com/jrjohn/arcana-embedded-esp32/commit/c4c0f7033db49c3bbe488450e0e4a17ae2ac235a))

## [1.5.2](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.5.1...v1.5.2) (2026-12-09)


### Bug Fixes

* **deps:** update dependency jrjohn/arcana-arch-qube to v0.7.0 ([#50](https://github.com/jrjohn/arcana-embedded-esp32/issues/50)) ([cb7a7b7](https://github.com/jrjohn/arcana-embedded-esp32/commit/cb7a7b79d97a61c7faf1676e698e637679fd4873))

## [1.5.1](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.5.0...v1.5.1) (2026-12-09)


### Bug Fixes

* **reg:** 驗證伺服器 ECDSA 簽章後才使用 server_pub ([#47](https://github.com/jrjohn/arcana-embedded-esp32/issues/47)) ([85e3f7f](https://github.com/jrjohn/arcana-embedded-esp32/commit/85e3f7f55f5790d5410f28e2c6f4125a3ffc211d))

## [1.5.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.4.0...v1.5.0) (2026-11-25)


### Features

* enforce arch-check locally (Claude Code Stop hook + pre-push) ([#37](https://github.com/jrjohn/arcana-embedded-esp32/issues/37)) ([565d77f](https://github.com/jrjohn/arcana-embedded-esp32/commit/565d77f0d5d09402a74a174e50cd16d1a07a530e))

## [1.4.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.3.0...v1.4.0) (2026-11-24)


### Features

* template hardening — RAM budget, PSRAM placement, task watchdog, safe flashing, arch-qube pin ([#33](https://github.com/jrjohn/arcana-embedded-esp32/issues/33)) ([55ed5c3](https://github.com/jrjohn/arcana-embedded-esp32/commit/55ed5c30330a2cab5bdc38b7c3006ab4a6f7357b))

## [1.3.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.2.4...v1.3.0) (2026-11-23)


### Features

* AI 分層規範 AGENTS.md + 新產品/新服務腳手架 + 本機架構檢查 ([#31](https://github.com/jrjohn/arcana-embedded-esp32/issues/31)) ([3034220](https://github.com/jrjohn/arcana-embedded-esp32/commit/303422049b22ebe399822798b846d9702b85dbd1))

## [1.2.4](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.2.3...v1.2.4) (2026-11-14)


### Bug Fixes

* **ci:** 建置後把工作目錄擁有者改回 Jenkins ([#29](https://github.com/jrjohn/arcana-embedded-esp32/issues/29)) ([0110829](https://github.com/jrjohn/arcana-embedded-esp32/commit/011082984b17929a1a9a962862ce286ac06cd0f9))
* **ci:** 建置後把工作目錄擁有者改回 Jenkins,避免下次 checkout 失敗 ([0110829](https://github.com/jrjohn/arcana-embedded-esp32/commit/011082984b17929a1a9a962862ce286ac06cd0f9))

## [1.2.3](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.2.2...v1.2.3) (2026-11-14)


### Bug Fixes

* **deps:** update espressif/idf docker tag to v6.1.1 ([#27](https://github.com/jrjohn/arcana-embedded-esp32/issues/27)) ([10d20d3](https://github.com/jrjohn/arcana-embedded-esp32/commit/10d20d3edc94936e7cd09c12f3f9e4bbf33f435d))

## [1.2.2](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.2.1...v1.2.2) (2026-09-30)


### Bug Fixes

* ship firmware built on ESP-IDF v6.0.3 (ECDH via mbedtls ecp after ecdh.h removal) ([#24](https://github.com/jrjohn/arcana-embedded-esp32/issues/24)) ([1fdb60f](https://github.com/jrjohn/arcana-embedded-esp32/commit/1fdb60f6aebd2e2b9cef1116436ce6afb3995590))

## [1.2.1](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.2.0...v1.2.1) (2026-06-29)


### Bug Fixes

* **sdfat:** heal "free but referenced" clusters at mount (dual-FAT power-fail) ([#16](https://github.com/jrjohn/arcana-embedded-esp32/issues/16)) ([764f423](https://github.com/jrjohn/arcana-embedded-esp32/commit/764f4237befbcc12a5bc507ef598b7caf3c93bf4))

## [1.2.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.1.0...v1.2.0) (2026-06-24)


### Features

* **storage:** FAT32 → power-fail-safe dual-FAT exFAT (+ AES-256-CCM commands, TLS transport, ECG/upload fixes) ([#11](https://github.com/jrjohn/arcana-embedded-esp32/issues/11)) ([6059b45](https://github.com/jrjohn/arcana-embedded-esp32/commit/6059b45a3b36456d8b57cc5cc9f2b1c2a7b7529e))

## [1.1.0](https://github.com/jrjohn/arcana-embedded-esp32/compare/v1.0.0...v1.1.0) (2026-06-11)


### Features

* **board:** ALIENTEK DNESP32S3 (ESP32-S3) dual-board support ([#10](https://github.com/jrjohn/arcana-embedded-esp32/issues/10)) ([c54fadd](https://github.com/jrjohn/arcana-embedded-esp32/commit/c54fadd3da19453e4d73a93265580ff35c4a0903))


### Bug Fixes

* **ci:** derive jenkins_home host path from container mounts ([#8](https://github.com/jrjohn/arcana-embedded-esp32/issues/8)) ([d1c2c12](https://github.com/jrjohn/arcana-embedded-esp32/commit/d1c2c12429f059c24a2c221d3d9631828540e842))
