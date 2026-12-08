/** @file io_http_client.c @brief 实现 HTTP 客户端连接、响应读取和 JSON 解析。 */
//------------------------------------说明------------------------------------
// esp32 http 客户端封装 (可独立导入组件), 开启客户端获取网页数据
//
// 注意事项:
// - p_buffer / p_root 传 NULL 表示不需要该输出, 传非 NULL 时需自行释放

//------------------------------------引用------------------------------------
#include "io_http_client.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_http_client";

//------------------------------------函数------------------------------------
// 开启客户端 (详见 .h)
esp_http_client_handle_t io_http_client_open(esp_http_client_config_t *cfg, uint32_t *p_len)
{
    // 创建客户端实例
    esp_http_client_handle_t client = esp_http_client_init(cfg);
    if (!client)
    {
        ESP_LOGE(TAG, "client init fail");
        return NULL;
    }

    // 建立连接 (写入所有标头字符串到服务器)
    if (esp_http_client_open(client, 0) != ESP_OK)
    {
        ESP_LOGE(TAG, "open fail");
        esp_http_client_cleanup(client); // 释放资源
        return NULL;
    }

    // 读取目标主机的返回内容的协议头
    int64_t content_len = esp_http_client_fetch_headers(client);
    if (content_len < 0)
    {
        ESP_LOGE(TAG, "fetch headers fail");
        esp_http_client_cleanup(client); // 释放资源
        return NULL;
    }
    if (p_len)
    {
        *p_len = (uint32_t)content_len;
    }
    return client;
}

// 关闭客户端 (详见 .h)
void io_http_client_close(esp_http_client_handle_t client)
{
    esp_http_client_close(client);   // 关闭连接 (仍保持资源)
    esp_http_client_cleanup(client); // 释放资源
}

// 获取网页数据 (详见 .h)
int io_http_client_recv(esp_http_client_config_t *cfg, char **p_buffer, cJSON **p_root)
{
    ESP_LOGI(TAG, "get from url %s", cfg->url);

    // 打开客户端
    uint32_t content_len = 0;
    esp_http_client_handle_t client = io_http_client_open(cfg, &content_len);
    if (!client)
    {
        return -1;
    }

    // 申请缓存 (内容长度未知时从 256 起步, 按需扩容)
    uint32_t cap = content_len ? (content_len + 1) : 256;
    char *buffer = malloc(cap);
    if (!buffer)
    {
        ESP_LOGE(TAG, "malloc fail");
        io_http_client_close(client);
        return -2;
    }

    // 循环读取完整响应体
    uint32_t read_len = 0;
    while (1)
    {
        if (read_len + 1 >= cap) // 扩容
        {
            uint32_t new_cap = cap * 2;
            char *new_buf = realloc(buffer, new_cap);
            if (!new_buf)
            {
                ESP_LOGE(TAG, "realloc fail");
                free(buffer);
                io_http_client_close(client);
                return -2;
            }
            buffer = new_buf;
            cap = new_cap;
        }
        int r = esp_http_client_read(client, buffer + read_len, cap - read_len - 1);
        if (r <= 0)
        {
            break;
        }
        read_len += r;
    }
    int code = esp_http_client_get_status_code(client); // 状态码
    io_http_client_close(client);                       // 关闭连接
    buffer[read_len] = '\0';

    // 内容长度已知但未读取到数据 → 读取失败
    if (content_len > 0 && read_len == 0)
    {
        ESP_LOGE(TAG, "read fail (status %d)", code);
        free(buffer);
        return -3;
    }

    // json解析
    if (p_root)
    {
        char *p_json_start = strchr(buffer, '{'); // 起始位置
        if (!p_json_start)
        {
            ESP_LOGW(TAG, "maybe not json");
            p_json_start = buffer; // 重置
        }
        *p_root = cJSON_Parse(p_json_start);
        if (!(*p_root))
        {
            ESP_LOGE(TAG, "parse json fail");
        }
    }

    if (p_buffer)
    {
        *p_buffer = buffer;
    }
    else
    {
        free(buffer);
        // 只需要json但解析失败
        if (p_root && !(*p_root))
        {
            return -4;
        }
    }

    // 成功: 返回 HTTP 状态码 (200/404/500 等), 由调用方判断是否 2xx
    return code;
}
