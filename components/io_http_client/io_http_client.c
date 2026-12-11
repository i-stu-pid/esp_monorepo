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
#include <stdbool.h>

#include "esp_log.h"
#include "esp_crt_bundle.h"

#include "zlib.h"

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_http_client";

// 回调上下文: 用于在 HTTP_EVENT_ON_HEADER 中携带 Content-Encoding 判断结果
typedef struct
{
    bool is_gzip; // 响应是否为 gzip 压缩
} io_http_ctx_t;

// HTTP 事件回调: 捕获 Content-Encoding 头, 供外层判断是否需要 gzip 解压
static esp_err_t io_http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_HEADER)
    {
        io_http_ctx_t *ctx = (io_http_ctx_t *)evt->user_data;
        if (ctx && evt->header_key && evt->header_value &&
            (strcasecmp(evt->header_key, "Content-Encoding") == 0) &&
            strstr(evt->header_value, "gzip"))
        {
            ctx->is_gzip = true;
        }
    }
    return ESP_OK;
}

//------------------------------------函数------------------------------------
// 开启客户端 (详见 .h)
esp_http_client_handle_t io_http_client_open(esp_http_client_config_t *cfg, uint32_t *p_len)
{
    // HTTPS 且未配置证书校验时, 默认启用证书包校验
    if (cfg && cfg->url && (strncmp(cfg->url, "https://", 8) == 0) &&
        (cfg->crt_bundle_attach == NULL) && (cfg->cert_pem == NULL) &&
        (cfg->client_cert_pem == NULL) && !cfg->use_global_ca_store)
    {
        cfg->crt_bundle_attach = esp_crt_bundle_attach;
    }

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

// gzip 解压: 将 input 长度 in_len 的 gzip 数据解压到 *p_out (malloc 返回, 调用方释放)
// 输出长度写入 *p_out_len; 失败返回 NULL (内部已释放 *p_out)
static char *gzip_decompress(const char *input, uint32_t in_len, uint32_t *p_out_len)
{
    z_stream strm = {0};
    // 16 + MAX_WBITS = 自动识别 gzip 头
    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK)
    {
        ESP_LOGE(TAG, "inflateInit2 fail");
        return NULL;
    }

    strm.next_in = (Bytef *)input;
    strm.avail_in = in_len;

    uint32_t cap = 512; // 初始输出容量, 按需翻倍
    char *out = malloc(cap);
    if (!out)
    {
        inflateEnd(&strm);
        ESP_LOGE(TAG, "malloc out fail");
        return NULL;
    }

    uint32_t out_len = 0;
    int ret = Z_OK;
    while (ret == Z_OK)
    {
        // 输出空间不足则扩容
        if (out_len + 1 >= cap)
        {
            uint32_t new_cap = cap * 2;
            char *new_out = realloc(out, new_cap);
            if (!new_out)
            {
                free(out);
                inflateEnd(&strm);
                ESP_LOGE(TAG, "realloc out fail");
                return NULL;
            }
            out = new_out;
            cap = new_cap;
        }

        strm.next_out = (Bytef *)(out + out_len);
        strm.avail_out = cap - out_len;
        ret = inflate(&strm, Z_NO_FLUSH);
        out_len = cap - strm.avail_out; // 实际写入长度
    }

    inflateEnd(&strm);

    if (ret != Z_STREAM_END) // 未到达流结束, 解压失败
    {
        ESP_LOGE(TAG, "inflate fail ret=%d", ret);
        free(out);
        return NULL;
    }

    out[out_len] = '\0'; // 保证字符串结尾
    *p_out_len = out_len;
    return out;
}

// 获取网页数据 (详见 .h)
int io_http_client_recv(esp_http_client_config_t *cfg, char **p_buffer, cJSON **p_root)
{
    ESP_LOGI(TAG, "get from url %s", cfg->url);

    // 注入事件回调以捕获 Content-Encoding (esp_http_client_get_header 在手动 read 模式下取不到)
    io_http_ctx_t ctx = {.is_gzip = false};
    cfg->event_handler = io_http_event_handler;
    cfg->user_data = &ctx;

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
    bool is_gzip = ctx.is_gzip;                         // 事件回调捕获的 gzip 标志
    io_http_client_close(client);                       // 关闭连接
    buffer[read_len] = '\0';

    // 内容长度已知但未读取到数据 → 读取失败
    if (content_len > 0 && read_len == 0)
    {
        ESP_LOGE(TAG, "read fail (status %d)", code);
        free(buffer);
        return -3;
    }

    // gzip 解压: 服务器返回压缩二进制, 需先解压为明文再解析
    // 双保险: 事件回调标志 + gzip 魔数 (0x1f 0x8b) 兜底检测
    bool gzip_magic = (read_len >= 2) && ((unsigned char)buffer[0] == 0x1F) &&
                      ((unsigned char)buffer[1] == 0x8B);
    if (is_gzip || gzip_magic)
    {
        uint32_t out_len = 0;
        char *plain = gzip_decompress(buffer, read_len, &out_len);
        free(buffer); // 原始压缩数据不再需要
        if (!plain)
        {
            ESP_LOGE(TAG, "gzip decompress fail");
            return -5;
        }
        buffer = plain;
        read_len = out_len;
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
        else
        {
#ifdef CONIFG_IO_HTTP_CLIENT_DEBUG_PRINT_JSON
            char *json_str = cJSON_PrintUnformatted(root);
            ESP_LOGI(TAG, "%s", json_str);
            cJSON_free(json_str);
#endif // CONIFG_IO_HTTP_CLIENT_DEBUG_PRINT_JSON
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
