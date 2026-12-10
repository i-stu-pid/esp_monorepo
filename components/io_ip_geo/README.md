# io_ip_geo

通过公网 IP 获取地理位置定位的 ESP-IDF 组件。

## 功能

- 查询本机公网出口 IP 的地理位置（城市/经纬度/时区/ISP 等）
- 也可指定任意 IP 地址进行查询
- 基于 [ipwho.is](https://ipwho.is/)（ipwhois.io 免费层），**无需 API key，允许商用**
- 免费额度：1000 次/天
- 自动处理 gzip 压缩响应（依赖 `io_http_client` 组件）

## 使用示例

```c
#include "io_ip_geo.h"

// 查询本机公网 IP 定位
io_ip_geo_info_t info;
if (io_ip_geo_query(NULL, &info) == ESP_OK) {
    printf("定位: %s, %s, %s\n", info.country, info.region, info.city);
    printf("经纬度: %.4f, %.4f\n", info.latitude, info.longitude);
    printf("时区: %s (UTC%+d)\n", info.timezone, info.timezone_offset / 3600);
}

// 查询指定 IP
io_ip_geo_query("8.8.8.8", &info);
```

## 依赖

- `io_http_client`：HTTP 请求 + gzip 解压 + JSON 解析
- `espressif__cjson`：JSON 解析

## 返回字段

| 字段 | 类型 | 说明 |
|------|------|------|
| `ip` | char[48] | 查询的 IP 地址 |
| `country` | char[32] | 国家名 |
| `country_code` | char[8] | 国家代码（如 CN） |
| `region` | char[32] | 省/州名 |
| `city` | char[32] | 城市名 |
| `latitude` | float | 纬度 |
| `longitude` | float | 经度 |
| `timezone` | char[32] | 时区 ID（如 Asia/Shanghai） |
| `timezone_offset` | int | 时区偏移（秒，+28800 = UTC+8） |
| `isp` | char[64] | 运营商名称 |
