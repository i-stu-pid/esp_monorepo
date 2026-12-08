# io_http_server

## 功能
基于 `esp_http_server` 的 HTTP 服务器封装，可独立导入。负责启动/关闭服务器、注册 uri 处理程序，并提供接收请求并解析 JSON 的辅助函数。支持强制门户 (captive portal)。

## 如何使用
```c
#include "io_http_server.h"

io_http_server_config_t cfg = {
    .base = &base_cfg,   // httpd_config_t
    .uris = uris,        // 注册的 uri 处理程序数组
    .uri_cnt = N,        // uri 数目
    .captive_portal_en = true,
};

httpd_handle_t server = NULL;
io_http_server_start(&cfg, &server);

// 在 uri 处理函数中接收并解析请求
cJSON *root = NULL;
io_http_server_recv(req, NULL, &root); // 仅解析 json
// ... 处理 root ...
cJSON_Delete(root);

io_http_server_stop(server);
```

## 注意事项
- 启动成功后，需手动调用 `io_http_server_stop()` 关闭服务器。
- 强制门户 (`captive_portal_en=true`) 依赖 `esp-captive-portal` 组件，服务器关闭后自动停止。
- `io_http_server_recv` 返回的缓存/JSON 根节点需由调用方释放 (`free()` / `cJSON_Delete()`)。
- `cfg->base` 会被组件用于配置服务器，强制门户模式还会设置 URI 匹配回调；启动前应提供可写的配置对象。
- 若同时请求原始 body 与 JSON，JSON 解析失败时函数仍返回已接收字节数，应用必须检查 `root`；仅请求 JSON 时解析失败返回 -3。
- URI handler、URI 数组及配置在注册期间应保持有效；停止服务器前处理完业务拥有的资源。

## 依赖
- ESP-IDF `esp_http_server`、`json`（cJSON）组件。
- `nordesems/esp-captive-portal`（构建依赖；运行时可通过配置选择是否启用强制门户）。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_http_server:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_http_server
```

## 移植
- `esp_http_server` 为 ESP-IDF 组件，换用其他 RTOS/芯片时需替换 HTTP 服务器实现、请求体接收及 JSON 适配。
