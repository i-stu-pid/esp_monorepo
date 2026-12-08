/** @file io_wifi.h @brief Wi-Fi STA/AP 配置、扫描、连接状态及回调接口。 */
#ifndef _IO_WIFI_H_
#define _IO_WIFI_H_

//------------------------------------说明------------------------------------
// esp32 wifi 驱动 (可独立导入组件)
// sta模式 连接路由器 (多组配置轮询 + 自动重连)
// ap模式 创建自身热点 (支持 ap+sta 桥接)
// 通过 io_wifi_cfg_t 配置 wifi 参数 (不再使用 Kconfig)
//
// 使用方法:
//   1. io_wifi_cfg_t cfg = IO_WIFI_CFG_DEFAULT();  // 默认配置
//   2. io_wifi_init(&cfg);                          // 初始化 (仅配置, 未启动)
//   3. io_wifi_add_event_cb(event, cb, ...);        // (可选) 添加事件回调
//   4. io_wifi_start(WIFI_MODE_STA);                // 启动 (sta/ap/apsta)
//
// 注意事项:
// - 需先调用 io_wifi_init 初始化底层 (esp_netif/esp_event/wifi)
// - 路由器信息通过 io_wifi_sta_update_info() 设置, 可持久化到 flash (见 io_nvs)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_wifi.h"

//------------------------------------枚举------------------------------------
// 用户可注册回调事件
typedef enum
{
    IO_WIFI_STA_CB_CONNECTED = 0, // 连接成功 (回调参数: 无)
    IO_WIFI_STA_CB_DISCONNECTED,  // 断连 (回调参数: 断连原因)
    IO_WIFI_AP_CB_DEV_ENTER,      // 设备接入 (回调参数: 当前设备数)
    IO_WIFI_AP_CB_DEV_LEAVE,      // 设备断开 (回调参数: 当前设备数)
    IO_WIFI_CB_MODE_SWITCH,       // 模式切换 (回调参数: 切换到的模式)
    IO_WIFI_CB_TOTAL
} io_wifi_cb_e;

// 固定配置
typedef enum
{
    IO_WIFI_STA_STATUS_INFO_LEN = 32, // 状态信息长度
    IO_WIFI_SSID_MAX_LEN = 32,        // wifi名称最大长度 (固定)
    IO_WIFI_PSWD_MAX_LEN = 64,        // wifi密码最大长度 (固定)
    IO_WIFI_IP_ADDR_STR_LEN = 16,     // ip地址字串长度
    IO_WIFI_STA_CONNECTED_PASS = 0,   // 连接成功状态 (固定), 其余参考 wifi_err_reason_t
} io_wifi_fixed_cfg_e;

//------------------------------------结构体------------------------------------
// 路由器/热点信息
typedef struct
{
    char ssid[IO_WIFI_SSID_MAX_LEN]; // 名称
    char pswd[IO_WIFI_PSWD_MAX_LEN]; // 密码
} io_wifi_info_t;

// 配置 (运行时, 替代原 Kconfig)
typedef struct
{
    // sta
    uint8_t sta_group_max;         // 最多保存多少组路由器配置 (1..6)
    uint8_t sta_retry_max;         // 同一组配置可恢复错误的最大重试次数
    uint16_t sta_reconn_wait_ms;   // 断网后重连同一组的间隔时间
    uint16_t sta_cycle_wait_ms;    // 切换下一组配置的间隔时间
    uint32_t sta_all_fail_wait_ms; // 所有配置均失败后的等待时间
    // ap
    uint8_t ap_dev_max;                  // 热点最多连入设备数
    char ap_ip[IO_WIFI_IP_ADDR_STR_LEN]; // 热点 IP (如 "192.168.4.1")
    char ap_ssid[IO_WIFI_SSID_MAX_LEN];  // 热点名称 (空则无自定义)
    char ap_pswd[IO_WIFI_PSWD_MAX_LEN];  // 热点密码
} io_wifi_cfg_t;

// 默认配置
#define IO_WIFI_CFG_DEFAULT()          \
    {                                  \
        .sta_group_max = 5,            \
        .sta_retry_max = 3,            \
        .sta_reconn_wait_ms = 300,     \
        .sta_cycle_wait_ms = 1000,     \
        .sta_all_fail_wait_ms = 60000, \
        .ap_dev_max = 4,               \
        .ap_ip = "192.168.4.1",        \
        .ap_ssid = "esp32",            \
        .ap_pswd = "",                 \
    }

// 回传参数 (4字节对齐)
typedef struct
{
    uint8_t event; // 事件 (io_wifi_cb_e)
    union
    {
        uint8_t reason;  // 断连原因
        uint8_t dev_cnt; // 接入设备数
        uint8_t mode;    // 模式
        uint8_t data;
    } args;              // 参数
    uint8_t reserved[2]; // 保留
} io_wifi_cb_edata_t;

// 回调函数
// cb: [in] 事件参数 (io_wifi_cb_edata_t *)
// usr_data: [in] 回传用户参数
typedef void (*io_wifi_cb_func_t)(io_wifi_cb_edata_t *cb, void *usr_data);

// 回调配置
typedef struct
{
    io_wifi_cb_func_t func; // 回调函数
    void *usr_data;         // 回传用户参数
} io_wifi_cb_cfg_t;

//------------------------------------事件------------------------------------
// 添加事件回调函数 (同一事件可绑定多个回调, 按添加顺序依次触发)
// event: [in] 事件
// cb: [in] 回调函数
// usr_data: [in] 回传用户参数
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t io_wifi_add_event_cb(io_wifi_cb_e event, io_wifi_cb_func_t cb, void *usr_data);

// 移除指定事件的某一个回调 (按 func + usr_data 匹配)
// event: [in] 事件
// cb: [in] 要移除的回调函数
// usr_data: [in] 要移除的回传用户参数
// return: =ESP_OK, 已移除; 其他, 失败
extern esp_err_t io_wifi_remove_event_cb(io_wifi_cb_e event, io_wifi_cb_func_t cb, void *usr_data);

// 清空指定事件的所有回调
// event: [in] 事件
extern void io_wifi_clear_event_cb(io_wifi_cb_e event);

//------------------------------------基础------------------------------------
// 初始化 (只配置 wifi, 未配置模式, 未启动)
// cfg: [in] 配置 (=NULL, 使用默认配置)
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t io_wifi_init(const io_wifi_cfg_t *cfg);

// 启动wifi (sta 会自动启动连接, 并阻塞等待连接结果)
// mode: [in] 模式 (WIFI_MODE_STA / WIFI_MODE_AP / WIFI_MODE_APSTA)
// return: 错误码 (只表示启动结果, 不表示连接结果)
extern esp_err_t io_wifi_start(wifi_mode_t mode);

// 关闭wifi
// return: =ESP_OK, 成功
extern esp_err_t io_wifi_stop(void);

// 保存配置到 flash (批量更新后调用一次)
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_save_to_flash(void);

//------------------------------------模式------------------------------------
// 切换模式
#define io_wifi_switch(mode) io_wifi_start(mode)

// 当前模式
// return: 模式 (WIFI_MODE_STA / WIFI_MODE_AP / WIFI_MODE_APSTA)
extern wifi_mode_t io_wifi_mode(void);

// 模式名称
// mode: [in] 模式
// return: 模式名称字串
extern const char *io_wifi_mode_name(wifi_mode_t mode);

// 处于 sta 或 ap + sta 模式
extern bool io_wifi_sta_en(void);

// 处于 ap 或 ap + sta 模式
extern bool io_wifi_ap_en(void);

// ip地址 (优先sta)
// return: 失败返回 "0.0.0.0"
extern const char *io_wifi_ip_addr(void);

//------------------------------------sta------------------------------------
// 重新连接 (会阻塞等待连接结果)
// return: =true, 连接成功
extern bool io_wifi_sta_reconnect(void);

// 主动断开
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_sta_disconnect(void);

// wifi连接成功
extern bool io_wifi_sta_is_connected(void);

// 连接状态 (错误码, 参考 wifi_err_reason_t)
// out_code: [out] 状态码 (=NULL, 不输出)
// return: 状态信息字串
extern const char *io_wifi_sta_status_info(uint8_t *out_code);

// ip地址
extern const char *io_wifi_sta_ip_addr(void);

// 配置数量
extern uint8_t io_wifi_sta_config_count(void);

// 上次连接成功的配置索引
extern uint8_t io_wifi_sta_last_idx(void);

// 设置优先连接的配置索引 (只更新内存, 需配合 io_wifi_save_to_flash 保存)
// idx: [in] 配置索引
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_sta_set_last_idx(uint8_t idx);

// 目标路由器信息 (指定索引)
// idx: [in] 配置索引
// return: 配置; =NULL, 索引无效
extern const io_wifi_info_t *io_wifi_sta_info(uint8_t idx);

// 连接成功的配置
extern const io_wifi_info_t *io_wifi_sta_current_info(void);

// 更新目标路由器 (指定索引, 只更新内存, 需配合 io_wifi_save_to_flash 保存)
// idx: [in] 配置索引
// p_new: [in] 新信息
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_sta_update_info(uint8_t idx, const io_wifi_info_t *p_new);

//------------------------------------sta 扫描------------------------------------
// 扫描附近wifi (必须处于sta模式, 会主动断开当前连接)
// return: =ESP_OK, 执行成功
extern esp_err_t io_wifi_scan(void);

// 结果详情
// p_count: [out] 总数
// return: 扫描结果数组 (wifi_ap_record_t *), 需调用 io_wifi_scan_free 清理
extern const wifi_ap_record_t *io_wifi_scan_result(uint16_t *p_count);

// 名称列表
// p_count: [out] 总数
// return: SSID列表 (const char **), 需调用 io_wifi_scan_free 清理
extern const char **io_wifi_scan_ssid_list(uint16_t *p_count);

// 清理扫描内存
extern void io_wifi_scan_free(void);

//------------------------------------ap------------------------------------
// ip地址
extern const char *io_wifi_ap_ip_addr(void);

// 连入设备数
extern uint8_t io_wifi_ap_dev_cnt(void);

// 热点名称及密码
extern const io_wifi_info_t *io_wifi_ap_info(void);

// 更新热点信息
extern esp_err_t io_wifi_ap_update_info(const io_wifi_info_t *p_new);

#endif //_IO_WIFI_H_
