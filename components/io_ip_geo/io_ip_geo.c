/** @file io_ip_geo.c @brief 通过公网 IP 获取地理位置定位的实现。 */
//------------------------------------说明------------------------------------
// 基于 ipwho.is 免费无 key API 的 IP 定位实现
// 免费层 1000 次/天, 无需注册, 允许商用

//------------------------------------引用------------------------------------
#include "io_ip_geo.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "cJSON.h"
#include "io_http_client.h"

//------------------------------------全局变量------------------------------------
static const char *TAG = "io_ip_geo";

//------------------------------------声明------------------------------------
// 从 cJSON 节点解析字符串字段到目标缓冲区
// dst: [out] 目标缓冲区
// len: [in] 缓冲区大小
// parent: [in] 父节点
// name: [in] 字段名
static void get_str(char *dst, size_t len, cJSON *parent, const char *name);

//------------------------------------函数------------------------------------
// 查询 IP 定位 (详见 .h)
esp_err_t io_ip_geo_query(const char *ip, io_ip_geo_info_t *info)
{
    // 参数检查
    if (info == NULL)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }
    memset(info, 0, sizeof(io_ip_geo_info_t));

    // 组装 URL: ipwho.is/{ip} 或 ipwho.is/ (查询本机)
    char url[128];
    if (ip && ip[0])
    {
        snprintf(url, sizeof(url), "https://ipwho.is/%s", ip);
    }
    else
    {
        snprintf(url, sizeof(url), "https://ipwho.is/");
    }

    // 请求 (io_http_client_recv 已内置 gzip 解压和 JSON 解析)
    cJSON *root = NULL;
    esp_http_client_config_t http_cfg = {
        .url = url,
        .method = HTTP_METHOD_GET,
    };
    int status = io_http_client_recv(&http_cfg, NULL, &root);
    if (status < 200 || status >= 300 || root == NULL)
    {
        ESP_LOGE(TAG, "http fail %d (%s)", status, url);
        if (root) cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 检查 API 返回的 success 标志
    cJSON *success = cJSON_GetObjectItem(root, "success");
    if (!cJSON_IsTrue(success))
    {
        cJSON *err_msg = cJSON_GetObjectItem(root, "message");
        ESP_LOGE(TAG, "api error: %s", cJSON_IsString(err_msg) ? err_msg->valuestring : "unknown");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 解析各字段
    get_str(info->ip, sizeof(info->ip), root, "ip");
    get_str(info->country, sizeof(info->country), root, "country");
    get_str(info->country_code, sizeof(info->country_code), root, "country_code");
    get_str(info->region, sizeof(info->region), root, "region");
    get_str(info->city, sizeof(info->city), root, "city");

    cJSON *lat = cJSON_GetObjectItem(root, "latitude");
    cJSON *lon = cJSON_GetObjectItem(root, "longitude");
    info->latitude = cJSON_IsNumber(lat) ? (float)lat->valuedouble : 0.0f;
    info->longitude = cJSON_IsNumber(lon) ? (float)lon->valuedouble : 0.0f;

    // timezone 嵌套对象
    cJSON *tz = cJSON_GetObjectItem(root, "timezone");
    if (tz)
    {
        get_str(info->timezone, sizeof(info->timezone), tz, "id");
        cJSON *offset = cJSON_GetObjectItem(tz, "offset");
        info->timezone_offset = cJSON_IsNumber(offset) ? offset->valueint : 0;
    }

    // connection 嵌套对象
    cJSON *conn = cJSON_GetObjectItem(root, "connection");
    if (conn)
    {
        get_str(info->isp, sizeof(info->isp), conn, "isp");
    }

    cJSON_Delete(root);
    ESP_LOGI(TAG, "geo: %s, %s, %s (%.4f, %.4f) tz=%s",
             info->country, info->region, info->city,
             info->latitude, info->longitude, info->timezone);
    return ESP_OK;
}

// 从 cJSON 节点解析字符串字段
static void get_str(char *dst, size_t len, cJSON *parent, const char *name)
{
    cJSON *item = cJSON_GetObjectItem(parent, name);
    if (item && cJSON_IsString(item) && item->valuestring)
    {
        strncpy(dst, item->valuestring, len - 1);
        dst[len - 1] = '\0';
    }
}
