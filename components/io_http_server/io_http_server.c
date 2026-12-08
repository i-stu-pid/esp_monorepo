/** @file io_http_server.c @brief 实现 HTTP 服务启停、URI 注册和请求体接收。 */
//------------------------------------说明------------------------------------
// esp32 http 服务器封装 (可独立导入组件): 开启服务器, 注册 uri, 构建网页
//
// 注意事项:
// - 启动成功后, 需手动调用 io_http_server_stop() 关闭服务器
// - 强制门户 (captive_portal_en=true) 依赖 esp-captive-portal 组件, 服务器关闭后自动停止

//------------------------------------引用------------------------------------
#include "io_http_server.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "captive_portal.h"

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_http_server";

//------------------------------------函数------------------------------------
// 启动http服务器 (详见 .h)
esp_err_t io_http_server_start(io_http_server_config_t *cfg, httpd_handle_t *server)
{
    if (!cfg || !server)
    {
        return ESP_ERR_INVALID_ARG;
    }
    httpd_config_t *base = cfg->base;

    // 强制门户配置 (匹配各类探测请求路径)
    if (cfg->captive_portal_en)
    {
        base->uri_match_fn = httpd_uri_match_wildcard;
    }

    // uri上限
    base->max_uri_handlers = cfg->uri_cnt;

    // httpd启动
    ESP_LOGD(TAG, "port %d, udp %d, stack %d", base->server_port, base->ctrl_port, base->stack_size);
    esp_err_t ret = httpd_start(server, base);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "start fail (%s)", esp_err_to_name(ret));
        return ret;
    }

    // uri配置
    for (uint8_t i = 0; i < cfg->uri_cnt; ++i)
    {
        ret = httpd_register_uri_handler(*server, &(cfg->uris[i]));
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "uri fail (%s)", esp_err_to_name(ret));
            httpd_stop(*server);
            *server = NULL;
            return ret;
        }
    }

    // 激活强制门户功能 (服务器关闭后自动停止, 无需手动停止)
    if (cfg->captive_portal_en)
    {
        captive_portal_register(*server, NULL);
    }

    ESP_LOGI(TAG, "running, port %d", base->server_port);
    return ESP_OK;
}

// 关闭http服务器 (详见 .h)
esp_err_t io_http_server_stop(httpd_handle_t server)
{
    if (!server)
    {
        ESP_LOGW(TAG, "already close");
        return ESP_OK;
    }
    esp_err_t ret = httpd_stop(server);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "stop fail (%s)", esp_err_to_name(ret));
    }
    return ret;
}

// 接收数据预处理 (详见 .h)
int io_http_server_recv(httpd_req_t *req, char **p_buffer, cJSON **p_root)
{
    size_t content_len = req->content_len;
    size_t cap = content_len ? (content_len + 1) : 256;
    char *buffer = malloc(cap);
    if (!buffer)
    {
        ESP_LOGE(TAG, "malloc fail");
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Malloc fail");
        return -1;
    }

    // 循环接收完整请求体 (内容长度未知时按需扩容)
    size_t read_len = 0;
    while (content_len == 0 || read_len < content_len)
    {
        if (read_len + 1 >= cap) // 扩容
        {
            size_t new_cap = cap * 2;
            char *new_buf = realloc(buffer, new_cap);
            if (!new_buf)
            {
                ESP_LOGE(TAG, "realloc fail");
                free(buffer);
                httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Malloc fail");
                return -1;
            }
            buffer = new_buf;
            cap = new_cap;
        }
        int r = httpd_req_recv(req, buffer + read_len, cap - read_len - 1);
        if (r == HTTPD_SOCK_ERR_TIMEOUT)
        {
            continue; // 超时重试
        }
        if (r <= 0)
        {
            break;
        }
        read_len += r;
    }
    buffer[read_len] = '\0';

    // 内容长度已知但未读取到数据 → 接收失败
    if (content_len > 0 && read_len == 0)
    {
        ESP_LOGE(TAG, "recv fail");
        free(buffer);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Receive fail");
        return -2;
    }

    // json处理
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
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
            return -3;
        }
    }

    return (int)read_len;
}
