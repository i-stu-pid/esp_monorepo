/** @file io_sd_card_file_server.h @brief SD 卡网页文件服务器配置与生命周期接口。 */
#ifndef _IO_SD_CARD_FILE_SERVER_H_
#define _IO_SD_CARD_FILE_SERVER_H_

//------------------------------------说明------------------------------------
// sd卡文件服务器
// 提供网页端文件管理: 列出/上传/下载/删除/重命名/新建文件夹/移动
// 服务器地址: 连接热点后 http://192.168.4.1/ 或连接路由后 http://<设备ip>/
//
// 使用方法:
//   1. sd 卡已挂载 (io_sd_card_mount, 由监听任务自动完成)。
//   2. io_sd_card_file_server_start() 启动服务器 (不再接收句柄, 内部通过 io_sd_card 无参 API 访问挂载点)。
//   3. io_sd_card_file_server_stop() 关闭。
//
// 注意事项:
// - 所有客户端路径均解析到 sd 卡挂载点之下, 内部已拒绝 ".." 路径穿越。
// - 写操作 (upload/delete/rename/mkdir/move) 在检测到 TF 卡写保护时返回 403 + 中文提示。
// - 卡切换后需由调用方 (ui_io_sd_card_net) 先 stop 再 start 重启服务器。

//------------------------------------引用------------------------------------
#include <stdbool.h>
#include "esp_err.h"
#include "io_http_server.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    httpd_config_t httpd;      // 服务器配置
    uint8_t captive_portal_en; // 开启强制门户
    uint8_t is_cfg;            // 配置情况 (内部使用)
    uint8_t reserved[2];       // 保留
} io_sd_card_file_svr_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
#define IO_SD_CARD_FILE_SERVER_CFG_DEFAULT() {                \
    .is_cfg = true,                                           \
    .captive_portal_en = false,                               \
    .httpd = {                                                \
        .task_priority = tskIDLE_PRIORITY + 5,                \
        .stack_size = 8196,                                   \
        .core_id = tskNO_AFFINITY,                            \
        .task_caps = (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), \
        .max_req_hdr_len = CONFIG_HTTPD_MAX_REQ_HDR_LEN,      \
        .max_uri_len = CONFIG_HTTPD_MAX_URI_LEN,              \
        .server_port = 8080,                                  \
        .ctrl_port = 32769,                                   \
        .max_open_sockets = 7,                                \
        .max_uri_handlers = 8,                                \
        .max_resp_headers = 16,                               \
        .backlog_conn = 5,                                    \
        .recv_wait_timeout = 20,                              \
        .send_wait_timeout = 20,                              \
        .lru_purge_enable = true,                             \
    },                                                        \
}

// 配置
// cfg: [in] 配置 (=NULL, 默认参数)
extern void io_sd_card_file_server_config(io_sd_card_file_svr_cfg_t *cfg);

// 启动文件服务器
// return: =ESP_OK, 执行成功; =ESP_ERR_INVALID_STATE, sd 卡未挂载
extern esp_err_t io_sd_card_file_server_start(void);

// 关闭文件服务器
// return: =ESP_OK, 执行成功
extern esp_err_t io_sd_card_file_server_stop(void);

// 是否运行中
// return: =true, 运行中
extern bool sd_card_file_server_is_running(void);

// 获取配置参数
extern const io_sd_card_file_svr_cfg_t *io_sd_card_file_server_get_cfg(void);

#endif //_IO_SD_CARD_FILE_SERVER_H_
