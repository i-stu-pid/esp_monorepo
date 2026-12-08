/** @file io_time.c @brief 实现 SNTP 客户端、时区设置和系统时间查询。 */
//------------------------------------说明------------------------------------
// SNTP 时间同步 (可独立导入组件)
// 启动 SNTP 客户端 + 设置时区 (CST-8), 提供 时间是否有效 / 当前时间 接口
//
// 注意事项:
// - 需先联网 (wifi/以太网), SNTP 才能从 NTP 服务器获取时间

//------------------------------------引用------------------------------------
#include "io_time.h"

#include <stdlib.h>

#include "esp_netif_sntp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

//------------------------------------宏定义------------------------------------
// 默认重试次数
#define IO_TIME_RETRY_MAX_DEFAULT (10)

//------------------------------------全局变量------------------------------------
static const char *TAG = "io_time";
static struct
{
    uint8_t valid; // 有效性
} self = {0};

//------------------------------------函数------------------------------------
// 初始化并启动
static void sntp_init(const char *tz)
{
    // 初始化并启动
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(4, {});
    cfg.servers[0] = "ntp1.aliyun.com"; // 阿里云
    cfg.servers[1] = "210.72.145.44";   // 国家授时中心
    cfg.servers[2] = "ntp.ntsc.ac.cn";  // 中科院授时中心
    cfg.servers[3] = "pool.ntp.org";    // NTP池
    esp_netif_sntp_init(&cfg);

    // 时区
    setenv("TZ", tz ? tz : "CST-8", 1);
    tzset();
}

// 等待获取
// retry_max: [in] 最大重试次数
// return: =ESP_OK, 成功; =ESP_FAIL, 失败
static esp_err_t wait_sync(uint8_t retry_max)
{
    int retry = 0;
    while ((esp_netif_sntp_sync_wait(pdMS_TO_TICKS(2000)) != ESP_OK) && (++retry < retry_max))
    {
        ESP_LOGI(TAG, "Waiting for system time to be set... (%d/%d)", retry, retry_max);
    }
    if (retry == retry_max)
    {
        return ESP_FAIL;
    }
    return ESP_OK;
}

// 取消初始化
static inline void sntp_deinit(void)
{
    esp_netif_sntp_deinit();
}

// 启动 SNTP 校时 + 设置时区 (详见 .h)
esp_err_t io_time_sntp(const char *tz, uint8_t retry_max)
{
    if (retry_max == 0)
    {
        retry_max = IO_TIME_RETRY_MAX_DEFAULT;
    }

    // 校时
    sntp_init(tz);
    esp_err_t ret = wait_sync(retry_max);
    sntp_deinit();

    // 结果
    if (ret == ESP_OK)
    {
        self.valid = true;
        io_time_now_print();
    }
    else
    {
        self.valid = false;
        ESP_LOGE(TAG, "sntp fail");
    }
    return ret;
}

// 时间是否有效
bool io_time_is_valid(void)
{
    return self.valid;
}

// 当前时间 (本地时间)
void io_time_now(struct tm *timeinfo)
{
    time_t now;
    time(&now);
    localtime_r(&now, timeinfo);
}

// 打印时间
void io_time_now_print(void)
{
    // 当前时间
    struct tm timeinfo;
    io_time_now(&timeinfo);

    // 格式化时间字符串
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &timeinfo);
    ESP_LOGI(TAG, "time now: %s", buf);
}
