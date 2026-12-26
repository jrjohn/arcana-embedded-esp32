# Per-target board directory: exactly one BoardConfig.hpp + Board.cpp
if(CONFIG_IDF_TARGET_ESP32S3)
    set(BOARD_DIR "esp32s3")
    set(BOARD_SRCS "esp32s3/Board.cpp" "esp32s3/Xl9555.cpp")
    list(APPEND BOARD_SRCS "esp32s3/St7789Lcd.cpp" "esp32s3/TsensSensor.cpp")  # demo
else()
    set(BOARD_DIR "esp32")
    set(BOARD_SRCS "esp32/Board.cpp")
endif()

idf_component_register(
    SRCS
        # Entry + DI
        "App.cpp"
        ${BOARD_SRCS}
        "share/AppContainer.cpp"

        # service/impl/
        "share/service/impl/AtsStorageServiceImpl.cpp"  # demo
        "share/service/impl/CommandBridgeServiceImpl.cpp"  # demo
        "share/service/impl/CommandServiceImpl.cpp"  # demo
        "share/service/impl/DiagnosticServiceImpl.cpp"
        "share/service/impl/DriverServiceImpl.cpp"
        "share/service/impl/FreezeGuardServiceImpl.cpp"
        "share/service/impl/HttpUploadServiceImpl.cpp"  # demo
        "share/service/impl/IoServiceImpl.cpp"  # demo
        "share/service/impl/LcdServiceImpl.cpp"  # demo
        "share/service/impl/LedServiceImpl.cpp"  # demo
        "share/service/impl/OtaServiceImpl.cpp"
        "share/service/impl/RegistrationServiceImpl.cpp"  # demo
        "share/service/impl/SdBenchmarkServiceImpl.cpp"  # demo
        "share/service/impl/SensorServiceImpl.cpp"  # demo
        "share/service/impl/TimerServiceImpl.cpp"

        # demo:begin
        # transport/ble/
        "share/transport/ble/BleService.cpp"
        "share/transport/ble/BleGap.cpp"
        "share/transport/ble/BleGattServer.cpp"
        "share/transport/ble/BleGattClient.cpp"
        "share/transport/ble/impl/BleTransportServiceImpl.cpp"

        # demo:end
        # transport/mqtt/
        "share/transport/mqtt/impl/MqttTransportServiceImpl.cpp"

        # transport/wifi/
        "share/transport/wifi/impl/WifiServiceImpl.cpp"

        # db/arcanats/
        "share/db/arcanats/ats/ArcanaTsDb.cpp"
        "share/db/arcanats/port/ExFatFilePort.cpp"   # SdFat exFAT port (active) — replaces FatFsFilePort/FAT32
        "share/db/arcanats/port/VfsFilePort.cpp"     # kept for host tests/fallback
        "share/db/arcanats/port/FatFsFilePort.cpp"   # legacy raw-FatFs port (no longer wired; kept for reference)

        # demo:begin
        # command/
        "share/command/CommandFactory.cpp"
        "share/command/CommandDispatcher.cpp"
        "share/command/codec/CommandCodec.cpp"
        "share/command/codec/arcana_cmd.pb.c"
        "share/command/security/CryptoEngine.cpp"
        "share/command/security/KeyExchangeManager.cpp"
        "share/command/security/HandshakeCipher.cpp"

        # demo:end
        # driver/
        "share/driver/Ssd1306.cpp"  # demo
        "share/driver/RgbLed.cpp"  # demo
        "share/driver/DhtSensor.cpp"  # demo

        # core/
        "share/core/event/ObservableSensor.cpp"
        "share/core/log/log_dummy.c"

    INCLUDE_DIRS
        "."
        "${BOARD_DIR}"
        "share"
        "share/service"
        "share/service/impl"
        "share/transport/ble"  # demo
        "share/transport/ble/impl"  # demo
        "share/transport/mqtt"
        "share/transport/mqtt/impl"
        "share/transport/wifi"
        "share/transport/wifi/impl"
        "share/db/arcanats"
        "share/db/arcanats/ats"
        "share/db/arcanats/security"
        "share/db/arcanats/port"
        "share/command"  # demo
        "share/command/commands"  # demo
        "share/command/codec"  # demo
        "share/command/security"  # demo
        "share/view"  # demo
        "share/view/main"  # demo
        "share/driver"
        "share/core"
        "share/core/event"
        "share/core/log"
        "share/core/memory"
        "share/core/model"

    PRIV_REQUIRES
        # framework
        nvs_flash
        esp_netif
        esp_timer
        esp_event
        esp_hw_support
        spi_flash
        freertos
        driver
        esp_driver_i2c
        esp_driver_spi
        esp_driver_tsens
        esp_driver_rmt
        esp_driver_gpio
        log
        # storage / FS
        fatfs
        sdmmc
        esp_driver_sdspi   # sdspi_host_* (manual SD-over-SPI card init for SdFat)
        SdFat              # vendored greiman/SdFat — exFAT filesystem (components/SdFat)
        # network / IPC
        bt
        esp_wifi
        esp_http_client
        esp-tls
        # OTA
        app_update
        # crypto
        mbedtls
)

target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)

# The Kconfig default PSK is public. Devices use it until they are registered.
if(CONFIG_CMD_ENCRYPTION_PSK STREQUAL
        "00112233445566778899AABBCCDDEEFF00112233445566778899AABBCCDDEEFF")
    message(WARNING "CONFIG_CMD_ENCRYPTION_PSK is the public placeholder from Kconfig. "
                    "Set your own 64 hex digits in sdkconfig.credentials before you ship this firmware.")
endif()

# protocol_examples_common include path (was in WifiService component)
target_include_directories(${COMPONENT_LIB} PRIVATE
    ${IDF_PATH}/examples/common_components/protocol_examples_common/include
)
