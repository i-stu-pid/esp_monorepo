/** @file weather.h @brief 天气组件公共定义与各运营商获取接口。 */
#ifndef _WEATHER_H_
#define _WEATHER_H_

//------------------------------------说明------------------------------------
// 实时天气组件, 支持 3 家运营商:
//   - 高德天气 (weather_gaode_get)
//   - 心知天气 (weather_xinzhi_get / weather_xinzhi_get_daily 多日预报)
//   - 和风天气 (weather_hefeng_get)
// 各运营商为独立 .c 文件实现, 共享统一的 weather_info_t, 便于针对性修改/扩展
//
// 使用方法:
//   weather_info_t info;
//   weather_hefeng_config_t cfg = { .api_key = "...", .api_host = "...", .city = "北京市" };
//   if (weather_hefeng_get(&cfg, &info) == ESP_OK) { ... }
//
// 注意事项:
// - 需在调用前确保网络已连接 (WiFi / 以太网)
// - 各函数为同步阻塞调用, 建议在任务中调用

//------------------------------------引用------------------------------------
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

//------------------------------------宏定义------------------------------------
// 多日预报最大天数 (心知天气免费版最多 3 天)
#define WEATHER_DAILY_MAX_COUNT (3)

//------------------------------------枚举------------------------------------
// 运营商类型
typedef enum
{
    WEATHER_TYPE_GAODE = 0, // 高德天气
    WEATHER_TYPE_XINZHI,    // 心知天气
    WEATHER_TYPE_HEFENG,    // 和风天气
} weather_type_t;

//------------------------------------结构体------------------------------------
// 天气信息 (固定大小字符数组, 无需堆内存/手动释放)
typedef struct
{
    char weather[32];     // 天气现象 (如 "晴" / "多云")
    float temperature;    // 温度 (℃)
    float feels_like;     // 体感温度 (℃)
    float humidity;       // 湿度 (%)
    char wind_dir[16];    // 风向 (如 "东北风")
    char wind_scale[8];   // 风力等级 (如 "≤3" / "3-4")
    float wind_speed;     // 风速 (km/h)
    float precip;         // 降水量 (mm)
    float pressure;       // 气压 (hPa)
    float visibility;     // 能见度 (km)
    float cloud;          // 云量 (%)
    float dew_point;      // 露点温度 (℃)
    char update_time[32]; // 更新时间
} weather_info_t;

// 每日天气预报 (单日)
typedef struct
{
    char date[11];           // 日期 (YYYY-MM-DD)
    char text_day[24];       // 白天天气现象
    char text_night[24];     // 晚间天气现象
    char high[8];            // 最高温度 (℃)
    char low[8];             // 最低温度 (℃)
    char wind_direction[16]; // 风向
    char wind_scale[8];      // 风力等级
} weather_daily_t;

// 高德配置
typedef struct
{
    const char *api_key; // 高德开放平台 web服务 key (必填)
    const char *city;    // 城市名 (必填, 如 "北京市" / "北京")
} weather_gaode_config_t;

// 心知配置
typedef struct
{
    const char *api_key;  // 心知天气 key (必填)
    const char *location; // 位置 (必填, 城市名/拼音/经纬度/ip)
} weather_xinzhi_config_t;

// 和风配置
typedef struct
{
    const char *api_key;  // 和风天气 key (必填)
    const char *api_host; // 和风天气 API host (必填, 如 "devapi.qweather.com")
    const char *city;     // 城市名 (必填, 如 "北京市" / "北京")
} weather_hefeng_config_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 获取实时天气 (高德)
// cfg: [in] 配置
// info: [out] 天气信息
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t weather_gaode_get(const weather_gaode_config_t *cfg, weather_info_t *info);

// 获取实时天气 (心知)
// cfg: [in] 配置
// info: [out] 天气信息
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t weather_xinzhi_get(const weather_xinzhi_config_t *cfg, weather_info_t *info);

// 获取心知天气多日预报 (今天/明天/后天)
// cfg: [in] 配置
// daily: [out] 每日预报数组 (调用方提供, 长度 >= count)
// count: [in] 天数 (1~WEATHER_DAILY_MAX_COUNT)
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t weather_xinzhi_get_daily(const weather_xinzhi_config_t *cfg, weather_daily_t *daily, uint8_t count);

// 获取实时天气 (和风)
// cfg: [in] 配置
// info: [out] 天气信息
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t weather_hefeng_get(const weather_hefeng_config_t *cfg, weather_info_t *info);

#endif //_WEATHER_H_
