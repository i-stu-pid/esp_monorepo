/** @file weather_gaode.c @brief 高德天气 (Amap) 实时天气解析。 */
//------------------------------------说明------------------------------------
// 高德天气 (Amap) 实时天气解析
// 通过高德开放平台 web服务 API 获取实时天气
//
// 注意事项:
// - 返回的 "lives" 数组取第 0 项解析

//------------------------------------引用------------------------------------
#include "weather.h"
#include "weather_common.h"
#include "io_http_client.h"

#include <stdio.h>
#include <string.h>

#include "cJSON.h"
#include "esp_log.h"

//------------------------------------本地全局变量------------------------------------
// 组件标记
static const char *TAG = "weather_gaode";

//------------------------------------函数------------------------------------
// 获取实时天气 (详见 .h)
esp_err_t weather_gaode_get(const weather_gaode_config_t *cfg, weather_info_t *info)
{
    // 参数检查
    if ((cfg == NULL) || (cfg->api_key == NULL) || (cfg->city == NULL) || (info == NULL))
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }
    memset(info, 0, sizeof(weather_info_t));

    // url 编码城市名
    char enc_city[64];
    if (weather_url_encode(enc_city, cfg->city, sizeof(enc_city)) != ESP_OK)
    {
        ESP_LOGE(TAG, "url encode fail");
        return ESP_FAIL;
    }

    // 组装 url
    char url[256];
    snprintf(url, sizeof(url),
             "https://restapi.amap.com/v3/weather/weatherInfo?city=%s&key=%s",
             enc_city, cfg->api_key);

    // 请求 + 解析 json (底层已处理连接/读取/gzip 解压/json 解析)
    cJSON *root = NULL;
    esp_http_client_config_t http_cfg = {
        .url = url,                // 访问地址
        .method = HTTP_METHOD_GET, // get 方法
    };
    int status = io_http_client_recv(&http_cfg, NULL, &root);
    if ((status < 200) || (status >= 300) || (root == NULL))
    {
        ESP_LOGE(TAG, "http fail %d (%s)", status, url);
        if (root != NULL)
        {
            cJSON_Delete(root);
        }
        return ESP_FAIL;
    }

    // 解析 lives[0]
    cJSON *lives = cJSON_GetObjectItem(root, "lives");
    cJSON *item = ((lives != NULL) && cJSON_IsArray(lives)) ? cJSON_GetArrayItem(lives, 0) : NULL;
    if (item == NULL)
    {
        ESP_LOGE(TAG, "parse lives fail");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    weather_get_str(info->weather, sizeof(info->weather), item, "weather");
    info->temperature = weather_get_num(item, "temperature_float");
    info->humidity = weather_get_num(item, "humidity_float");
    weather_get_str(info->wind_dir, sizeof(info->wind_dir), item, "winddirection");
    weather_get_str(info->wind_scale, sizeof(info->wind_scale), item, "windpower");
    weather_get_str(info->update_time, sizeof(info->update_time), item, "reporttime");

    cJSON_Delete(root);
    ESP_LOGI(TAG, "weather: %s %.1f℃", info->weather, info->temperature);
    return ESP_OK;
}
