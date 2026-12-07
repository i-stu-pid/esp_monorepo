# io_mqtt

## 功能
基于 `esp_mqtt` 的 MQTT 客户端封装，可独立导入。提供初始化、启动/停止、重连/断连、发布/订阅/退订、事件回调等功能。支持自动重连、遗嘱消息、上线/下线通知，并在重连后自动恢复之前的订阅。配置通过 `io_mqtt_cfg_t` 传入，不再使用 Kconfig。

## 如何使用
```c
#include "io_mqtt.h"

io_mqtt_cfg_t cfg = IO_MQTT_CFG_DEFAULT();
strcpy(cfg.broker_uri, "mqtt://192.168.1.100:1883");
strcpy(cfg.device_type, "light");
strcpy(cfg.username, "light");
strcpy(cfg.password, "light_pswd");

io_mqtt_init(&cfg);
io_mqtt_subscribe("status", IO_MQTT_QOS_1_ALLOW_REPEAT, cb, NULL);
io_mqtt_start(true);

io_mqtt_publish("status", "on", IO_MQTT_QOS_1_ALLOW_REPEAT, false);

io_mqtt_stop();
```

## 配置项 (io_mqtt_cfg_t)
| 字段 | 说明 | 默认 |
|---|---|---|
| broker_uri | 代理地址 (mqtt://ip:port) | mqtt://127.0.0.1:8888 |
| device_type | 设备类型 (主题第一级) | esp32 |
| username | 用户名 | esp32 |
| password | 密码 | esp32_pswd |
| lwt_msg_type | 遗嘱消息类型 | status |
| lwt_msg | 遗嘱消息内容 | {"online":false} |

## 注意事项
- 连接成功后自动发送上线通知并恢复订阅；主动断开自动发送下线通知。
- 主题格式: `设备类型 / 设备id / 消息类型`，其中设备类型 = 用户名默认值。

## 依赖
- `espressif/mqtt`（`mqtt_client`）
- `io_list`（订阅链表）

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_mqtt:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_mqtt
```
