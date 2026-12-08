/** @file io_http_client.h @brief HTTP 客户端打开、关闭、响应读取及 JSON 解析接口。 */
#ifndef _IO_HTTP_CLIENT_H_
#define _IO_HTTP_CLIENT_H_

//------------------------------------说明------------------------------------
// esp32 http 客户端封装 (可独立导入组件), 开启客户端获取网页数据
// 封装客户端打开/关闭/接收, 支持 json 解析
//
// 使用方法:
//   1. esp_http_client_config_t cfg = { .url = "http://..." };
//   2. io_http_client_recv(&cfg, &buf, &root); // 一个函数获取数据 (可选解析 json)
//   3. free(buf); cJSON_Delete(root);          // 释放
//
// 注意事项:
// - p_buffer / p_root 传 NULL 表示不需要该输出, 传非 NULL 时需自行释放
// - 返回值 >0 为 HTTP 状态码 (200/404/500 等), 由调用方判断是否 2xx; <0 为获取失败

//------------------------------------引用------------------------------------
#include <stdint.h>
#include "esp_http_client.h"
#include "cJSON.h"

//------------------------------------函数------------------------------------
// 开启客户端 (建立连接并读取响应头)
// cfg: [in] 配置
// p_len: [out] 内容长度 (=NULL, 表示不需要)
// return: 客户端实例; =NULL, 失败 (内部已释放)
extern esp_http_client_handle_t io_http_client_open(esp_http_client_config_t *cfg, uint32_t *p_len);

// 关闭客户端
// client: [in] 客户端实例
extern void io_http_client_close(esp_http_client_handle_t client);

// 获取网页数据 (一个函数完成 连接 + 读取 + 可选 json 解析)
// cfg: [in] 配置
// p_buffer: [out] 数据缓存 (=NULL, 表示不需要, 需自行 free() 释放)
// p_root: [out] json解析 (=NULL, 表示不需要, 需自行 cJSON_Delete() 释放)
// return: HTTP 状态码 (200/404/500 等), 成功读取响应体; 负值, 获取失败
extern int io_http_client_recv(esp_http_client_config_t *cfg, char **p_buffer, cJSON **p_root);

#endif //_IO_HTTP_CLIENT_H_
