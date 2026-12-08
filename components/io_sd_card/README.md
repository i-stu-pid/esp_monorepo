# io_sd_card

## 功能

ESP-IDF SD 卡封装，支持 SDSPI、SDMMC 1-bit/4-bit、FATFS 挂载、双卡槽插拔监听和可选 USB MSC/网页文件服务器。组件按单例方式管理当前卡：两个槽位共用一组 SD 总线，同一时刻只允许一张卡被访问。

- 卡槽 SD/TF 可分别配置 CD/WP 检测引脚；两卡同时插入时进入冲突状态，暂停挂载和访问，直到恢复单卡。
- 配置由 `io_sd_card_cfg_t` 提供，公共 API 无卡句柄；文件系统挂载点通过 `io_sd_card_get_mount_point()` 获取。
- 挂载后使用标准 POSIX 文件 API（`fopen`、`fread`、`fwrite`、`stat` 等）。
- 可监听插拔/挂载事件；USB MSC 会将卡所有权交给 USB 主机；网页文件服务器提供浏览和文件操作。

## 如何使用

```c
#include "io_sd_card.h"
#include <stdio.h>

io_sd_card_cfg_t cfg = IO_SD_CARD_SDMMC_1_BIT_CFG_DEFAULT();
snprintf(cfg.mount_point, sizeof(cfg.mount_point), "%s", "/sdcard");
// 按实际板级连线检查 cfg.slot.sdmmc 的 CLK/CMD/D0 及可选 CD/WP 引脚

ESP_ERROR_CHECK(io_sd_card_init(&cfg));
ESP_ERROR_CHECK(io_sd_card_mount()); // 手动挂载；需确认卡已插入且无双卡冲突

char path[64];
snprintf(path, sizeof(path), "%s/%s", io_sd_card_get_mount_point(), "data.bin");
FILE *f = fopen(path, "rb");
// 执行 POSIX 文件操作并检查返回值
if (f) fclose(f);

// 退出前关闭所有文件句柄
ESP_ERROR_CHECK(io_sd_card_unmount());
ESP_ERROR_CHECK(io_sd_card_deinit());
```

`io_sd_card_init()` 只初始化总线和内部状态，不会自动启动监听或挂载。需要自动响应插拔时调用 `io_sd_card_listen_start()`，通过 `io_sd_card_listen_register()` 处理挂载/卸载事件；`io_sd_card_listen_stop()` 会让监听任务暂停等待，并非销毁任务。若应用自行管理生命周期，可按示例手动挂载/卸载。

## 双卡、所有权与扩展功能

- `cfg.use_type` 选择当前使用 SD 槽、TF 槽或双槽；两个槽共享总线，不能并行挂载两张卡。
- 配置 CD 时按低电平表示插入；未配置时该槽检测函数按“始终有卡”处理。双槽场景应为两个槽配置有效的 CD 输入，避免无法判定冲突。
- `io_sd_card_listen_register()` 可注册插入、移除、挂载、卸载、失败和多卡冲突事件。
- 文件服务器先通过 `io_sd_card_file_server_config()` 设置配置，再在卡挂载后调用 `io_sd_card_file_server_start()`；卡卸载或切换前应停止文件服务器。
- USB MSC 通过 `sd_card_usb_msc_start()`/`sd_card_usb_msc_stop()` 切换卡的持有者。MSC 运行期间不能由应用、FATFS 或文件服务器同时读写该卡。停止 MSC 后监听任务会把卡重新交给应用并尝试挂载 FATFS。
- `io_sd_card_acquire_card()` / `io_sd_card_release_card()` 是供外部持有者使用的低层接口，应用应优先使用专用 MSC 封装，并严格配对 acquire/release。

## 注意事项

- **exFAT** 需修改 IDF 框架：`components/fatfs/src/ffconf.h` 中 `FF_FS_EXFAT=1`。⚠️ 升级/重装 ESP-IDF 后需重新修改；exFAT 为微软专利格式，商用需自行确认授权。
- exFAT 依赖长文件名：`CONFIG_FATFS_LFN_HEAP=y`。
- 中文文件名：`CONFIG_FATFS_CODEPAGE_936=y`（GBK）。
- SPI 模式 + exFAT 可能触发 `ESP_ERR_INVALID_RESPONSE`，解决：`ffconf.h` 中 `FF_USE_TRIM=0`。
- `format_if_mount_failed` 默认关闭，避免挂载失败时意外格式化用户数据。除非应用明确接受数据丢失风险，不要开启自动格式化。
- 卸载或切换持有者前关闭所有文件句柄；不要在拔卡、冲突或 MSC 所有权期间继续使用此前打开的文件。
- 默认配置中的引脚是示例值，不保证适合目标板；先核对 SDMMC/SDSPI 引脚复用、电压、电源、上拉和 SPI host 冲突。
- `io_sd_card_listen_stop()` 让监听任务暂停等待，并非销毁任务；正常生命周期结束时仍需调用 `io_sd_card_deinit()`。

## 依赖

- ESP-IDF `fatfs`、`sdmmc`、SDMMC/SDSPI 驱动和 `esp_tinyusb`。
- `io_http_server`、cJSON 用于文件服务器相关功能。
- `CONFIG_IO_SD_CARD_MAX_FILES` 控制 FATFS 可同时打开文件数；`CONFIG_SD_CARD_FILE_SERVER_UPLOAD_CHUNK` 和 `CONFIG_SD_CARD_FILE_SERVER_MAX_PATH_LEN` 配置文件服务器缓冲和路径限制。
- USB MSC 编译需启用 TinyUSB MSC 配置；SDSPI 转 USB MSC 使用 blockdev 路径要求 ESP-IDF >= 6.0.4。

## 移植

- 从默认宏复制 `io_sd_card_cfg_t` 配置并按目标板设置总线引脚、SPI host、卡槽类型、CD/WP、挂载路径及 FATFS 参数；默认宏内的 GPIO 仅为模板。
- SDMMC 4-bit 需连接 CLK/CMD/D0-D3；布线/引脚资源不满足时使用 1-bit 或 SDSPI。
- 为不同 ESP-IDF/芯片移植时检查驱动头文件、SDMMC slot 配置、TinyUSB MSC 和 blockdev 支持；不要假定所有 IDF 版本都支持 SDSPI MSC。
