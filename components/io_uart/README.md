# io_uart

## 功能
- UART 驱动安装与配置 (波特率/引脚/缓存)
- 通过事件队列接收数据, 支持 包间隔超时 / 接收中断 (break) 判定完整数据包
- 用户回调统一在接收任务中执行 (栈大小可配置)
- 提供默认配置 `IO_UART_CFG_DEFAULT()`, 只需覆盖必要字段

## 如何使用
```c
#include "io_uart.h"

static void on_recv(void *handle, const io_uart_cb_t *p_cb, void *usr_data)
{
    ESP_LOGI("app", "recv %d bytes", p_cb->len);
}

// 默认配置 + 覆盖必要字段
io_uart_cfg_t cfg = IO_UART_CFG_DEFAULT();
cfg.hal.baud_rate = 115200;
cfg.hal.tx_pin = GPIO_NUM_17;
cfg.hal.rx_pin = GPIO_NUM_16;
cfg.cb.func = on_recv;

io_uart_handle_t handle = io_uart_init(&cfg);
io_uart_send(handle, "hello", 5, true);
```

## 注意事项
- 用户回调在接收任务中执行 (不在 ISR 中)
- 完整数据包判定: (1) 包间隔超过 recv.wait_ms; (2) 检测到接收中断信号 (break)
- `io_uart_cfg_t` 中 `tx_pin`/`rx_pin` 为 `int` 类型, 可传 `UART_PIN_NO_CHANGE` 使用默认引脚
- RX 回调中的 buffer 属于接收任务/驱动工作区；如需异步保存或交给其他任务处理，应在回调期间复制有效的 `len` 字节。
- `recv.wait_ms` 是按字节间隔切包，不是协议长度校验；持续流式数据、含长间隙的数据或二进制协议应在应用层补充帧边界/校验逻辑。
- `io_uart_deinit()` 前应停止依赖该 UART 的应用任务；销毁后不得再使用句柄或回调中的缓冲区。

## 依赖
- ESP-IDF `esp_driver_uart` 组件。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_uart:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_uart
```

## 移植
- 引脚通过 `io_uart_cfg_t` 传入, 不依赖板级宏。
- 若目标芯片 UART 外设数量不同, 调整 port 取值范围。
