# ESP-IDF 组件集合

本仓库是面向 ESP-IDF 的多组件仓库，不是可直接在仓库根目录执行 `idf.py build` 的独立应用。组件按功能拆分，可由应用从本仓库单独引入，也可在本地开发时放入应用的组件搜索路径。仓库当前按 ESP-IDF 6.1 环境维护。

## 组件索引

| 组件 | 用途 | 组件内依赖 |
|---|---|---|
| [io_adc](components/io_adc/README.md) | ADC1 单次采样与电压换算 | — |
| [io_http_client](components/io_http_client/README.md) | HTTP 请求、响应体读取与可选 JSON 解析 | ESP-IDF HTTP client、cJSON |
| [io_http_server](components/io_http_server/README.md) | HTTP 服务、URI 注册、请求体读取与可选强制门户 | ESP-IDF HTTP server、cJSON、esp-captive-portal |
| [io_key](components/io_key/README.md) | GPIO、ADC、触摸按键监听与采样阈值校准 | io_adc、io_sample |
| [io_led](components/io_led/README.md) | LED 状态、渐变及自定义时序 | io_pwm |
| [io_list](components/io_list/README.md) | 通用双向链表 | — |
| [io_mqtt](components/io_mqtt/README.md) | MQTT 连接、发布、订阅和事件回调 | ESP-IDF MQTT、io_list |
| [io_nvs](components/io_nvs/README.md) | NVS 命名空间 blob 读写 | ESP-IDF nvs_flash |
| [io_pwm](components/io_pwm/README.md) | LEDC PWM 输出 | ESP-IDF LEDC |
| [io_sample](components/io_sample/README.md) | 多路采样、去极值平均 | ESP-IDF FreeRTOS |
| [io_sd_card](components/io_sd_card/README.md) | SDSPI/SDMMC、FATFS、双卡槽监听及扩展服务 | ESP-IDF FATFS/SD/TinyUSB、io_http_server |
| [io_spi_master](components/io_spi_master/README.md) | SPI 主机、设备及 DMA/轮询传输 | ESP-IDF SPI/GPIO |
| [io_time](components/io_time/README.md) | SNTP 时间同步及时区设置 | ESP-IDF esp_netif |
| [io_uart](components/io_uart/README.md) | UART 事件接收、数据帧回调与发送 | ESP-IDF UART |
| [io_wifi](components/io_wifi/README.md) | STA/AP、扫描、重连及网页配网 | ESP-IDF Wi-Fi、io_nvs、io_list、io_http_server |
| [mlv_obj](components/mlv_obj/README.md) | LVGL 9 控件与布局辅助封装 | LVGL、esp_lvgl_adapter |

组件功能、公共头文件、用法、移植点及注意事项以对应组件 README 和 `include/` 目录下的头文件为准。`idf_component.yml` 与 `CMakeLists.txt` 分别定义组件管理器依赖和构建依赖；新增依赖时应同时检查这两处。

## 引入组件

### 通过 ESP-IDF Component Manager

在应用的 `main/idf_component.yml` 或应用级 manifest 中声明所需组件。该仓库为多组件 monorepo，需使用组件子目录 `path`：

```yaml
dependencies:
  io_adc:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_adc
```

将 `io_adc` 和路径替换为实际需要的组件。若组件声明依赖其他仓库组件，Component Manager 会按其 manifest 一并解析。项目应锁定已验证的仓库分支或提交；仓库 manifest 当前部分依赖使用 SSH URL，CI/开发机需配置相应 Git 访问权限，或在本地组件开发时使用应用的本地组件搜索路径。

### 本地组件开发

将组件目录加入应用的 `EXTRA_COMPONENT_DIRS` 或 ESP-IDF 支持的组件搜索路径，并确认应用的 SDK 配置已启用组件使用到的外设和文件系统选项。不要把此仓库根目录当作 ESP-IDF 应用根目录；实际构建应在包含 `CMakeLists.txt`、`sdkconfig` 和 `main/` 的应用工程中运行。

## 版本与移植说明

- 组件 manifest 中声明的最低 ESP-IDF 版本并不等同于仓库所有组件都已在该版本验证；本仓库当前开发目标为 ESP-IDF 6.1。
- `io_sd_card` 的 SDSPI USB MSC 路径要求 ESP-IDF 6.0.4 或更新版本；其他模式和选项见组件说明。
- 外设类组件需按目标芯片检查 SoC 能力、引脚复用、电压、电源及 DMA 可访问内存。不要直接照搬 README 示例中的 GPIO。
- 更换芯片或板卡时，逐项检查默认引脚、通道映射、总线资源、分区表和 Kconfig，不应将示例配置当作通用板级配置。
- 初始化函数返回错误时应显式处理；对于创建任务、句柄、缓冲区或文件系统的组件，应在不再使用时调用对应的 stop/deinit/close/unmount 接口。

## 通用集成流程

1. 在目标应用中加入组件及其依赖。
2. 根据目标芯片调整 GPIO、外设端口、时钟、分区和 `sdkconfig`。
3. 按组件 README 的初始化顺序配置组件；网络类组件应先建立网络，再进行需要联网的请求或校时。
4. 检查返回值及回调执行上下文，避免在任务/中断回调里执行不适合的阻塞操作。
5. 在应用构建目录运行 `idf.py build`，并在真实硬件上验证外设、电源和文件系统行为。
