# io_http_client

## 功能
esp32 http 客户端封装，可独立导入。封装客户端打开/关闭/接收，支持 json 解析。`io_http_client_recv` 一个函数即可完成「连接 + 读取响应体 + 可选 json 解析」。

## 如何使用
```c
#include "io_http_client.h"

esp_http_client_config_t cfg = { .url = "http://example.com/api" };
char *buf = NULL;
cJSON *root = NULL;
int status = io_http_client_recv(&cfg, &buf, &root);
if (status >= 200 && status < 300) {
    // 成功, 使用 buf / root ...
}
free(buf);
cJSON_Delete(root);
```

## 注意事项
- `p_buffer` / `p_root` 传 NULL 表示不需要该输出，传非 NULL 时需自行调用 `free()` / `cJSON_Delete()` 释放。
- 返回值 >0 为 HTTP 状态码，由调用方判断是否 2xx；<0 为获取失败（-1 连接失败 / -2 内存不足 / -3 读取失败 / -4 JSON 解析失败）。
- `io_http_client_open` 成功后需调用 `io_http_client_close` 释放资源（失败时内部已释放）。

## 依赖
- ESP-IDF `esp_http_client`、`json`（cJSON）组件。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_http_client:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_http_client
```

## 移植
- 根据网络环境配置 url；支持 http/https（https 需配置证书）。
