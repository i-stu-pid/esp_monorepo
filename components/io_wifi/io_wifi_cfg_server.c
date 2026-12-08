/** @file io_wifi_cfg_server.c @brief 实现网页配网页面、配置接口及服务器控制。 */
//------------------------------------说明------------------------------------
// http 联网交互服务器
// wifi 切换到 AP 模式后, 用户连接 esp32 热点并访问 http 服务器获取/配置 wifi 参数。
// 网页 ip 地址通过 io_wifi_ap.c -> io_wifi_get_ap_ip() 获取。
//
// 注意事项:
// - 需要在 sdkconfig 中启用 http 服务器功能。
// - 需要在 CMakeLists.txt 中添加 EMBED_FILES "wifi_cfg.html" 将网页嵌入固件。

//------------------------------------引用------------------------------------
#include "io_wifi_cfg_server.h"

#include <string.h>
#include <cJSON.h>

#include "esp_log.h"

#include "io_wifi.h"
#include "io_http_server.h"

//------------------------------------宏定义------------------------------------
// 数组项数
#define GET_ARR_ITEM_CNT(arr) (sizeof(arr) / sizeof(arr[0]))

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "wifi_cfg_svr";

// 运行参数
static struct
{
    io_wifi_cfg_svr_cfg_t cfg; // http 配置
    httpd_handle_t server;     // http 服务器句柄
} self = {0};

// 构建系统自动生成的符号, 用于访问嵌入的 HTML 文件
extern const uint8_t io_wifi_cfg_html_start[] asm("_binary_io_wifi_cfg_html_start");
extern const uint8_t io_wifi_cfg_html_end[] asm("_binary_io_wifi_cfg_html_end");

//------------------------------------函数------------------------------------
// 访问图标 (返回 204 无内容)
// req: [in] http 请求
// return: =ESP_OK, 执行成功
static esp_err_t favicon_get_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

// 用户访问根页面 (返回嵌入的网页)
// req: [in] http 请求
// return: =ESP_OK, 执行成功
static esp_err_t http_get_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req,
                           (const char *)io_wifi_cfg_html_start,
                           io_wifi_cfg_html_end - io_wifi_cfg_html_start);
}

// 添加 sta 配置字段 (json): 6 组配置数组 + 上次连接索引
// wifi: [in,out] 待填充的 wifi json 对象
static void cjson_add_sta_list(cJSON *wifi)
{
    cJSON *arr = cJSON_CreateArray();
    if (!arr)
    {
        return;
    }

    for (uint8_t i = 0; i < io_wifi_sta_config_count(); i++)
    {
        const io_wifi_info_t *p_info = io_wifi_sta_info(i);
        cJSON *sta = cJSON_CreateObject();
        if (!sta)
        {
            continue;
        }
        const char *ssid = p_info ? p_info->ssid : "";
        const char *pswd = p_info ? p_info->pswd : "";
        cJSON_AddStringToObject(sta, "ssid", ssid);
        cJSON_AddStringToObject(sta, "pswd", pswd);
        cJSON_AddNumberToObject(sta, "ssid_len", strlen(ssid));
        cJSON_AddNumberToObject(sta, "pswd_len", strlen(pswd));
        cJSON_AddItemToArray(arr, sta);
    }
    cJSON_AddItemToObject(wifi, "sta_list", arr);
    cJSON_AddNumberToObject(wifi, "last_idx", io_wifi_sta_last_idx());
    cJSON_AddNumberToObject(wifi, "group_max", io_wifi_sta_config_count());
}

// 添加 scan 字段 (json)
// wifi: [in,out] 待填充的 wifi json 对象
static void cjson_add_scan(cJSON *wifi)
{
    uint16_t count = 0;
    const char **ssid_list = io_wifi_scan_ssid_list(&count);

    cJSON *scan = cJSON_CreateObject();
    if (!scan)
    {
        return;
    }
    cJSON_AddNumberToObject(scan, "count", count);

    if (count > 0 && ssid_list)
    {
        cJSON *list_arr = cJSON_CreateStringArray(ssid_list, count);
        if (list_arr)
        {
            cJSON_AddItemToObject(scan, "ssid_list", list_arr);
        }
        else
        {
            cJSON_AddStringToObject(scan, "info", "无可用WiFi / 扫描失败");
        }
    }
    else
    {
        cJSON_AddStringToObject(scan, "info", "无可用WiFi / 扫描失败");
    }
    cJSON_AddItemToObject(wifi, "scan", scan);
}

// 添加配置字段 (json)
// root: [in,out] 待填充的根 json 对象
static void cjson_add_wifi(cJSON *root)
{
    cJSON *wifi = cJSON_CreateObject();
    if (!wifi)
    {
        return;
    }
    cjson_add_sta_list(wifi); // sta 列表
    cjson_add_scan(wifi);     // scan
    cJSON_AddItemToObject(root, "wifi", wifi);
}

// 用户访问配置数据 (GET /api/get_config)
// req: [in] http 请求
// return: =ESP_OK, 执行成功
static esp_err_t http_get_config(httpd_req_t *req)
{
    ESP_LOGI(TAG, "GET /api/get_config");

    cJSON *root = cJSON_CreateObject();
    if (!root)
    {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no mem");
        return ESP_FAIL;
    }
    cjson_add_wifi(root);

    char *json_str = cJSON_PrintUnformatted(root);
    if (!json_str)
    {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "print fail");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    esp_err_t ret = httpd_resp_send(req, json_str, HTTPD_RESP_USE_STRLEN);

    cJSON_free(json_str);
    cJSON_Delete(root);
    return ret;
}

// 拷贝字串
// parent: [in] 上层节点
// item_name: [in] 子项名称
// dest: [in] 缓存区
// max: [in] =0, 只比较; =else, 缓存区大小
// return: =-1, 解析失败; =0, 一致; =1, 已更新
static int cjson_copy_string(cJSON *parent, const char *item_name, char *dest, size_t max)
{
    cJSON *item = cJSON_GetObjectItem(parent, item_name);
    if (!item || !cJSON_IsString(item))
    {
        ESP_LOGE(TAG, "parse str '%s' fail", item_name);
        return -1;
    }
    if (!dest)
        return -1;
    const char *source = item->valuestring;
    if (strcmp(dest, source) == 0)
        return 0;
    if (max != 0)
    {
        strncpy(dest, source, max);
        dest[max - 1] = '\0'; // strncpy 在长度越界时不会补结尾符, 手动补上
    }
    return 1;
}

// 比较字串
// parent: [in] 上层节点
// item_name: [in] 子项名称
// dest: [in] 比较字串
static inline int cjson_compare_string(cJSON *parent, const char *item_name, char *dest)
{
    return cjson_copy_string(parent, item_name, dest, 0);
}

// 解析 sta 配置字段 (json): 动态组数组 + 最后改动的组索引
// wifi: [in] wifi json 对象
// return: =true, 解析成功
static bool cjson_parse_sta_list(cJSON *wifi)
{
    cJSON *arr = cJSON_GetObjectItem(wifi, "sta_list");
    if (!cJSON_IsArray(arr))
    {
        ESP_LOGE(TAG, "parse item 'sta_list' fail");
        return false;
    }

    uint8_t cnt = cJSON_GetArraySize(arr);
    if (cnt > io_wifi_sta_config_count())
    {
        cnt = io_wifi_sta_config_count();
    }

    // 更新提交的组
    for (uint8_t i = 0; i < cnt; i++)
    {
        cJSON *item = cJSON_GetArrayItem(arr, i);
        if (!cJSON_IsObject(item))
        {
            continue;
        }

        io_wifi_info_t info = {0};
        cjson_copy_string(item, "ssid", info.ssid, IO_WIFI_SSID_MAX_LEN);
        cjson_copy_string(item, "pswd", info.pswd, IO_WIFI_PSWD_MAX_LEN);
        // 强制字符串结尾
        info.ssid[IO_WIFI_SSID_MAX_LEN - 1] = '\0';
        info.pswd[IO_WIFI_PSWD_MAX_LEN - 1] = '\0';

        io_wifi_sta_update_info(i, &info);
    }

    // 清空被删除的多余组
    for (uint8_t i = cnt; i < io_wifi_sta_config_count(); i++)
    {
        io_wifi_info_t info = {0};
        io_wifi_sta_update_info(i, &info);
    }

    // 优先从最后一次改动的组连接
    uint8_t changed_idx = 0;
    cJSON *cidx = cJSON_GetObjectItem(wifi, "changed_idx");
    if (cJSON_IsNumber(cidx))
    {
        changed_idx = (uint8_t)cidx->valueint;
    }
    if (changed_idx >= io_wifi_sta_config_count())
    {
        changed_idx = 0;
    }
    io_wifi_sta_set_last_idx(changed_idx);

    // 批量更新完成后, 统一保存一次 (避免多次写 flash)
    io_wifi_save_to_flash();

    return true;
}

// 解析配置字段 (json)
// root: [in] 根 json 对象
// return: =true, 解析成功
static bool cjson_parse_wifi(cJSON *root)
{
    cJSON *wifi = cJSON_GetObjectItem(root, "wifi");
    if (!cJSON_IsObject(wifi))
    {
        ESP_LOGE(TAG, "parse item 'wifi' fail");
        return false;
    }
    cjson_parse_sta_list(wifi);
    return true;
}

// 用户上传配置数据 (POST /api/post_config)
// req: [in] http 请求
// return: =ESP_OK, 执行成功
static esp_err_t http_post_config(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST /api/post_config");

    cJSON *root = NULL;
    if (io_http_server_recv(req, NULL, &root) <= 0 || !root)
    {
        // io_http_server_recv 失败时已发送错误响应, 此处直接返回即可
        return ESP_FAIL;
    }

    cjson_parse_wifi(root);
    cJSON_Delete(root);

    httpd_resp_set_status(req, "200 OK");
    httpd_resp_send(req, "Config updated", HTTPD_RESP_USE_STRLEN);

    // 关闭服务器, 重启 wifi
    io_wifi_cfg_server_stop();
    return ESP_OK;
}

// 用户上传消息 (POST /api/post_msg)
// req: [in] http 请求
// return: =ESP_OK, 执行成功
static esp_err_t http_post_msg(httpd_req_t *req)
{
    ESP_LOGI(TAG, "POST /api/post_msg");
    bool get_restart = false;

    cJSON *root = NULL;
    if (io_http_server_recv(req, NULL, &root) <= 0 || !root)
    {
        // io_http_server_recv 失败时已发送错误响应, 此处直接返回即可
        return ESP_FAIL;
    }

    if (cjson_compare_string(root, "msg", "restart") == 0)
    {
        get_restart = true;
    }
    cJSON_Delete(root);

    httpd_resp_set_status(req, "200 OK");
    httpd_resp_send(req, "get msg ok", HTTPD_RESP_USE_STRLEN);

    if (get_restart)
    {
        io_wifi_cfg_server_stop();
    }
    return ESP_OK;
}

// 配置
void io_wifi_cfg_server_config(io_wifi_cfg_svr_cfg_t *cfg)
{
    if (cfg)
    {
        self.cfg = *cfg;
        self.cfg.is_cfg = true;
    }
    else if (!self.cfg.is_cfg)
    {
        io_wifi_cfg_svr_cfg_t cfg_default = IO_WIFI_CFG_SERVER_DEFAULT_CONFIG();
        self.cfg = cfg_default;
        self.cfg.is_cfg = true;
    }
}

// 启动 http 服务器 (扫描 wifi -> 切 AP 模式 -> 启动服务器)
// return: =ESP_OK, 执行成功
esp_err_t io_wifi_cfg_server_start(void)
{
    // 已启动则直接返回
    if (self.server)
    {
        ESP_LOGW(TAG, "already running");
        return ESP_OK;
    }

    // 扫描附近 wifi (以 STA 模式扫)
    io_wifi_switch(WIFI_MODE_STA);
    io_wifi_scan();

    // 切换到 AP 模式并启动服务器
    if (self.cfg.run_ap_mode)
    {
        io_wifi_switch(WIFI_MODE_AP);
    }

    // uri 表用 static const 保存, 避免每次启动都在任务栈上构造
    static const httpd_uri_t uri[] = {
        {.uri = "/favicon.ico", .method = HTTP_GET, .handler = favicon_get_handler},
        {.uri = "/", .method = HTTP_GET, .handler = http_get_root},
        {.uri = "/api/get_config", .method = HTTP_GET, .handler = http_get_config},
        {.uri = "/api/post_config", .method = HTTP_POST, .handler = http_post_config},
        {.uri = "/api/post_msg", .method = HTTP_POST, .handler = http_post_msg},
    };

    // 配置
    io_wifi_cfg_server_config(NULL);
    io_http_server_config_t server_cfg = {
        .base = &(self.cfg.httpd),
        .uris = uri,
        .uri_cnt = GET_ARR_ITEM_CNT(uri),
        .captive_portal_en = self.cfg.captive_portal_en, // 开启强制门户
    };

    ESP_LOGI(TAG, "start");
    return io_http_server_start(&server_cfg, &(self.server));
}

// 关闭 http 服务器 (并恢复 STA 模式)
// return: =ESP_OK, 执行成功
esp_err_t io_wifi_cfg_server_stop(void)
{
    ESP_LOGI(TAG, "close");
    esp_err_t ret = io_http_server_stop(self.server);

    // 恢复为 STA 模式
    io_wifi_scan_free();
    io_wifi_switch(WIFI_MODE_STA);

    return ret;
}

// 是否运行中
// return: =true, 运行中
bool io_wifi_cfg_server_is_running(void)
{
    return self.server ? true : false;
}

// 获取配置参数
const io_wifi_cfg_svr_cfg_t *io_wifi_cfg_server_get_cfg(void)
{
    return &(self.cfg);
}
