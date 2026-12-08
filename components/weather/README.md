# weather

## 功能
通过 HTTP 获取实时天气，支持 3 家运营商，返回统一的 `weather_info_t`：

| 运营商 | 获取函数 | 说明 |
| ------ | -------- | ---- |
| 高德天气 (Amap) | `weather_gaode_get()` | 天气/温度/湿度/风向/风力/更新时间 |
| 心知天气 (Seniverse) | `weather_xinzhi_get()` / `weather_xinzhi_get_daily()` | 实时天气 / 多日预报（最多 3 天） |
| 和风天气 (QWeather) | `weather_hefeng_get()` | 字段最全（含体感/风速/降水/气压等） |

各运营商为独立的 `.c` 文件（`weather_gaode.c` / `weather_xinzhi.c` / `weather_hefeng.c`），共享 `weather_info_t` 与内部工具（`weather_common.c`），便于针对性修改/扩展。

## 如何使用
```c
#include "weather.h"

weather_info_t info;

// 高德
weather_gaode_config_t gaode = { .api_key = "...", .city = "北京市" };
weather_gaode_get(&gaode, &info);

// 心知
weather_xinzhi_config_t xinzhi = { .api_key = "...", .location = "北京" };
weather_xinzhi_get(&xinzhi, &info);

// 心知多日预报 (今天/明天/后天)
weather_daily_t daily[WEATHER_DAILY_MAX_COUNT];
weather_xinzhi_get_daily(&xinzhi, daily, WEATHER_DAILY_MAX_COUNT);

// 和风
weather_hefeng_config_t hefeng = { .api_key = "...", .api_host = "devapi.qweather.com", .city = "北京市" };
weather_hefeng_get(&hefeng, &info);

ESP_LOGI("app", "%s %.1f℃", info.weather, info.temperature);
```

## 注意事项
- 调用前需确保设备已联网（WiFi / 以太网）。
- `weather_info_t` 使用固定大小字符数组，无需堆内存、无需手动释放。
- 各函数为同步阻塞调用（和风每次两次 HTTP 请求），建议在任务中调用。
- 不同运营商返回的字段丰富度不同，未返回的字段为 0 / 空字符串。
- 高德 / 和风的 `city` 为中文城市名，组件内部自动做 URL 编码。

## 依赖
- ESP-IDF `esp_http_client`、`json`（cJSON）。
- `io_http_client`（本仓库内组件，含 gzip 自动解压）。

## 导入 (idf_component.yml)
```yaml
dependencies:
  weather:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/weather
```

## 移植 / 扩展
- 新增运营商：新增 `weather_xxx.c`，在 `CMakeLists.txt` 的 `SRCS` 中登记，并在 `weather.h` 中声明配置与获取函数。
- 扩展字段：在对应 `.c` 的 `weather_xxx_get()` 中补充解析即可，`weather_get_str()` / `weather_get_num()` 提供安全解析。
- HTTPS 接口默认不校验服务器证书，正式产品建议根据需要在 `io_http_client` 层配置证书校验。
