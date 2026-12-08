# http_get_ip

## 功能
通过 HTTP 获取设备的公网 IPv4 地址。内置多个免费公共接口，单个接口失败（网络异常、接口失效等）会自动切换到下一个，直至成功或全部失败。

## 如何使用
```c
#include "http_get_ip.h"

char ip[HTTP_GET_IP_MAX_LEN];
esp_err_t err = http_get_ip(ip, sizeof(ip));
if (err == ESP_OK) {
    ESP_LOGI("app", "public ip: %s", ip);
} else {
    ESP_LOGE("app", "get public ip fail");
}
```

## 注意事项
- 调用前需确保设备已联网（WiFi / 以太网）。
- 返回的是出口公网地址；设备位于 NAT 后时，返回的是网关出口的公网 IP，而非设备局域网 IP。
- 各接口为免费公共接口，可能因网络 / 地域 / 服务调整而失效，组件会自动切换；全部失败时返回 `ESP_FAIL`。
- 输出缓冲区建议使用 `HTTP_GET_IP_MAX_LEN`（16 字节，含结尾 `\0`）。
- 该函数为同步阻塞调用，会依次尝试全部接口，单次调用可能耗时数秒，建议在任务中调用。

## 依赖
- ESP-IDF `esp_http_client`、`json`（cJSON）。
- `io_http_client`（本仓库内组件）。

## 导入 (idf_component.yml)
```yaml
dependencies:
  http_get_ip:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/http_get_ip
```

## 移植
- HTTPS 接口默认不校验服务器证书，正式产品建议根据需要在 `io_http_client` 层配置证书校验。
- 如需调整接口或顺序，修改 `http_get_ip.c` 中的 `s_providers` 数组即可。
