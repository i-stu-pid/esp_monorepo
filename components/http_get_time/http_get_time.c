/** @file http_get_time.c @brief 通过 HTTP 获取网络时间 (多接口自动切换)。 */
//------------------------------------说明------------------------------------
// 通过 HTTP 获取网络时间
// 依次尝试多个免费公共接口, 单个接口失败自动切换下一个, 直至成功或全部失败
//
// 注意事项:
// - 各接口返回的时间戳统一按配置时区转换为本地时间
// - 接口0返回的日期字串本身已是本地时间, 组件直接解析 (默认时区为中国标准时间)

//------------------------------------引用------------------------------------
#include "http_get_time.h"
#include "io_http_client.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#include "cJSON.h"
#include "esp_log.h"

//------------------------------------宏定义------------------------------------
// 时区字符串最大长度
#define HTTP_GET_TIME_TZ_LEN (16)

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 接口描述
typedef struct
{
    const char *url;    // 接口地址
    bool is_json;       // =true, json 解析; =false, 文本解析
    const char *prefix; // json 外层键名 (=NULL, 根对象); 文本前缀 (=NULL, 无前缀)
    const char *item;   // json 键名 (=NULL, 文本解析)
} http_time_provider_t;

//------------------------------------本地全局变量------------------------------------
// 组件标记
static const char *TAG = "http_get_time";

// 时区 (默认中国标准时间)
static char s_tz[HTTP_GET_TIME_TZ_LEN] = HTTP_GET_TIME_DEFAULT_TZ;
static bool s_tz_applied = false;

// 接口列表 (按顺序依次尝试)
static const http_time_provider_t s_providers[] = {
    // 格式: {"sysTime1":"20250311184504", ...} (14位日期字串)
    {.url = "http://quan.suning.com/getSysTime.do", .is_json = true, .prefix = NULL, .item = "sysTime1"},
    // 格式: {"currentTime":1746115979738, ...} (13位时间戳)
    {.url = "https://f.m.suning.com/api/ct.do", .is_json = true, .prefix = NULL, .item = "currentTime"},
    // 格式: QZOutputJson={"t":1746116875, ...} (10位时间戳, json 前有文本前缀, 底层已处理)
    {.url = "https://vv.video.qq.com/checktime?otype=json", .is_json = true, .prefix = NULL, .item = "t"},
    // 格式: {"server_time":1746161577563} (13位时间戳)
    {.url = "https://api.pinduoduo.com/api/server/_stm", .is_json = true, .prefix = NULL, .item = "server_time"},
    // 格式: var servertime=1746161785 (10位时间戳, 文本前缀)
    {.url = "https://tptm.hd.mi.com/gettimestamp", .is_json = false, .prefix = "var servertime=", .item = NULL},
    // 格式: {"data":{"nowTime":1746161868972}, ...} (13位时间戳, 嵌套对象)
    {.url = "http://mshopact.vivo.com.cn/tool/config", .is_json = true, .prefix = "data", .item = "nowTime"},
    // 格式: 1746161955552 (13位时间戳, 纯文本)
    {.url = "https://ip.ddnspod.com/timestamp", .is_json = false, .prefix = NULL, .item = NULL},
    // 格式: var timeStamp = 1746165176; (10位时间戳, 文本前缀)
    {.url = "https://book.meizu.com/gettime.js", .is_json = false, .prefix = "var timeStamp = ", .item = NULL},
};

//------------------------------------声明------------------------------------
// 应用时区 (设置 TZ 环境变量并刷新)
static void apply_tz(void);

// 时间戳转时间 (10位/13位)
// timestamp: [in] 时间戳
// time: [out] 时间信息 (struct tm)
// return: =true, 成功
static bool timestamp_to_tm(int64_t timestamp, struct tm *time);

// 日期字串转时间 (格式 "YYYYMMDDhhmmss")
// s: [in] 日期字串
// time: [out] 时间信息 (struct tm)
// return: =true, 成功
static bool date_str_to_tm(const char *s, struct tm *time);

// 从单个接口获取并解析时间
// p: [in] 接口描述
// time: [out] 时间信息 (struct tm)
// return: =ESP_OK, 成功
static esp_err_t fetch_time(const http_time_provider_t *p, struct tm *time);

//------------------------------------函数------------------------------------
// 获取网络时间 (详见 .h)
esp_err_t http_get_time(struct tm *time)
{
    // 参数检查
    if (time == NULL)
    {
        ESP_LOGE(TAG, "invalid arg (time=NULL)");
        return ESP_ERR_INVALID_ARG;
    }
    memset(time, 0, sizeof(struct tm));

    // 应用时区
    apply_tz();

    // 依次尝试每个接口
    for (size_t i = 0; i < (sizeof(s_providers) / sizeof(s_providers[0])); i++)
    {
        if (fetch_time(&s_providers[i], time) == ESP_OK)
        {
            ESP_LOGI(TAG, "time: %04d-%02d-%02d %02d:%02d:%02d (%s)",
                     time->tm_year + 1900, time->tm_mon + 1, time->tm_mday,
                     time->tm_hour, time->tm_min, time->tm_sec,
                     s_providers[i].url);
            return ESP_OK;
        }
    }

    ESP_LOGE(TAG, "all providers fail");
    return ESP_FAIL;
}

// 设置时区 (详见 .h)
esp_err_t http_get_time_set_tz(const char *tz)
{
    if ((tz == NULL) || (strlen(tz) == 0) || (strlen(tz) >= HTTP_GET_TIME_TZ_LEN))
    {
        ESP_LOGE(TAG, "invalid tz");
        return ESP_ERR_INVALID_ARG;
    }

    strncpy(s_tz, tz, HTTP_GET_TIME_TZ_LEN - 1);
    s_tz[HTTP_GET_TIME_TZ_LEN - 1] = '\0';
    s_tz_applied = false; // 下次获取时间时重新应用
    return ESP_OK;
}

// 应用时区
static void apply_tz(void)
{
    if (s_tz_applied)
    {
        return;
    }
    setenv("TZ", s_tz, 1);
    tzset();
    s_tz_applied = true;
}

// 时间戳转时间 (10位/13位)
static bool timestamp_to_tm(int64_t timestamp, struct tm *time)
{
    int64_t sec = 0;

    // 判断时间戳位数
    if (timestamp >= 1000000000000LL) // 13位 -> 毫秒
    {
        sec = timestamp / 1000;
    }
    else if (timestamp >= 1000000000LL) // 10位 -> 秒
    {
        sec = timestamp;
    }
    else // 格式不对
    {
        ESP_LOGW(TAG, "invalid timestamp %lld", timestamp);
        return false;
    }

    // 转为本地时间结构体
    time_t tsec = (time_t)sec;
    if (localtime_r(&tsec, time) == NULL)
    {
        ESP_LOGW(TAG, "localtime_r fail");
        return false;
    }
    return true;
}

// 日期字串转时间 (格式 "YYYYMMDDhhmmss")
static bool date_str_to_tm(const char *s, struct tm *time)
{
    if ((s == NULL) || (strlen(s) < 14))
    {
        return false;
    }

    // 逐位解析 (仅接受数字)
    int v[14];
    for (int i = 0; i < 14; i++)
    {
        if ((s[i] < '0') || (s[i] > '9'))
        {
            return false;
        }
        v[i] = s[i] - '0';
    }

    int year = (v[0] * 1000) + (v[1] * 100) + (v[2] * 10) + v[3];
    int mon = (v[4] * 10) + v[5];
    int mday = (v[6] * 10) + v[7];
    int hour = (v[8] * 10) + v[9];
    int min = (v[10] * 10) + v[11];
    int sec = (v[12] * 10) + v[13];

    // 基本范围校验
    if ((mon < 1) || (mon > 12) || (mday < 1) || (mday > 31) ||
        (hour > 23) || (min > 59) || (sec > 59))
    {
        return false;
    }

    // 填充结果 (struct tm 约定: 年从1900起, 月从0起)
    time->tm_year = year - 1900;
    time->tm_mon = mon - 1;
    time->tm_mday = mday;
    time->tm_hour = hour;
    time->tm_min = min;
    time->tm_sec = sec;
    time->tm_wday = 0;   // 未计算
    time->tm_yday = 0;   // 未计算
    time->tm_isdst = 0;  // 未计算
    return true;
}

// 从单个接口获取并解析时间
static esp_err_t fetch_time(const http_time_provider_t *p, struct tm *time)
{
    esp_err_t err = ESP_FAIL;
    char *buf = NULL;
    cJSON *root = NULL;

    // 获取数据 (底层已处理连接/读取/可选 json 解析)
    esp_http_client_config_t cfg = {
        .url = p->url,             // 访问地址
        .method = HTTP_METHOD_GET, // get 方法
    };
    int status = io_http_client_recv(&cfg, &buf, &root);
    if ((status < 200) || (status >= 300))
    {
        ESP_LOGW(TAG, "http fail %d (%s)", status, p->url);
        goto out;
    }

    // json 解析
    if (p->is_json)
    {
        cJSON *obj = root;
        if (obj == NULL)
        {
            goto out;
        }
        if (p->prefix != NULL)
        {
            obj = cJSON_GetObjectItem(obj, p->prefix);
            if (obj == NULL)
            {
                goto out;
            }
        }
        cJSON *item = cJSON_GetObjectItem(obj, p->item);
        if (item == NULL)
        {
            goto out;
        }

        // 数值 -> 时间戳; 字串 -> 日期字串
        if (cJSON_IsNumber(item))
        {
            err = timestamp_to_tm((int64_t)item->valuedouble, time) ? ESP_OK : ESP_FAIL;
        }
        else if (cJSON_IsString(item))
        {
            err = date_str_to_tm(item->valuestring, time) ? ESP_OK : ESP_FAIL;
        }
    }
    // 文本解析
    else
    {
        const char *s = buf;
        if (p->prefix != NULL)
        {
            s = strstr(buf, p->prefix);
            if (s == NULL)
            {
                goto out;
            }
            s += strlen(p->prefix);
        }
        err = timestamp_to_tm((int64_t)atoll(s), time) ? ESP_OK : ESP_FAIL;
    }

out:
    // 释放
    if (root != NULL)
    {
        cJSON_Delete(root);
    }
    free(buf);
    return err;
}
