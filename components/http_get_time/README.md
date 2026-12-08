# http_get_time

## 功能
通过 HTTP 获取网络时间。内置多个免费公共接口，单个接口失败（网络异常、接口失效等）会自动切换到下一个，直至成功或全部失败。返回的时间统一按配置时区转换为本地时间，以标准 `struct tm` 输出。

## 如何使用
```c
#include "http_get_time.h"

struct tm t;
esp_err_t err = http_get_time(&t);
if (err == ESP_OK) {
    ESP_LOGI("app", "%04d-%02d-%02d %02d:%02d:%02d",
             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
             t.tm_hour, t.tm_min, t.tm_sec);
} else {
    ESP_LOGE("app", "get time fail");
}
```

## 时区
- 默认时区为中国标准时间（`CST-8`）。
- 可通过 `http_get_time_set_tz()` 修改，如 `http_get_time_set_tz("UTC")`、`http_get_time_set_tz("UTC-5")`。
- 时区字符串为 POSIX 格式，依赖 newlib 的 `setenv("TZ", ...)` / `tzset()`。

## 注意事项
- 调用前需确保设备已联网（WiFi / 以太网）。
- 各接口为免费公共接口，可能因网络 / 地域 / 服务调整而失效，组件会自动切换；全部失败时返回 `ESP_FAIL`。
- 输出为标准 `struct tm`，字段遵循 C 标准约定：`tm_year` 从 1900 起算、`tm_mon` 从 0 起算（打印时需 `+1900` / `+1`）。
- 13 位时间戳接口（毫秒级）会截断到秒（向下取整）。
- 该函数为同步阻塞调用，会依次尝试全部接口，单次调用可能耗时数秒，建议在任务中调用。
- 时区设置为进程级全局状态，多任务并发调用时请自行注意线程安全。

## 依赖
- ESP-IDF `esp_http_client`、`json`（cJSON）。
- `io_http_client`（本仓库内组件）。

## 导入 (idf_component.yml)
```yaml
dependencies:
  http_get_time:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/http_get_time
```

## 移植
- HTTPS 接口默认不校验服务器证书，正式产品建议根据需要在 `io_http_client` 层配置证书校验。
- 如需调整接口或顺序，修改 `http_get_time.c` 中的 `s_providers` 数组即可。
