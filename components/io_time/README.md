# io_time

## 功能
- 启动 SNTP 客户端并从 NTP 服务器同步时间
- 设置时区 (默认 CST-8)
- 提供 时间是否有效 / 当前时间 接口

## 如何使用
```c
#include "io_time.h"

// 1. 联网后启动校时
io_time_sntp(NULL, 0);   // tz=NULL 用默认时区, retry_max=0 用默认重试次数

// 2. 使用当前时间
struct tm timeinfo;
io_time_now(&timeinfo);
```

## 注意事项
- 需先联网 (wifi/以太网), SNTP 才能从 NTP 服务器获取时间。
- `io_time_sntp` 会阻塞等待同步结果; `retry_max=0` 时使用默认 10 次。
- NTP 服务器为 aliyun / 国家授时中心 / 中科院 / pool.ntp.org。
- 在启动校时时确保网络接口已连接且 DNS/UDP 123 可用；该接口会等待重试，应从合适的应用任务调用，不要放在启动关键路径或事件回调中。
- 时区字符串采用 POSIX TZ 格式；例如 `CST-8` 的符号规则与常见 UTC 偏移写法相反。目标地区应显式设置并确认夏令时规则。
- `io_time_now()` 读取系统当前本地时间，不负责等待有效性；读取前可通过 `io_time_is_valid()` 判断是否已获得同步时间。

## 依赖
- ESP-IDF `esp_netif` (SNTP)。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_time:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_time
```

## 移植
- 修改默认时区 (CST-8) 或 NTP 服务器以适配目标地区。
