/** @file http_get_ip.c @brief 通过 HTTP 获取公网 IPv4 地址 (多接口自动切换)。 */
//------------------------------------说明------------------------------------
// 通过 HTTP 获取公网 IPv4 地址
// 依次尝试多个免费公共接口, 单个接口失败自动切换下一个, 直至成功或全部失败
//
// 注意事项:
// - 调用前需确保网络已连接
// - 各接口为免费公共接口, 可能失效, 组件会自动切换

//------------------------------------引用------------------------------------
#include "http_get_ip.h"
#include "io_http_client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "cJSON.h"
#include "esp_log.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 接口描述
typedef struct
{
    const char *url;    // 接口地址
    bool is_json;       // =true, json 解析; =false, 文本解析
    const char *prefix; // json 外层键名 (=NULL, 根对象)
    const char *item;   // json 键名
} http_ip_provider_t;

//------------------------------------本地全局变量------------------------------------
// 组件标记
static const char *TAG = "http_get_ip";

// 接口列表 (按顺序依次尝试)
static const http_ip_provider_t s_providers[] = {
    // 格式: {"ip":"1.2.3.4"}
    {.url = "http://api.ipify.cn?format=json", .is_json = true, .prefix = NULL, .item = "ip"},
    // 格式: {"code":0,"data":{"ip":"1.2.3.4",...}}
    {.url = "https://openapi.lddgo.net/base/gtool/api/v1/GetIp", .is_json = true, .prefix = "data", .item = "ip"},
    // 格式: {"success":true,"data":"1.2.3.4"}
    {.url = "https://www.ipplus360.com/getIP", .is_json = true, .prefix = NULL, .item = "data"},
    // 格式: QZOutputJson={"ip":"1.2.3.4",...} (json 前有文本前缀, 底层已处理)
    {.url = "https://vv.video.qq.com/checktime?otype=json", .is_json = true, .prefix = NULL, .item = "ip"},
    // 格式: {"ip":"1.2.3.4"}
    {.url = "http://jsonip.com", .is_json = true, .prefix = NULL, .item = "ip"},
    // 格式: {"ip":"1.2.3.4"}
    {.url = "https://api64.ipify.org?format=json", .is_json = true, .prefix = NULL, .item = "ip"},
    // 格式: 1.2.3.4
    {.url = "https://api.ip.sb/ip", .is_json = false, .prefix = NULL, .item = NULL},
};

//------------------------------------声明------------------------------------
// 校验并提取 IPv4 地址
// src: [in] 源文本 (=NULL, 失败)
// ip: [out] 输出缓冲区
// len: [in] 输出缓冲区长度
// return: =true, 提取成功
static bool extract_ipv4(const char *src, char *ip, size_t len);

// 从单个接口获取并解析 ip
// p: [in] 接口描述
// ip: [out] 输出缓冲区
// len: [in] 输出缓冲区长度
// return: =ESP_OK, 成功
static esp_err_t fetch_ip(const http_ip_provider_t *p, char *ip, size_t len);

//------------------------------------函数------------------------------------
// 获取公网 IPv4 地址 (详见 .h)
esp_err_t http_get_ip(char *ip, size_t len)
{
    // 参数检查
    if ((ip == NULL) || (len < HTTP_GET_IP_MAX_LEN))
    {
        ESP_LOGE(TAG, "invalid arg (ip=%p len=%u)", ip, (unsigned)len);
        return ESP_ERR_INVALID_ARG;
    }
    ip[0] = '\0';

    // 依次尝试每个接口
    for (size_t i = 0; i < (sizeof(s_providers) / sizeof(s_providers[0])); i++)
    {
        if (fetch_ip(&s_providers[i], ip, len) == ESP_OK)
        {
            ESP_LOGI(TAG, "public ip: %s (%s)", ip, s_providers[i].url);
            return ESP_OK;
        }
    }

    ESP_LOGE(TAG, "all providers fail");
    return ESP_FAIL;
}

// 从单个接口获取并解析 ip
static esp_err_t fetch_ip(const http_ip_provider_t *p, char *ip, size_t len)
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
        if ((item == NULL) || !cJSON_IsString(item))
        {
            goto out;
        }
        if (extract_ipv4(item->valuestring, ip, len))
        {
            err = ESP_OK;
        }
    }
    // 文本解析
    else
    {
        if (extract_ipv4(buf, ip, len))
        {
            err = ESP_OK;
        }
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

// 校验并提取 IPv4 地址
static bool extract_ipv4(const char *src, char *ip, size_t len)
{
    if (src == NULL)
    {
        return false;
    }

    // 跳过前导空白
    while ((*src == ' ') || (*src == '\t') || (*src == '\r') || (*src == '\n'))
    {
        src++;
    }

    // 逐字符解析, 只接受数字和点, 遇到其他字符结束
    int octets[4] = {0};
    int octet = -1; // 当前段数值, = -1 表示未开始
    int cnt = 0;    // 已解析段数
    for (; *src != '\0'; src++)
    {
        char c = *src;
        if ((c >= '0') && (c <= '9'))
        {
            if (octet < 0)
            {
                octet = 0;
            }
            octet = (octet * 10) + (c - '0');
            if (octet > 255) // 段溢出
            {
                return false;
            }
        }
        else if (c == '.')
        {
            if ((octet < 0) || (cnt >= 4)) // 空段或段过多
            {
                return false;
            }
            octets[cnt++] = octet;
            octet = -1;
        }
        else
        {
            break; // 非 ip 字符, 结束提取
        }
    }

    // 收尾最后一段
    if ((octet < 0) || (cnt >= 4))
    {
        return false;
    }
    octets[cnt++] = octet;
    if (cnt != 4) // 必须是 4 段
    {
        return false;
    }

    // 格式化输出
    int w = snprintf(ip, len, "%d.%d.%d.%d", octets[0], octets[1], octets[2], octets[3]);
    return (w > 0) && ((size_t)w < len);
}
