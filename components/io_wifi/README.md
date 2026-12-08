# io_wifi

## 功能
esp32 wifi 驱动，可独立导入
sta 模式连接路由器（多组配置轮询 + 自动重连）
ap 模式创建热点（支持 ap+sta 桥接）
内置配网网页服务器（扫描 wifi + 切 AP + 网页配置）

## 如何使用
```c
#include "io_wifi.h"
#include <string.h>

// 1. 默认配置 (可覆盖)
io_wifi_cfg_t cfg = IO_WIFI_CFG_DEFAULT();
cfg.sta_group_max = 2;
strlcpy(cfg.ap_ssid, "my_ap", sizeof(cfg.ap_ssid));
strlcpy(cfg.ap_pswd, "12345678", sizeof(cfg.ap_pswd));

// 2. 初始化
io_wifi_init(&cfg);

// 3. 设置路由器信息 (可多组, 之后 io_wifi_save_to_flash 持久化)
io_wifi_info_t info = { .ssid = "my_router", .pswd = "12345678" };
io_wifi_sta_update_info(0, &info);
io_wifi_save_to_flash();

// 4. 启动 sta
io_wifi_start(WIFI_MODE_STA);

// 5. 配置服务器
io_wifi_cfg_svr_cfg_t svr_cfg = IO_WIFI_CFG_SERVER_DEFAULT_CONFIG();
svr_cfg.httpd.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
io_wifi_cfg_server_config(&svr_cfg);

// 6. 启动配置服务器
io_wifi_cfg_server_start();
```

## 配置项 (io_wifi_cfg_t)
| 字段 | 说明 | 默认 |
|---|---|---|
| sta_group_max | 最多保存多少组路由器配置 | 5 |
| sta_retry_max | 同组可恢复错误最大重试次数 | 3 |
| sta_reconn_wait_ms | 断网后重连同组间隔 | 300 |
| sta_cycle_wait_ms | 切换下一组间隔 | 1000 |
| sta_all_fail_wait_ms | 所有配置失败后等待 | 60000 |
| ap_dev_max | 热点最多连入设备数 | 4 |
| ap_ip | 热点 IP | 192.168.4.1 |
| ap_ssid | 热点名称 | esp32 |
| ap_pswd | 热点密码 | 空 |

## 架构
按功能拆分为多个文件：
- `io_wifi.c` — 初始化/启动/关闭/模式/事件分发/回调管理/flash 存取
- `io_wifi_sta.c` — station 连接/重连/断连/状态/配置
- `io_wifi_ap.c` — softap 热点/dhcps/桥接
- `io_wifi_scan.c` — wifi 扫描
- `io_wifi_priv.h` — 内部共享头 (不对外暴露)

## 注意事项
- 需先调用 `io_wifi_init` 初始化底层。
- 路由器信息通过 `io_wifi_sta_update_info` 设置，可持久化到 flash（`io_nvs`）。
- 更新 STA 信息和优先索引只修改运行内存；批量变更后调用 `io_wifi_save_to_flash()` 持久化。未保存的变更在掉电后会丢失。
- `io_wifi_start(WIFI_MODE_STA)` 会启动并等待一次连接流程；运行期间仍需用事件回调或 `io_wifi_sta_is_connected()` 监控后续断连和重连。
- `io_wifi_scan()` 会主动断开现有 STA 连接；配网服务启动也会执行扫描和 AP/STA 模式切换，应安排在允许断网的阶段。
- AP 配置使用本组件运行时配置；生产设备应设置独立 SSID/强密码，并评估是否应启用网页配网和强制门户。

## 配网网页服务器 (wifi_cfg_server)

配网网页服务器已集成到本组件：

- 开启后通过 `io_wifi_cfg_server_start()` / `io_wifi_cfg_server_stop()` / `io_wifi_cfg_server_is_running()` 使用。

## 依赖
- ESP-IDF `esp_wifi` / `esp_netif` / `esp_event`
- `io_nvs`（配置持久化）、`io_list`（回调链表）
- 开启配网服务器时额外依赖 `io_http_server`、`json`

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_wifi:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_wifi
```

## 移植与板级配置

- STA 配置组数限制为 1..6；根据产品存储需求设置 `sta_group_max` 并检查网络重试/切换间隔。
- 默认热点地址、SSID 和密码仅供开发使用。移植时检查 AP 地址是否与现场网络冲突，并为开放配网功能设置安全策略。
- 组件使用 ESP-IDF `esp_wifi`、`esp_netif` 和 `esp_event`，更换芯片/IDF 时需确认其 Wi-Fi 能力和事件接口。
- 配网服务器嵌入 `io_wifi_cfg.html`，组件构建已通过 `EMBED_FILES` 纳入；本地修改页面后应重新构建固件。
