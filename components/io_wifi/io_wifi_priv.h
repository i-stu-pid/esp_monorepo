/** @file io_wifi_priv.h @brief Wi-Fi 子模块间共享的私有状态与函数声明。 */
#ifndef _IO_WIFI_PRIV_H_
#define _IO_WIFI_PRIV_H_

//------------------------------------说明------------------------------------
// io_wifi 内部共享头 (不对外暴露), 供 io_wifi.c / io_wifi_sta.c / io_wifi_ap.c / io_wifi_scan.c 使用

//------------------------------------引用------------------------------------
#include "io_wifi.h"
#include "io_list.h"

#include "esp_netif.h"
#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

//------------------------------------宏定义------------------------------------
// flash存储键 (格式变更后换新键, 避免读取旧格式数据)
#define IO_WIFI_FLASH_KEY ("io_wifi")

// 固定最大组数 (cfg.sta_group_max 控制实际数量, 数组按最大分配便于持久化)
#define IO_WIFI_STA_GROUP_MAX (6)

//------------------------------------枚举------------------------------------
// 事件组标记
typedef enum
{
    IO_WIFI_EG_STA_CONN_PASS = (1UL << 0),    // wifi连接成功
    IO_WIFI_EG_STA_NEED_STOP = (1UL << 1),    // 停止重试
    IO_WIFI_EG_STA_IN_RETRY = (1UL << 2),     // 重试中
    IO_WIFI_EG_STA_DONE = (1UL << 3),         // 结束
    IO_WIFI_EG_STA_FIRST_CONN = (1UL << 4),   // 首次连接
    IO_WIFI_EG_STA_INFO_UPDATED = (1UL << 5), // 信息更新
} io_wifi_event_bits_e;
#define IO_WIFI_EG_STA_CONN_BITS (IO_WIFI_EG_STA_CONN_PASS | IO_WIFI_EG_STA_IN_RETRY | IO_WIFI_EG_STA_NEED_STOP | IO_WIFI_EG_STA_DONE | IO_WIFI_EG_STA_FIRST_CONN)

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    io_wifi_cfg_t cfg; // 运行时配置
    // 存储 (持久化到 flash)
    struct
    {
        io_wifi_info_t sta[IO_WIFI_STA_GROUP_MAX]; // 目标路由器信息
        uint8_t last_idx;                          // 上次连接成功的索引
        uint8_t reserved[3];                       // 保留
        io_wifi_info_t ap;                         // 热点信息
    } save;
    // ap模式
    struct
    {
        esp_netif_t *p_netif;             // 底层TCP/IP堆栈句柄
        char ip[IO_WIFI_IP_ADDR_STR_LEN]; // ip地址
        uint8_t dev_cnt;                  // 连入设备数
        uint8_t reserved[3];              // 保留
    } ap;
    // sta模式
    struct
    {
        esp_netif_t *p_netif;                   // 底层TCP/IP堆栈句柄
        char ip[IO_WIFI_IP_ADDR_STR_LEN];       // ip地址
        char info[IO_WIFI_STA_STATUS_INFO_LEN]; // 状态信息
        uint8_t status;                         // 状态 (错误码, wifi_err_reason_t)
        uint8_t curr_idx;                       // 当前尝试的配置索引
        uint8_t tried_mask;                     // 本轮已尝试的配置位图
        uint8_t retry_cnt;                      // 当前配置的连续重试次数
    } sta;
    // 扫描
    struct
    {
        wifi_ap_record_t *record_list; // 扫描结果详情 (需手动释放)
        const char **ssid_list;        // 扫描结果ssid列表
        uint16_t count;                // 扫描结果总数
        uint8_t success;               // 是否成功
        uint8_t reserved;              // 保留
    } scan;
    // 基础
    wifi_mode_t mode;                     // wifi模式
    EventGroupHandle_t eg;                // 事件组 (连接状态等)
    io_list_t *cb_list[IO_WIFI_CB_TOTAL]; // 每事件的回调链表 (节点数据 = io_wifi_cb_cfg_t *)
} io_wifi_t;

//------------------------------------全局变量------------------------------------
// 组件标记
extern const char *io_wifi_tag;
// 运行参数
extern io_wifi_t io_wifi_self;

//------------------------------------事件组封装 (原始 FreeRTOS)------------------------------------
static inline void eg_set(EventGroupHandle_t eg, uint32_t bits, bool en)
{
    if (en)
    {
        xEventGroupSetBits(eg, bits);
    }
    else
    {
        xEventGroupClearBits(eg, bits);
    }
}

static inline bool eg_all_set(EventGroupHandle_t eg, uint32_t bits)
{
    return (xEventGroupGetBits(eg) & bits) == bits;
}

static inline bool eg_any_set(EventGroupHandle_t eg, uint32_t bits)
{
    return (xEventGroupGetBits(eg) & bits) != 0;
}

static inline bool eg_wait(EventGroupHandle_t eg, uint32_t bits, bool wait_all, int wait_ms)
{
    TickType_t ticks = (wait_ms < 0) ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
    EventBits_t got = xEventGroupWaitBits(eg, bits, pdFALSE, wait_all ? pdTRUE : pdFALSE, ticks);
    return wait_all ? ((got & bits) == bits) : ((got & bits) != 0);
}

//------------------------------------内部函数声明 (跨 .c 共享)------------------------------------
// 基础 (io_wifi.c)
void io_wifi_inner_event_handle(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data);
void io_wifi_call_user(io_wifi_cb_e event, uint8_t args);
esp_err_t io_wifi_load_from_flash(void);
esp_err_t io_wifi_save_to_flash(void);

// station (io_wifi_sta.c)
void io_wifi_sta_inner_init(void);
void io_wifi_sta_begin_round(void);
void io_wifi_sta_start_connect_idx(uint8_t idx);
uint8_t io_wifi_sta_find_next_untried(void);
bool io_wifi_sta_should_reconnect(uint8_t status);
bool io_wifi_sta_wait_connect_done(void);
void io_wifi_sta_disconnected_handler(wifi_event_sta_disconnected_t *p_data);

// softap (io_wifi_ap.c)
void io_wifi_softap_init(void);
void io_wifi_softap_set_dns_addr(esp_netif_t *esp_netif_ap, esp_netif_t *esp_netif_sta);

#endif //_IO_WIFI_PRIV_H_
