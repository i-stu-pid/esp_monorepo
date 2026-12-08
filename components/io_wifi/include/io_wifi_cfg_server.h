/** @file io_wifi_cfg_server.h @brief Wi-Fi 网页配网服务器配置及启停接口。 */
#ifndef _WIFI_CONFIG_SERVER_APP_H_
#define _WIFI_CONFIG_SERVER_APP_H_

//------------------------------------说明------------------------------------
// http 联网交互服务器
// wifi 切换到 AP 模式后, 用户连接 esp32 热点并访问 http 服务器获取/配置 wifi 参数。
// 网页 ip 地址通过 io_wifi_ap.c -> io_wifi_get_ap_ip() 获取。
//
// 使用方法:
//   1. 调用 io_wifi_cfg_server_start() 启动服务器 (内部先扫描附近 wifi, 再切换 AP 模式)。
//   2. 用户访问网页提交配置后, 服务器自动关闭并恢复 STA 模式重启 wifi。
//   3. 主动关闭调用 io_wifi_cfg_server_stop()。
//
// 注意事项:
// - 需要在 sdkconfig 中启用 http 服务器功能。
// - 需要在 CMakeLists.txt 中添加 EMBED_FILES "wifi_cfg.html" 将网页嵌入固件。

//------------------------------------引用------------------------------------
#include <stdbool.h>
#include "esp_err.h"
#include "esp_http_server.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
typedef struct
{
    httpd_config_t httpd;      // 服务器配置
    uint8_t run_ap_mode;       // 运行在ap模式
    uint8_t captive_portal_en; // 开启强制门户
    uint8_t is_cfg;            // 配置情况 (内部使用)
    uint8_t reserved;          // 保留
} io_wifi_cfg_svr_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
#define IO_WIFI_CFG_SERVER_DEFAULT_CONFIG() {                 \
    .is_cfg = true,                                           \
    .run_ap_mode = true,                                      \
    .captive_portal_en = true,                                \
    .httpd = {                                                \
        .task_priority = tskIDLE_PRIORITY + 5,                \
        .stack_size = 8196,                                   \
        .core_id = tskNO_AFFINITY,                            \
        .task_caps = (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), \
        .max_req_hdr_len = CONFIG_HTTPD_MAX_REQ_HDR_LEN,      \
        .max_uri_len = CONFIG_HTTPD_MAX_URI_LEN,              \
        .server_port = 80,                                    \
        .ctrl_port = 32768,                                   \
        .max_open_sockets = 7,                                \
        .max_uri_handlers = 8,                                \
        .max_resp_headers = 8,                                \
        .backlog_conn = 5,                                    \
        .recv_wait_timeout = 5,                               \
        .send_wait_timeout = 5,                               \
    },                                                        \
}

// 配置
// cfg: [in] 配置 (=NULL, 默认参数)
extern void io_wifi_cfg_server_config(io_wifi_cfg_svr_cfg_t *cfg);

// 启动 http 服务器 (扫描 wifi -> 切 AP 模式 -> 启动服务器)
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_cfg_server_start(void);

// 关闭 http 服务器 (并恢复 STA 模式)
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_cfg_server_stop(void);

// 是否运行中
// return: =true, 运行中
extern bool io_wifi_cfg_server_is_running(void);

// 获取配置参数
extern const io_wifi_cfg_svr_cfg_t *io_wifi_cfg_server_get_cfg(void);

#endif //_WIFI_CONFIG_SERVER_APP_H_
