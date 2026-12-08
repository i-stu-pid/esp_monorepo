/** @file io_wifi_scan.c @brief 实现 STA Wi-Fi 扫描结果获取和资源释放。 */
//------------------------------------说明------------------------------------
// esp32 wifi 驱动 - 扫描模块
// 扫描附近 wifi, 返回结果详情 / ssid 列表

//------------------------------------引用------------------------------------
#include "io_wifi.h"
#include "io_wifi_priv.h"

#include <stdlib.h>

#include "esp_log.h"
#include "esp_wifi.h"

//------------------------------------函数------------------------------------
// 扫描附近wifi (必须处于 sta 模式, 会主动断开当前连接)
esp_err_t io_wifi_scan(void)
{
    ESP_LOGI(io_wifi_tag, "[sta] scan start");

    // 前置处理
    if (!io_wifi_sta_en())
    {
        return ESP_FAIL;
    }
    io_wifi_sta_disconnect();
    io_wifi_scan_free();

    // 启动扫描 (阻塞等待)
    esp_err_t ret = esp_wifi_scan_start(NULL, true);
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "[scan] start fail (%s)", esp_err_to_name(ret));
        return ESP_FAIL;
    }

    // 结果数目
    uint16_t count = 0;
    ret = esp_wifi_scan_get_ap_num(&count);
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "[scan] get ap num fail (%s)", esp_err_to_name(ret));
        return ESP_FAIL;
    }

    // 无可用 AP
    if (count == 0)
    {
        ESP_LOGI(io_wifi_tag, "[scan] no ap found");
        io_wifi_self.scan.success = true;
        io_wifi_self.scan.count = 0;
        return ESP_OK;
    }

    // 申请 buffer
    io_wifi_self.scan.record_list = malloc(sizeof(wifi_ap_record_t) * count);
    io_wifi_self.scan.ssid_list = malloc(sizeof(const char *) * count);
    if (!io_wifi_self.scan.record_list || !io_wifi_self.scan.ssid_list)
    {
        ESP_LOGE(io_wifi_tag, "[scan] malloc buffer fail");
        io_wifi_scan_free();
        return ESP_ERR_NO_MEM;
    }

    // 结果详情
    ret = esp_wifi_scan_get_ap_records(&count, io_wifi_self.scan.record_list);
    if (ret != ESP_OK)
    {
        ESP_LOGE(io_wifi_tag, "[scan] get records fail (%s)", esp_err_to_name(ret));
        io_wifi_scan_free();
        return ESP_FAIL;
    }

    // 提取 ssid
    for (uint16_t i = 0; i < count; i++)
    {
        io_wifi_self.scan.ssid_list[i] = (const char *)(io_wifi_self.scan.record_list[i].ssid);
    }
    io_wifi_self.scan.success = true;
    io_wifi_self.scan.count = count;
    ESP_LOGI(io_wifi_tag, "[scan] found %d ap", count);
    return ESP_OK;
}

// 结果详情
const wifi_ap_record_t *io_wifi_scan_result(uint16_t *p_count)
{
    if (p_count)
    {
        *p_count = io_wifi_self.scan.count;
    }
    return io_wifi_self.scan.record_list;
}

// 名称列表
const char **io_wifi_scan_ssid_list(uint16_t *p_count)
{
    if (p_count)
    {
        *p_count = io_wifi_self.scan.count;
    }
    return io_wifi_self.scan.ssid_list;
}

// 清理扫描内存
void io_wifi_scan_free(void)
{
    ESP_LOGI(io_wifi_tag, "[scan] free list");
    esp_wifi_clear_ap_list();
    io_wifi_self.scan.success = false;
    io_wifi_self.scan.count = 0;
    if (io_wifi_self.scan.record_list)
    {
        free(io_wifi_self.scan.record_list);
        io_wifi_self.scan.record_list = NULL;
    }
    if (io_wifi_self.scan.ssid_list)
    {
        free(io_wifi_self.scan.ssid_list);
        io_wifi_self.scan.ssid_list = NULL;
    }
}
