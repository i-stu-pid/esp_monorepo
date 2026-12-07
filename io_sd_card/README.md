# io_sd_card

## 功能

ESP32 SD 卡驱动，支持 SDSPI 与 SDMMC（1 位 / 4 位）两种通信模式，挂载 FAT 文件系统，为上层（文件服务器等）提供 POSIX 文件操作接口。

- 支持 FAT12 / FAT16 / FAT32 / exFAT（exFAT 需修改 IDF 框架，见注意事项）
- 通过传入配置 `io_sd_card_cfg_t` 指定通信模式 / 总线 / 引脚 / 挂载点，不依赖 Kconfig 做编译期分支，支持同时绑定多张卡
- 提供卡检测（CD）与写保护（WP）检测

## 如何使用

```c
io_sd_card_handle_t handle = NULL;
io_sd_card_cfg_t cfg = IO_SD_CARD_SDMMC_1_BIT_CFG_DEFAULT("/sdcard");

io_sd_card_init(&cfg, &handle);   // 初始化总线 + 创建控制句柄
io_sd_card_mount(handle);         // 挂载 FAT 文件系统
// ... 使用 POSIX 文件接口 (fopen/fread/fwrite) 访问 /sdcard ...
io_sd_card_unmount(handle);       // 卸载
io_sd_card_deinit(handle);        // 释放句柄

// 配置文件服务器
sd_card_file_server_config_t svr_cfg = IO_SD_CARD_FILE_SERVER_CFG_DEFAULT();
svr_cfg.httpd.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
io_sd_card_file_server_config(&svr_cfg);

// 启动文件服务器
io_sd_card_file_server_start()
```

## 注意事项

- **exFAT** 需修改 IDF 框架：`components/fatfs/src/ffconf.h` 中 `FF_FS_EXFAT=1`。⚠️ 升级/重装 ESP-IDF 后需重新修改；exFAT 为微软专利格式，商用需自行确认授权。
- exFAT 依赖长文件名：`CONFIG_FATFS_LFN_HEAP=y`。
- 中文文件名：`CONFIG_FATFS_CODEPAGE_936=y`（GBK）。
- SPI 模式 + exFAT 可能触发 `ESP_ERR_INVALID_RESPONSE`，解决：`ffconf.h` 中 `FF_USE_TRIM=0`。
- 卡检测（CD）约定低电平有效（有卡 = 低电平）；未配置 CD 时 `io_sd_card_is_inserted` 恒返回 true。
- 卸载后才能切换/释放；重复挂载会返回 ESP_OK 并告警。

## 文件服务器 (file_server)

集成文件服务器：

- 开启后通过 `io_sd_card_file_server_start()` / `io_sd_card_file_server_stop()` / `sd_card_file_server_is_running()` 使用。

## 依赖

- 组件：`sys_base`、`io_mqtt`；开启文件服务器时额外依赖 `io_http_server`、`io_wifi`
- ESP-IDF：`esp_vfs_fat`、`sdmmc_cmd`、`driver/sdmmc_host`、`driver/sdspi_host`、`fatfs`、`esp_tinyusb`
- Kconfig：`CONFIG_IO_SD_CARD_MAX_FILES`；开启文件服务器时 `CONFIG_FILE_SERVER_*`

## 移植

换板 / 换芯片时需在板级头文件（`components/common/sys_base/include/board_xxx.h`）定义：

- `SD_PIN_CLK` / `SD_PIN_CMD` / `SD_PIN_DAT0`~`SD_PIN_DAT3`：SDMMC 引脚
- `SD_SPI_HOST_ID`：SDSPI 模式下使用的 SPI 主机
- 可选：`SD_PIN_CD` / `SD_PIN_WP`：卡检测 / 写保护引脚

4 位 SDMMC 依赖 DAT1~DAT3 引脚；若板子走线不稳（如 strapping 引脚被占用），改用 1 位模式。
