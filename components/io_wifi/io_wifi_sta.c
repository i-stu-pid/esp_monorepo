/** @file io_wifi_sta.c @brief 实现多组 STA 配置连接、重连和状态查询。 */
//------------------------------------说明------------------------------------
// esp32 wifi 驱动 - station 模块
// 连接路由器 (多组配置轮询 + 自动重连)、断连、状态、配置、扫描前置

//------------------------------------引用------------------------------------
#include "io_wifi.h"
#include "io_wifi_priv.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_check.h"
#include "esp_wifi.h"
#include "esp_event.h"

//------------------------------------函数------------------------------------
// 处于 sta 或 ap + sta 模式
bool io_wifi_sta_en(void)
{
    return ((io_wifi_self.mode & WIFI_MODE_STA) != 0);
}

// sta 初始化 (在启动时调用)
void io_wifi_sta_inner_init(void)
{
    // 创建实例
    if (!io_wifi_self.sta.p_netif)
    {
        io_wifi_self.sta.p_netif = esp_netif_create_default_wifi_sta();
        if (!io_wifi_self.sta.p_netif)
        {
            ESP_LOGE(io_wifi_tag, "create sta netif fail");
            return;
        }
    }

    // 配置
    eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_BITS, false);
    io_wifi_self.sta.status = WIFI_REASON_ASSOC_LEAVE;
    io_wifi_self.sta.curr_idx = io_wifi_self.save.last_idx;
    io_wifi_self.sta.tried_mask = 0;
}

// sta模式 ip地址
const char *io_wifi_sta_ip_addr(void)
{
    return eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS) ? io_wifi_self.sta.ip : "0.0.0.0";
}

// 配置数量
uint8_t io_wifi_sta_config_count(void)
{
    return io_wifi_self.cfg.sta_group_max;
}

// 上次连接成功的配置索引
uint8_t io_wifi_sta_last_idx(void)
{
    return io_wifi_self.save.last_idx;
}

// 设置优先连接的配置索引 (只更新内存)
esp_err_t io_wifi_sta_set_last_idx(uint8_t idx)
{
    if (idx >= io_wifi_self.cfg.sta_group_max)
    {
        return ESP_ERR_INVALID_ARG;
    }
    io_wifi_self.save.last_idx = idx;
    return ESP_OK;
}

// 目标路由器信息 (指定索引)
const io_wifi_info_t *io_wifi_sta_info(uint8_t idx)
{
    if (idx >= io_wifi_self.cfg.sta_group_max)
    {
        return NULL;
    }
    return &(io_wifi_self.save.sta[idx]);
}

// 连接成功的配置
const io_wifi_info_t *io_wifi_sta_current_info(void)
{
    return io_wifi_sta_info(io_wifi_sta_last_idx());
}

// 更新目标路由器 (指定索引)
esp_err_t io_wifi_sta_update_info(uint8_t idx, const io_wifi_info_t *p_new)
{
    if (!p_new || (idx >= io_wifi_self.cfg.sta_group_max))
    {
        return ESP_ERR_INVALID_ARG;
    }

    io_wifi_info_t *p_inner = &(io_wifi_self.save.sta[idx]);
    strncpy(p_inner->ssid, p_new->ssid, IO_WIFI_SSID_MAX_LEN);
    p_inner->ssid[IO_WIFI_SSID_MAX_LEN - 1] = '\0';
    strncpy(p_inner->pswd, p_new->pswd, IO_WIFI_PSWD_MAX_LEN);
    p_inner->pswd[IO_WIFI_PSWD_MAX_LEN - 1] = '\0';
    return ESP_OK;
}

// 是否连接成功
bool io_wifi_sta_is_connected(void)
{
    return eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS);
}

// 主动断开
esp_err_t io_wifi_sta_disconnect(void)
{
    ESP_LOGI(io_wifi_tag, "assoc leave");
    if (eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS))
    {
        esp_err_t ret = esp_wifi_disconnect();
        if (ret != ESP_OK)
        {
            return ret;
        }
    }
    else if (eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_IN_RETRY))
    {
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_NEED_STOP, true); // 退出重试
    }
    else
    {
        return ESP_OK;
    }
    // 等待完成
    ESP_LOGI(io_wifi_tag, "wait disconnec");
    eg_wait(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, true, -1);
    eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, false);
    return ESP_OK;
}

// 开始新一轮连接 (从上次连接的配置开始)
void io_wifi_sta_begin_round(void)
{
    io_wifi_self.sta.tried_mask = 0;
    io_wifi_self.sta.retry_cnt = 0;
    io_wifi_sta_start_connect_idx(io_wifi_self.save.last_idx);
}

// 应用配置并连接指定索引
void io_wifi_sta_start_connect_idx(uint8_t idx)
{
    io_wifi_self.sta.curr_idx = idx;
    io_wifi_self.sta.tried_mask |= (1UL << idx);

    wifi_config_t cfg = {
        .sta = {
            .threshold = {
                .rssi = 0,
                .authmode = WIFI_AUTH_WPA2_PSK,
            },
            .pmf_cfg = {
                .capable = true,
                .required = false,
            },
        },
    };
    io_wifi_info_t *p_info = &(io_wifi_self.save.sta[idx]);
    strncpy((char *)cfg.sta.ssid, p_info->ssid, sizeof(cfg.sta.ssid));
    cfg.sta.ssid[sizeof(cfg.sta.ssid) - 1] = '\0';
    strncpy((char *)cfg.sta.password, p_info->pswd, sizeof(cfg.sta.password));
    cfg.sta.password[sizeof(cfg.sta.password) - 1] = '\0';
    if (esp_wifi_set_config(WIFI_IF_STA, &cfg) != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "set sta config fail");
        return;
    }

    ESP_LOGI(io_wifi_tag, "try connect [%u/%u] ssid: %s", idx, io_wifi_self.cfg.sta_group_max, p_info->ssid);
    esp_wifi_connect();
}

// 找下一个未尝试且非空的配置索引
uint8_t io_wifi_sta_find_next_untried(void)
{
    uint8_t max = io_wifi_self.cfg.sta_group_max;
    for (uint8_t i = 0; i < max; i++)
    {
        uint8_t idx = (io_wifi_self.sta.curr_idx + 1 + i) % max;
        if ((io_wifi_self.save.sta[idx].ssid[0] != '\0') && !(io_wifi_self.sta.tried_mask & (1UL << idx)))
        {
            return idx;
        }
    }
    return max;
}

// 等待连接完成
bool io_wifi_sta_wait_connect_done(void)
{
    eg_wait(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS | IO_WIFI_EG_STA_DONE, false, -1);
    eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, false);
    return eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS);
}

// sta 重新连接
bool io_wifi_sta_reconnect(void)
{
    io_wifi_sta_disconnect();
    io_wifi_sta_begin_round();
    return io_wifi_sta_wait_connect_done();
}

// 是否需要重连 (根据错误码判断)
bool io_wifi_sta_should_reconnect(uint8_t status)
{
    switch (status)
    {
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY:
    case WIFI_REASON_ASSOC_TOOMANY:
    case WIFI_REASON_CONNECTION_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        return true;
    case WIFI_REASON_NO_AP_FOUND:
    default:
        return false;
    }
}

// sta 连接断开处理
void io_wifi_sta_disconnected_handler(wifi_event_sta_disconnected_t *p_data)
{
    io_wifi_self.sta.status = p_data->reason;
    io_wifi_sta_status_info(NULL);

    // 之前已连接成功, 现突然断开
    bool was_connected = eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS);
    if (was_connected)
    {
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_CONN_PASS, false);
        io_wifi_call_user(IO_WIFI_STA_CB_DISCONNECTED, io_wifi_self.sta.status);
    }

    // 主动断开, 无需重试
    if (io_wifi_self.sta.status == WIFI_REASON_ASSOC_LEAVE)
    {
        ESP_LOGI(io_wifi_tag, "assoc leave, no retry");
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, true);
        return;
    }

    // 决定下一个要尝试的配置 + 等待时间
    uint8_t next;
    int wait_ms;
    if (was_connected)
    {
        io_wifi_self.sta.retry_cnt = 0;
        next = io_wifi_self.sta.curr_idx;
        wait_ms = io_wifi_self.cfg.sta_reconn_wait_ms;
    }
    else if (io_wifi_sta_should_reconnect(io_wifi_self.sta.status) && (io_wifi_self.sta.retry_cnt < io_wifi_self.cfg.sta_retry_max))
    {
        io_wifi_self.sta.retry_cnt++;
        next = io_wifi_self.sta.curr_idx;
        wait_ms = io_wifi_self.cfg.sta_cycle_wait_ms;
    }
    else
    {
        io_wifi_self.sta.retry_cnt = 0;
        next = io_wifi_sta_find_next_untried();
        if (next == io_wifi_self.cfg.sta_group_max)
        {
            ESP_LOGW(io_wifi_tag, "all configs failed, wait %lu ms then retry", (unsigned long)io_wifi_self.cfg.sta_all_fail_wait_ms);
            wait_ms = io_wifi_self.cfg.sta_all_fail_wait_ms;
            eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, true);
        }
        else
        {
            wait_ms = io_wifi_self.cfg.sta_cycle_wait_ms;
        }
    }

    // 标记重试中
    eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_IN_RETRY, true);

    // 等待 (可通过 IO_WIFI_EG_STA_NEED_STOP 中断)
    eg_wait(io_wifi_self.eg, IO_WIFI_EG_STA_NEED_STOP, true, wait_ms);

    // 主动退出
    if (eg_all_set(io_wifi_self.eg, IO_WIFI_EG_STA_NEED_STOP))
    {
        ESP_LOGW(io_wifi_tag, "assoc leave, stop retry");
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_NEED_STOP | IO_WIFI_EG_STA_IN_RETRY, false);
        eg_set(io_wifi_self.eg, IO_WIFI_EG_STA_DONE, true);
        return;
    }

    // 重新连接
    if (next == io_wifi_self.cfg.sta_group_max)
    {
        io_wifi_sta_begin_round();
    }
    else
    {
        io_wifi_sta_start_connect_idx(next);
    }
}

// 连接状态
const char *io_wifi_sta_status_info(uint8_t *out_code)
{
    char *p_info = io_wifi_self.sta.info;
    switch (io_wifi_self.sta.status)
    {
    case IO_WIFI_STA_CONNECTED_PASS:
        strncpy(p_info, "连接成功", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
        strncpy(p_info, "认证失败,检查密码", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        strncpy(p_info, "握手超时,检查密码", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_NO_AP_FOUND:
        strncpy(p_info, "AP未找到", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_AUTH_LEAVE:
        strncpy(p_info, "设备主动断开", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_ASSOC_LEAVE:
        strncpy(p_info, "设备主动断开关联", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_ASSOC_TOOMANY:
        strncpy(p_info, "AP设备数已达上限", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_DISASSOC_DUE_TO_INACTIVITY:
        strncpy(p_info, "关联失败", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    case WIFI_REASON_CONNECTION_FAIL:
        strncpy(p_info, "网络配置冲突", IO_WIFI_STA_STATUS_INFO_LEN);
        break;
    default:
        snprintf(p_info, IO_WIFI_STA_STATUS_INFO_LEN, "未知异常 %u", io_wifi_self.sta.status);
        break;
    }
    ESP_LOGW(io_wifi_tag, "%s", p_info);
    if (out_code)
    {
        *out_code = io_wifi_self.sta.status;
    }
    return p_info;
}
