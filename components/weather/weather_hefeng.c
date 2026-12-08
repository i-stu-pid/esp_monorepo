/** @file weather_hefeng.c @brief 和风天气 (QWeather) 实时天气解析。 */
//------------------------------------说明------------------------------------
// 和风天气 (QWeather) 实时天气解析
// 通过和风天气 API 获取实时天气 (两步: 城市查 location id, 再查实时天气)
//
// 注意事项:
// - 第一步 geo 接口返回的 location 数组取第 0 项的 id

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
static const char *TAG = "weather_hefeng";

//------------------------------------声明------------------------------------
// 查询城市对应的 location id
// cfg: [in] 配置
// id: [out] location id 输出缓冲区
// id_len: [in] 输出缓冲区大小
// return: =ESP_OK, 成功
static esp_err_t get_location_id(const weather_hefeng_config_t *cfg, char *id, size_t id_len);

//------------------------------------函数------------------------------------
// 获取实时天气 (详见 .h)
esp_err_t weather_hefeng_get(const weather_hefeng_config_t *cfg, weather_info_t *info)
{
    // 参数检查
    if ((cfg == NULL) || (cfg->api_key == NULL) || (cfg->api_host == NULL) ||
        (cfg->city == NULL) || (info == NULL))
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }
    memset(info, 0, sizeof(weather_info_t));

    // 查询 location id
    char location_id[32];
    if (get_location_id(cfg, location_id, sizeof(location_id)) != ESP_OK)
    {
        ESP_LOGE(TAG, "get location id fail (%s)", cfg->city);
        return ESP_FAIL;
    }

    // 组装 url
    char url[256];
    snprintf(url, sizeof(url),
             "https://%s/v7/weather/now?location=%s&key=%s",
             cfg->api_host, location_id, cfg->api_key);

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

    // 解析 now
    cJSON *now = cJSON_GetObjectItem(root, "now");
    if (now == NULL)
    {
        ESP_LOGE(TAG, "parse now fail");
        cJSON_Delete(root);
        return ESP_FAIL;
    }

    weather_get_str(info->weather, sizeof(info->weather), now, "text");
    info->temperature = weather_get_num(now, "temp");
    info->feels_like = weather_get_num(now, "feelsLike");
    info->humidity = weather_get_num(now, "humidity");
    weather_get_str(info->wind_dir, sizeof(info->wind_dir), now, "windDir");
    weather_get_str(info->wind_scale, sizeof(info->wind_scale), now, "windScale");
    info->wind_speed = weather_get_num(now, "windSpeed");
    info->precip = weather_get_num(now, "precip");
    info->pressure = weather_get_num(now, "pressure");
    info->visibility = weather_get_num(now, "vis");
    info->cloud = weather_get_num(now, "cloud");
    info->dew_point = weather_get_num(now, "dew");
    weather_get_str(info->update_time, sizeof(info->update_time), root, "updateTime");

    cJSON_Delete(root);
    ESP_LOGI(TAG, "weather: %s %.1f℃", info->weather, info->temperature);
    return ESP_OK;
}

// 查询城市对应的 location id
static esp_err_t get_location_id(const weather_hefeng_config_t *cfg, char *id, size_t id_len)
{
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
             "https://%s/geo/v2/city/lookup?key=%s&location=%s&number=1",
             cfg->api_host, cfg->api_key, enc_city);

    // 请求 + 解析 json
    cJSON *root = NULL;
    esp_http_client_config_t http_cfg = {
        .url = url,                // 访问地址
        .method = HTTP_METHOD_GET, // get 方法
    };
    int status = io_http_client_recv(&http_cfg, NULL, &root);
    if ((status < 200) || (status >= 300) || (root == NULL))
    {
        ESP_LOGE(TAG, "geo http fail %d (%s)", status, url);
        if (root != NULL)
        {
            cJSON_Delete(root);
        }
        return ESP_FAIL;
    }

    // 检查 code 并解析 location[0].id
    cJSON *code = cJSON_GetObjectItem(root, "code");
    cJSON *location = cJSON_GetObjectItem(root, "location");
    cJSON *first = ((location != NULL) && cJSON_IsArray(location)) ? cJSON_GetArrayItem(location, 0) : NULL;
    cJSON *id_item = (first != NULL) ? cJSON_GetObjectItem(first, "id") : NULL;

    esp_err_t err = ESP_FAIL;
    if ((code != NULL) && cJSON_IsString(code) && (strcmp(code->valuestring, "200") == 0) &&
        (id_item != NULL) && cJSON_IsString(id_item))
    {
        strlcpy(id, id_item->valuestring, id_len);
        err = ESP_OK;
    }

    cJSON_Delete(root);
    return err;
}
