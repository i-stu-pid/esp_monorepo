/** @file io_wifi_ap.c @brief 实现 SoftAP 启动、客户端状态和 AP 网络配置。 */
//------------------------------------说明------------------------------------
// esp32 wifi 驱动 - softap 模块
// 创建热点、dhcps、设备数统计、ap+sta 桥接

//------------------------------------引用------------------------------------
#include "io_wifi.h"
#include "io_wifi_priv.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"

#include "lwip/ip4_addr.h"

//------------------------------------函数------------------------------------
// 处于 ap 或 ap + sta 模式
bool io_wifi_ap_en(void)
{
    return ((io_wifi_self.mode & WIFI_MODE_AP) != 0);
}

// ap 初始化
void io_wifi_softap_init(void)
{
    // 创建实例
    if (!io_wifi_self.ap.p_netif)
    {
        io_wifi_self.ap.p_netif = esp_netif_create_default_wifi_ap();
        if (!io_wifi_self.ap.p_netif)
        {
            ESP_LOGE(io_wifi_tag, "create ap netif fail");
            return;
        }
    }

    // dhcps 配置
    strcpy(io_wifi_self.ap.ip, io_wifi_self.cfg.ap_ip);
    int a, b, c, d;
    sscanf(io_wifi_self.cfg.ap_ip, "%d.%d.%d.%d", &a, &b, &c, &d);
    esp_netif_ip_info_t ip_info;
    IP4_ADDR(&ip_info.ip, a, b, c, d);
    IP4_ADDR(&ip_info.gw, a, b, c, d);
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
    esp_netif_dhcps_stop(io_wifi_self.ap.p_netif);
    esp_netif_set_ip_info(io_wifi_self.ap.p_netif, &ip_info);
    esp_netif_dhcps_start(io_wifi_self.ap.p_netif);

    // ap 配置
    wifi_config_t cfg = {
        .ap = {
            .channel = 1,
            .max_connection = io_wifi_self.cfg.ap_dev_max,
            .pmf_cfg.required = false,
        },
    };
    io_wifi_info_t *p_info = &(io_wifi_self.save.ap);
    strcpy((char *)cfg.ap.ssid, p_info->ssid);
    strcpy((char *)cfg.ap.password, p_info->pswd);
    cfg.ap.ssid_len = strlen((char *)cfg.ap.ssid);
    cfg.ap.authmode = (strlen((char *)cfg.ap.password) == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    ESP_LOGI(io_wifi_tag, "ap ssid: %s", (char *)cfg.ap.ssid);
    ESP_LOGI(io_wifi_tag, "ap pswd: %s", (char *)cfg.ap.password);
    if (esp_wifi_set_config(WIFI_IF_AP, &cfg) != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "set ap config fail");
        return;
    }

    io_wifi_self.ap.dev_cnt = 0;
}

// 设置 dns 地址 (根据 sta 的 dns 配置 ap 的 dhcps dns)
void io_wifi_softap_set_dns_addr(esp_netif_t *esp_netif_ap, esp_netif_t *esp_netif_sta)
{
    esp_netif_dns_info_t dns;
    esp_netif_get_dns_info(esp_netif_sta, ESP_NETIF_DNS_MAIN, &dns);
    uint8_t dhcps_offer_option = 0x02; // DHCPS_OFFER_DNS
    esp_netif_dhcps_stop(esp_netif_ap);
    esp_netif_dhcps_option(esp_netif_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &dhcps_offer_option, sizeof(dhcps_offer_option));
    esp_netif_set_dns_info(esp_netif_ap, ESP_NETIF_DNS_MAIN, &dns);
    esp_netif_dhcps_start(esp_netif_ap);
}

// ap模式 ip地址
const char *io_wifi_ap_ip_addr(void)
{
    return io_wifi_self.ap.ip;
}

// 连入设备数
uint8_t io_wifi_ap_dev_cnt(void)
{
    return io_wifi_self.ap.dev_cnt;
}

// 热点信息
const io_wifi_info_t *io_wifi_ap_info(void)
{
    return &(io_wifi_self.save.ap);
}

// 更新热点信息
esp_err_t io_wifi_ap_update_info(const io_wifi_info_t *p_new)
{
    if (!p_new)
    {
        return ESP_ERR_INVALID_ARG;
    }

    io_wifi_info_t *p_inner = &(io_wifi_self.save.ap);
    strncpy(p_inner->ssid, p_new->ssid, IO_WIFI_SSID_MAX_LEN);
    p_inner->ssid[IO_WIFI_SSID_MAX_LEN - 1] = '\0';
    strncpy(p_inner->pswd, p_new->pswd, IO_WIFI_PSWD_MAX_LEN);
    p_inner->pswd[IO_WIFI_PSWD_MAX_LEN - 1] = '\0';
    return ESP_OK;
}
