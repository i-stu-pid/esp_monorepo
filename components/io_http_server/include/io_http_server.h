/** @file io_http_server.h @brief HTTP 服务器生命周期、URI 注册及请求体读取接口。 */
#ifndef _IO_HTTP_SERVER_H_
#define _IO_HTTP_SERVER_H_

//------------------------------------说明------------------------------------
// esp32 http 服务器封装 (可独立导入组件): 开启服务器, 注册 uri, 构建网页
//
// 使用方法:
//   1. 填充 io_http_server_config_t 配置 (base / uris / uri_cnt / captive_portal_en)
//   2. io_http_server_start(&cfg, &server) 启动服务器
//   3. 在 uri 处理函数中通过 io_http_server_recv 解析请求数据
//   4. io_http_server_stop(server) 关闭服务器
//
// 注意事项:
// - 启动成功后, 需手动调用 io_http_server_stop() 关闭服务器
// - 强制门户 (captive_portal_en=true) 依赖 esp-captive-portal 组件

//------------------------------------引用------------------------------------
#include <stdint.h>
#include "esp_err.h"
#include "esp_http_server.h"
#include "cJSON.h"

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    httpd_config_t *base;            // 基础配置
    const httpd_uri_t *uris;         // uri处理程序
    const uint8_t uri_cnt;           // uri数目
    const uint8_t captive_portal_en; // =true, 强制门户 (连接热点后自动弹出网页)
} io_http_server_config_t;

// 拓展配置
typedef void (*io_http_server_ext_cfg_t)(httpd_config_t *cfg);

//------------------------------------函数------------------------------------
// 启动http服务器
// cfg: [in] 配置
// server: [out] 服务器句柄
// return: =ESP_OK, 执行成功
extern esp_err_t io_http_server_start(io_http_server_config_t *cfg, httpd_handle_t *server);

// 关闭http服务器
// server: [in] 服务器句柄
// return: =ESP_OK, 执行成功
extern esp_err_t io_http_server_stop(httpd_handle_t server);

// 接收请求数据并解析 (body 为 json 时提取根节点)
// req: [in] 请求信息
// p_buffer: [out] 数据缓存 (调用方需 free() 释放; =NULL, 不返回缓存)
// p_root: [out] json根节点 (调用方需 cJSON_Delete() 释放; =NULL, 不解析)
// return: =read_len(>0), 接收到的字节数; =-1, 内存申请失败; =-2, 接收失败; =-3, JSON解析失败(仅当未返回缓存时)
extern int io_http_server_recv(httpd_req_t *req, char **p_buffer, cJSON **p_root);

#endif //_IO_HTTP_SERVER_H_
