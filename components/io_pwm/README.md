# io_pwm

## 功能
ESP32 LEDC (PWM) 封装，可独立导入。将引脚与 ledc 通道/定时器绑定，输出指定频率/占空比的 PWM。支持设置频率、设置占空比 (百分比)、占用通道以及渐变 (渐入渐出)。参考 arduino esp32 库 `esp32-hal-ledc.c`。

## 如何使用

### 基础
```c
#include "io_pwm.h"

io_pwm_init(pin, 5000, 1);        // 绑定引脚, 输出 5kHz, 高电平有效
io_pwm_set_percent(pin, 50);      // 设置占空比 50%
io_pwm_set_freq(pin, 10000);      // 调整频率到 10kHz (保持占空比)
io_pwm_fade(pin, 100, 1000);      // 1 秒内渐变到 100%
```

### 无源蜂鸣器电子琴
```c
io_pwm_init(pin, 440, 1);         // A4 音符
io_pwm_set_percent(pin, 50);      // 发声 (50% 方波)

io_pwm_set_freq(pin, 494);        // 切到 B4 (换音符)
io_pwm_set_percent(pin, 0);       // 停止发声
```

### LED 呼吸灯
```c
io_pwm_init(pin, 1000, 1);        // LED 建议 1kHz (800-2kHz)

while (1) {
    io_pwm_fade(pin, 100, 2000);  // 2 秒渐亮
    vTaskDelay(pdMS_TO_TICKS(2000));
    io_pwm_fade(pin, 0, 2000);    // 2 秒渐暗
    vTaskDelay(pdMS_TO_TICKS(2000));
}
```

### 占用通道/定时器（供外部自行配置 ledc）
当其它组件需要在内部自行初始化/配置 PWM 时，先调用 `io_pwm_occupy()` 占用通道与定时器，避免 `io_pwm_init()` 把同一通道分给其它引脚：

```c
ledc_channel_t ch;
ledc_timer_t timer;
esp_err_t err = io_pwm_occupy(pin, &ch, &timer);   // 标记 pin/timer/channel 已用

// 之后用 ledc_timer_config() / ledc_channel_config() 自行配置
```

## 注意事项
- 频率越高，分辨率越低（由 `find_suitable_duty_resolution` 自动选择）。
- 实际配置的频率与传入频率可能存在偏差（受时钟源/分辨率限制）。
- `io_pwm_occupy()` 只占用不配置，`speed_mode` 由通道号推导（esp32-s3 全为低速模式）。
- 该组件没有公开的释放/反初始化接口，设计时应为引脚预留 LEDC channel/timer；不要重复初始化同一引脚或与其他 LEDC 驱动抢占资源。
- `io_pwm_set_freq()` 返回实际配置频率，返回 0 表示失败；需按负载和目标芯片检查频率/分辨率可达范围。
- `io_pwm_fade()` 使用 LEDC 渐变硬件能力；目标芯片的 LEDC 通道数和渐变支持可能不同。

## 依赖
- ESP-IDF `esp_driver_ledc`（LEDC 驱动）与 `esp_hw_support`（时钟树）。
- 无其他项目内部依赖，可直接作为独立组件导入。

## 导入 (idf_component.yml)
在需要使用该组件的项目的 `idf_component.yml` 中通过 git 引入（多组件仓库用 `git` + `path` 指定子目录）：

```yaml
dependencies:
  io_pwm:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_pwm   # 组件在 monorepo 中的子目录
```

## 移植
- LEDC 为 ESP32 特有外设，换用其他芯片时需替换为对应的 PWM 驱动。
- 参考实现为 arduino esp32 库 `esp32-hal-ledc.c`，移植时可对照参考。
