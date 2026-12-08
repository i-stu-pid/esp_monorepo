/** @file io_wifi.c @brief 实现 Wi-Fi 生命周期、事件分发和配置持久化。 */
//------------------------------------说明------------------------------------
// esp32 wifi 驱动 (可独立导入组件) - 基础模块
// 初始化/启动/关闭/模式/ip 地址/事件分发/回调管理/flash 存取
// sta / ap / scan 逻辑分别见 io_wifi_sta.c / io_wifi_ap.c / io_wifi_scan.c

//------------------------------------引用------------------------------------
#include "io_wifi.h"
#include "io_wifi_priv.h"
#include "io_nvs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_check.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_mac.h"

//------------------------------------全局变量------------------------------------
// 组件标记
const char *io_wifi_tag = "io_wifi";
// 运行参数
io_wifi_t io_wifi_self = {0};

//------------------------------------声明------------------------------------
// 比较回调节点数据 (func + usr_data 全等才匹配)
static int cb_cfg_compare(const void *node_data, const void *match_data);
// 释放回调节点数据
static void cb_cfg_free(void *data);
// 确保事件链表已创建 (懒初始化)
static io_list_t *cb_list_ensure(io_wifi_cb_e event);

//------------------------------------回调------------------------------------
// 比较节点数据
static int cb_cfg_compare(const void *node_data, const void *match_data)
{
    const io_wifi_cb_cfg_t *a = (const io_wifi_cb_cfg_t *)node_data;
    const io_wifi_cb_cfg_t *b = (const io_wifi_cb_cfg_t *)match_data;
    int func_diff = (a->func == b->func) ? 0 : 1;
    int data_diff = (a->usr_data == b->usr_data) ? 0 : 1;
    return func_diff | data_diff;
}

// 释放回调节点数据
static void cb_cfg_free(void *data)
{
    free(data);
}

// 确保事件链表已创建
static io_list_t *cb_list_ensure(io_wifi_cb_e event)
{
    if (io_wifi_self.cb_list[event] == NULL)
    {
        io_wifi_self.cb_list[event] = io_list_create();
    }
    return io_wifi_self.cb_list[event];
}

// 添加事件回调函数
esp_err_t io_wifi_add_event_cb(io_wifi_cb_e event, io_wifi_cb_func_t cb, void *usr_data)
{
    if (event >= IO_WIFI_CB_TOTAL || cb == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    io_list_t *list = cb_list_ensure(event);
    if (list == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    io_wifi_cb_cfg_t *node_data = malloc(sizeof(io_wifi_cb_cfg_t));
    if (node_data == NULL)
    {
        return ESP_ERR_NO_MEM;
    }
    node_data->func = cb;
    node_data->usr_data = usr_data;
    esp_err_t ret = io_list_append(list, node_data);
    if (ret != ESP_OK)
    {
        free(node_data);
    }
    return ret;
}

// 移除指定事件的某一个回调
esp_err_t io_wifi_remove_event_cb(io_wifi_cb_e event, io_wifi_cb_func_t cb, void *usr_data)
{
    if (event >= IO_WIFI_CB_TOTAL || cb == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    io_list_t *list = io_wifi_self.cb_list[event];
    if (list == NULL)
    {
        return ESP_ERR_NOT_FOUND;
    }
    io_wifi_cb_cfg_t target = {.func = cb, .usr_data = usr_data};
    esp_err_t ret = io_list_remove_by_data(list, &target, cb_cfg_compare, cb_cfg_free);
    if (ret != ESP_OK)
    {
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

// 清空指定事件的所有回调
void io_wifi_clear_event_cb(io_wifi_cb_e event)
{
    if (event >= IO_WIFI_CB_TOTAL)
    {
        return;
    }
    io_list_t *list = io_wifi_self.cb_list[event];
    if (list == NULL)
    {
        return;
    }
    io_list_clear(list, cb_cfg_free);
}

// 事件回调 (分发给该事件的所有已注册回调)
void io_wifi_call_user(io_wifi_cb_e event, uint8_t args)
{
    io_list_t *list = io_wifi_self.cb_list[event];
    if (list == NULL || list->head == NULL)
    {
        return;
    }
    io_wifi_cb_edata_t edata = {
        .event = event,
        .args.data = args,
    };
    io_list_node_t *curr = list->head;
    while (curr)
    {
        io_wifi_cb_cfg_t *p_cfg = (io_wifi_cb_cfg_t *)(curr->data);
        if (p_cfg && p_cfg->func)
        {
            p_cfg->func(&edata, p_cfg->usr_data);
        }
        curr = curr->next;
    }
}

//------------------------------------基础------------------------------------
// 初始化 (详见 .h)
esp_err_t io_wifi_init(const io_wifi_cfg_t *cfg)
{
    static const io_wifi_cfg_t default_cfg = IO_WIFI_CFG_DEFAULT();

    // 配置
    io_wifi_self.cfg = cfg ? *cfg : default_cfg;
    // 限制
    if (io_wifi_self.cfg.sta_group_max > IO_WIFI_STA_GROUP_MAX)
    {
        io_wifi_self.cfg.sta_group_max = IO_WIFI_STA_GROUP_MAX;
    }

    // 默认热点信息 (来自配置, 之后可能被 flash 覆盖)
    strncpy(io_wifi_self.save.ap.ssid, io_wifi_self.cfg.ap_ssid, IO_WIFI_SSID_MAX_LEN - 1);
    strncpy(io_wifi_self.save.ap.pswd, io_wifi_self.cfg.ap_pswd, IO_WIFI_PSWD_MAX_LEN - 1);

    // 事件组
    io_wifi_self.eg = xEventGroupCreate();
    if (!io_wifi_self.eg)
    {
        return ESP_ERR_NO_MEM;
    }

    // 加载数据
    io_wifi_load_from_flash();

    // 底层 TCP/IP 堆栈
    esp_err_t ret = esp_netif_init(); // 创建 LWIP 核心任务
    if (ret != ESP_OK)
    {
        return ret;
    }
    ret = esp_event_loop_create_default(); // 创建系统事件任务
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 注册事件处理
    ret = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &io_wifi_inner_event_handle, NULL);
    if (ret != ESP_OK)
    {
        return ret;
    }
    ret = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &io_wifi_inner_event_handle, NULL);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // wifi 初始化
    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ret = esp_wifi_init(&wcfg);
    if (ret != ESP_OK)
    {
        return ret;
    }
    ret = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 无效模式
    io_wifi_self.mode = WIFI_MODE_NULL;
    io_wifi_scan_free();
    return ESP_OK;
}

// 模式名称
const char *io_wifi_mode_name(wifi_mode_t mode)
{
    if (mode == WIFI_MODE_STA)
    {
        return "sta";
    }
    else if (mode == WIFI_MODE_AP)
    {
        return "ap";
    }
    else if (mode == WIFI_MODE_APSTA)
    {
        return "ap_sta";
    }
    return "null";
}

// 当前模式
wifi_mode_t io_wifi_mode(void)
{
    return io_wifi_self.mode;
}

// ip地址 (优先sta)
const char *io_wifi_ip_addr(void)
{
    if (io_wifi_sta_en() && io_wifi_sta_is_connected())
    {
        return io_wifi_sta_ip_addr();
    }
    else if (io_wifi_ap_en())
    {
        return io_wifi_ap_ip_addr();
    }
    ESP_LOGE(io_wifi_tag, "wifi mode %d get ip fail", io_wifi_self.mode);
    return "0.0.0.0";
}

// 启动wifi (模式切换)
esp_err_t io_wifi_start(wifi_mode_t mode)
{
    // 相同模式
    if (io_wifi_self.mode == mode)
    {
        ESP_LOGW(io_wifi_tag, "already at %s, no need to switch", io_wifi_mode_name(mode));
        return ESP_OK;
    }

    // 关闭wifi
    if (io_wifi_self.mode != WIFI_MODE_NULL)
    {
        ESP_LOGW(io_wifi_tag, "already set %s before, restart wifi now", io_wifi_mode_name(io_wifi_self.mode));
        io_wifi_stop();
    }

    // 模式切换
    io_wifi_self.mode = mode;
    ESP_LOGI(io_wifi_tag, "set %s", io_wifi_mode_name(mode));
    esp_err_t ret = esp_wifi_set_mode(mode);
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "set %s fail (%s)", io_wifi_mode_name(mode), esp_err_to_name(ret));
        return ret;
    }

    // 模式配置
    if (io_wifi_sta_en())
    {
        io_wifi_sta_inner_init();
    }
    if (io_wifi_ap_en())
    {
        io_wifi_softap_init();
    }
    else
    {
        io_wifi_self.ap.dev_cnt = 0;
    }
    io_wifi_call_user(IO_WIFI_CB_MODE_SWITCH, mode);

    // 启动
    ret = esp_wifi_start();
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "start fail (%s)", esp_err_to_name(ret));
        return ret;
    }

    // sta 等待连接完成
    if (io_wifi_sta_en())
    {
        io_wifi_sta_wait_connect_done();
    }

    // 无线桥接
    if (io_wifi_self.mode == WIFI_MODE_APSTA)
    {
        if (eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS))
        {
            io_wifi_softap_set_dns_addr(io_wifi_self.ap.p_netif, io_wifi_self.sta.p_netif);
        }
        esp_netif_set_default_netif(io_wifi_self.sta.p_netif);
        if (esp_netif_napt_enable(io_wifi_self.ap.p_netif) != ESP_OK)
        {
            ESP_LOGE(io_wifi_tag, "NAPT not enabled on the netif: %p", io_wifi_self.ap.p_netif);
        }
    }
    return ESP_OK;
}

// 关闭wifi
esp_err_t io_wifi_stop(void)
{
    ESP_LOGI(io_wifi_tag, "stop");
    // 断开连接
    if (io_wifi_sta_en())
    {
        io_wifi_sta_disconnect();
    }

    // 关闭wifi
    esp_err_t ret = esp_wifi_stop();
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "stop fail (%s)", esp_err_to_name(ret));
        return ret;
    }
    io_wifi_self.mode = WIFI_MODE_NULL;
    return ESP_OK;
}

// wifi 事件处理
void io_wifi_inner_event_handle(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT)
    {
        if (event_id == WIFI_EVENT_STA_START)
        {
            io_wifi_sta_begin_round();
        }
        else if (event_id == WIFI_EVENT_STA_DISCONNECTED)
        {
            wifi_event_sta_disconnected_t *p_data = (wifi_event_sta_disconnected_t *)event_data;
            ESP_LOGE(io_wifi_tag, "sta disconnect reason: %u", p_data->reason);
            io_wifi_sta_disconnected_handler(p_data);
        }
        else if (event_id == WIFI_EVENT_AP_STACONNECTED)
        {
            wifi_event_ap_staconnected_t *p_data = (wifi_event_ap_staconnected_t *)event_data;
            ESP_LOGI(io_wifi_tag, "[ap] dev : mac = " MACSTR " join, aid = %d", MAC2STR(p_data->mac), p_data->aid);
            io_wifi_self.ap.dev_cnt += 1;
            io_wifi_call_user(IO_WIFI_AP_CB_DEV_ENTER, io_wifi_self.ap.dev_cnt);
        }
        else if (event_id == WIFI_EVENT_AP_STADISCONNECTED)
        {
            wifi_event_ap_stadisconnected_t *p_data = (wifi_event_ap_stadisconnected_t *)event_data;
            ESP_LOGI(io_wifi_tag, "[ap] dev : mac = " MACSTR " leave, aid = %d", MAC2STR(p_data->mac), p_data->aid);
            if (io_wifi_self.ap.dev_cnt > 0)
            {
                io_wifi_self.ap.dev_cnt -= 1;
            }
            io_wifi_call_user(IO_WIFI_AP_CB_DEV_LEAVE, io_wifi_self.ap.dev_cnt);
        }
    }
    else if ((event_base == IP_EVENT) && (event_id == IP_EVENT_STA_GOT_IP))
    {
        ip_event_got_ip_t *p_data = (ip_event_got_ip_t *)event_data;
        sprintf(io_wifi_self.sta.ip, IPSTR, IP2STR(&p_data->ip_info.ip));
        ESP_LOGI(io_wifi_tag, "[sta] got ip: %s", io_wifi_self.sta.ip);
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_BITS, false);
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS, true);
        io_wifi_self.sta.retry_cnt = 0;
        if (io_wifi_self.save.last_idx != io_wifi_self.sta.curr_idx)
        {
            io_wifi_self.save.last_idx = io_wifi_self.sta.curr_idx;
            io_wifi_save_to_flash();
        }
        io_wifi_call_user(IO_WIFI_STA_CB_CONNECTED, 0);
    }
}

//------------------------------------参数配置------------------------------------
// 加载数据
esp_err_t io_wifi_load_from_flash(void)
{
    ESP_LOGI(io_wifi_tag, "load");
    esp_err_t ret = io_nvs_load(IO_WIFI_FLASH_KEY, (void *)&(io_wifi_self.save), sizeof(io_wifi_self.save));

    // 校验
    if (io_wifi_self.save.last_idx >= io_wifi_self.cfg.sta_group_max)
    {
        ESP_LOGW(io_wifi_tag, "invalid last_idx %u, reset to 0", io_wifi_self.save.last_idx);
        io_wifi_self.save.last_idx = 0;
    }
    ESP_LOGI(io_wifi_tag, "last idx %u", io_wifi_self.save.last_idx);
    ESP_LOGI(io_wifi_tag, "ap ssid %s", io_wifi_self.save.ap.ssid);
    return ret;
}

// 保存数据
esp_err_t io_wifi_save_to_flash(void)
{
    ESP_LOGI(io_wifi_tag, "save last idx %u", io_wifi_self.save.last_idx);
    return io_nvs_save(IO_WIFI_FLASH_KEY, (void *)&(io_wifi_self.save), sizeof(io_wifi_self.save), true);
}
