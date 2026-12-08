/** @file weather_xinzhi.c @brief 心知天气 (Seniverse) 实时天气解析。 */
//------------------------------------说明------------------------------------
// 心知天气 (Seniverse) 实时天气解析
// 通过心知天气 API 获取实时天气
//
// 注意事项:
// - 返回的 "results" 数组取第 0 项解析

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
static const char *TAG = "weather_xinzhi";

//------------------------------------函数------------------------------------
// 获取实时天气 (详见 .h)
esp_err_t weather_xinzhi_get(const weather_xinzhi_config_t *cfg, weather_info_t *info)
{
    // 参数检查
    if ((cfg == NULL) || (cfg->api_key == NULL) || (cfg->location == NULL) || (info == NULL))
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }
    memset(info, 0, sizeof(weather_info_t));

    // url 编码位置
    char enc_loc[64];
    if (weather_url_encode(enc_loc, cfg->location, sizeof(enc_loc)) != ESP_OK)
    {
        ESP_LOGE(TAG, "url encode fail");
        return ESP_FAIL;
    }

    // 组装 url
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.seniverse.com/v3/weather/now.json?key=%s&location=%s&language=zh-Hans&unit=c",
             cfg->api_key, enc_loc);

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

    // 解析 results[0]
    cJSON *results = cJSON_GetObjectItem(root, "results");
    cJSON *item = ((results != NULL) && cJSON_IsArray(results)) ? cJSON_GetArrayItem(results, 0) : NULL;
    if (item == NULL)
    {
        ESP_LOGE(TAG, "parse results fail");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 当前天气
    cJSON *now = cJSON_GetObjectItem(item, "now");
    if (now != NULL)
    {
        weather_get_str(info->weather, sizeof(info->weather), now, "text");
        info->temperature = weather_get_num(now, "temperature");
    }
    weather_get_str(info->update_time, sizeof(info->update_time), item, "last_update");

    cJSON_Delete(root);
    ESP_LOGI(TAG, "weather: %s %.1f℃", info->weather, info->temperature);
    return ESP_OK;
}

// 获取心知天气多日预报 (详见 .h)
esp_err_t weather_xinzhi_get_daily(const weather_xinzhi_config_t *cfg, weather_daily_t *daily, uint8_t count)
{
    // 参数检查
    if ((cfg == NULL) || (cfg->api_key == NULL) || (cfg->location == NULL) ||
        (daily == NULL) || (count == 0) || (count > WEATHER_DAILY_MAX_COUNT))
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }
    memset(daily, 0, sizeof(weather_daily_t) * count);

    // url 编码位置
    char enc_loc[64];
    if (weather_url_encode(enc_loc, cfg->location, sizeof(enc_loc)) != ESP_OK)
    {
        ESP_LOGE(TAG, "url encode fail");
        return ESP_FAIL;
    }

    // 组装 url
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.seniverse.com/v3/weather/daily.json?key=%s&location=%s&language=zh-Hans&unit=c&start=0&days=%u",
             cfg->api_key, enc_loc, (unsigned)count);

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

    // 接口返回错误时带有 status_code 字段
    if (cJSON_GetObjectItem(root, "status_code") != NULL)
    {
        ESP_LOGE(TAG, "api status error");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 解析 results[0].daily
    cJSON *results = cJSON_GetObjectItem(root, "results");
    cJSON *item = ((results != NULL) && cJSON_IsArray(results)) ? cJSON_GetArrayItem(results, 0) : NULL;
    cJSON *daily_arr = (item != NULL) ? cJSON_GetObjectItem(item, "daily") : NULL;
    int arr_size = ((daily_arr != NULL) && cJSON_IsArray(daily_arr)) ? cJSON_GetArraySize(daily_arr) : 0;
    if (arr_size <= 0)
    {
        ESP_LOGE(TAG, "parse daily fail");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    // 逐日解析 (不超过请求的天数)
    uint8_t n = ((uint8_t)arr_size < count) ? (uint8_t)arr_size : count;
    for (uint8_t i = 0; i < n; i++)
    {
        cJSON *d = cJSON_GetArrayItem(daily_arr, i);
        if (d == NULL)
        {
            continue;
        }
        weather_get_str(daily[i].date, sizeof(daily[i].date), d, "date");
        weather_get_str(daily[i].text_day, sizeof(daily[i].text_day), d, "text_day");
        weather_get_str(daily[i].text_night, sizeof(daily[i].text_night), d, "text_night");
        weather_get_str(daily[i].high, sizeof(daily[i].high), d, "high");
        weather_get_str(daily[i].low, sizeof(daily[i].low), d, "low");
        weather_get_str(daily[i].wind_direction, sizeof(daily[i].wind_direction), d, "wind_direction");
        weather_get_str(daily[i].wind_scale, sizeof(daily[i].wind_scale), d, "wind_scale");
    }

    cJSON_Delete(root);
    ESP_LOGI(TAG, "daily: %u days", (unsigned)n);
    return ESP_OK;
}
