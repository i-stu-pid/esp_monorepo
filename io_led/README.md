# io_led

## 功能
led 灯珠 pwm 调光驱动，可独立导入。支持 点亮/熄灭/渐变/闪烁/呼吸/自定义时序。

## 如何使用
```c
#include "io_led.h"

io_led_handle_t led = io_led_init(GPIO_NUM_2, 1, 5); // 高电平点亮

io_led_set(led, IO_LED_ON, 80, IO_LED_HOLD_MS);      // 点亮 80%
io_led_set(led, IO_LED_FADE, 0, 1000);               // 1s 渐灭
io_led_set(led, IO_LED_TWINKLE, 50, 500);            // 500ms 周期闪烁
```

## 自定义时序 (亮/灭/亮度)
```c
// 每个步骤: 瞬时设置亮度 percent, 保持 duration_ms
static const io_led_step_t blink[] = {
    { .percent = 100, .duration_ms = 300 },
    { .percent = 0,   .duration_ms = 300 },
};

// 播放两次后停止 (循环 = 永久循环)
io_led_play_sequence(led, blink, 2, true);
```

## 注意事项
- 亮度百分比 `percent` 传 0 表示熄灭。
- `io_led_play_sequence` 的 `steps` 数组在播放期间需保持有效（内部只保存指针）。

## 依赖
- `io_pwm`（PWM 封装）。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_led:
    git: ssh://git@github.com/i-stu-pid/esp_monorepo.git
    path: components/io_led
```
