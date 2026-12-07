# key

## 功能

通用按键监听驱动，统一封装 gpio / adc / touch 三种按键类型，提供按键事件监听回调。

- gpio 按键：每个按键占用一个 gpio 引脚，轮询电平判断按下。
- adc 按键：一个引脚绑定多个按键，根据分压采样值区分按下的按键（不同按键采样值必不相同）。
- 触摸按键：一个引脚绑定一个按键，达到触发阈值即为按下（不同按键采样值可能相同）。
- 事件：按下 / 单击 / 双击 / 连击 / 长按 / 释放。
- 采样类按键（adc / touch）支持上电校准，得到各按键的触发阈值。

## 如何使用

```c
// 1. 定义 gpio 按键配置
static const uint8_t s_pins[] = {GPIO_NUM_0, GPIO_NUM_1};
static const uint8_t s_levels[] = {0, 0}; // 按下有效电平 (低有效)

key_cfg_t key_cfg = {
    .type = KEY_TYPE_GPIO,
    .priority = 5,
    .install_listen = 1, // key_init 时自动安装监听
    .inner.gpio = {
        .p_pin_array = s_pins,
        .p_active_level = s_levels,
        .total = 2,
    },
};

// 2. 初始化
key_handle_t key = key_init(&key_cfg);

// 3. 注册事件回调
static void key_cb(const key_lis_edata_t *edata, void *udata)
{
    // edata->key / edata->event / edata->click_cnt / edata->keep_tick_cnt
}
key_listen_register(key, KEY_EVENT_PRESS | KEY_EVENT_LONG_PRESS, key_cb, NULL);

// 4. 开始监听
key_listen_start(key);
```

adc / touch 按键使用 `KEY_TYPE_ADC` / `KEY_TYPE_TOUCH`，配置 `inner.touch`（`sample_key_cfg_t`），
初始化后建议调用 `key_cal_start()` 校准（详见 `key_calibration.h`）。

## 注意事项

- 不支持多个按键同时按下。
- 监听回调运行在监听任务中，回调内避免耗时操作。
- 校准过程会占用按键互斥锁，校准期间按键监听任务无法执行。

## 依赖

REQUIRES：

- `sys_base`（rtos 通知 / 互斥锁 / 板级宏等公共接口）
- `io_sample`（采样均值，供 adc / touch 采样使用）
- `io_adc`（adc 按键硬件层）
- `esp_driver_gpio`
- `esp_driver_touch_sens`

## 移植

- gpio / adc 按键跨平台通用；触摸按键仅支持 `SOC_TOUCH_SENSOR_VERSION == 2`（ESP32-S2 / ESP32-S3）。
- ESP32C3 已在 `sample_key.h` 中 `#undef ESP_TOUCH_EN_` 禁用触摸。
- 引脚 / 通道 / 触发阈值均通过配置结构体传入，不依赖 Kconfig。
