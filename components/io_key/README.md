# io_key

## 功能

通用按键驱动，分别提供 GPIO、ADC 分压和触摸通道的按键初始化接口，并用统一监听器产生按键事件。GPIO 按键按有效电平识别；ADC 按键根据同一 ADC 引脚上的分压值区分按键；触摸按键按各触摸通道的基准/触发值识别。

事件接口包括按下、单击、双击、连击、长按和释放。ADC/触摸按键可通过 `io_key_calibration.h` 的校准接口采集静态基准和触发结果。

## 如何使用

```c
// GPIO 按键配置
static io_key_gpio_item_t items[] = {
    { .io = GPIO_NUM_0, .level = 0 }, // 低有效
};
static io_key_gpio_cfg_t cfg = {
    .items = items,
    .total = 1,
    .priority = 5,
    .reset_io_cfg = 1,
};
io_key_t key = io_key_gpio_init(&cfg);
if (key == NULL) {
    // 初始化失败，检查配置和资源
}

static void on_key(const io_key_lisent_edata_t *event, void *udata)
{
    // event->idx, event->event, event->click_cnt, event->hold_ms
}
io_key_listen_register(key, IO_KEY_PRESS, on_key, NULL);
io_key_listen_register(key, IO_KEY_LONG_PRESS, on_key, NULL);
io_key_listen_start(key);
// 不再使用时调用与类型对应的 deinit
io_key_gpio_deinit(key);
```

ADC 按键使用 `io_key_adc_cfg_t` 和 `io_key_adc_init()`，配置 `trg_arr`、`total`、ADC 引脚及采样参数；触摸按键使用 `io_key_touch_cfg_t` 和 `io_key_touch_init()`，为每个按键配置触摸引脚及触发值。两种采样型按键都可在启动监听前调用 `io_key_cal_start()`，等待 `io_key_cal_wait_done()`，通过 `io_key_cal_get_trigger_result()` 取得结果，再调用对应的 `io_key_adc_update()` 或 `io_key_touch_update()` 更新阈值。校准期间不要运行监听任务，并确保校准时没有按键被按下。

## 注意事项

- 不支持多个按键同时按下；ADC 分压网络上的按键触发值应能可靠区分，且要留出噪声/元件容差。
- 监听器按固定周期轮询，回调在 FreeRTOS 监听任务上下文执行；回调中不要长时间阻塞，也不要进行耗时 I/O。
- GPIO 输入会按有效电平配置内部上拉/下拉并关闭 GPIO 中断；外部电路和极性应与配置匹配。
- `io_key_adc_init()`/`io_key_touch_init()` 会复制其配置数组内容；初始化后修改原始数组不会自动更新运行时阈值，应调用 update 接口。
- 触摸实现依赖 `SOC_TOUCH_SENSOR_VERSION == 2` 的 IDF 驱动和目标芯片触摸通道映射；目标芯片不支持 V2 时不能使用该子接口。
- 析构时使用与初始化类型匹配的 `io_key_gpio_deinit()`、`io_key_adc_deinit()` 或 `io_key_touch_deinit()`，不要重复释放句柄。

## 依赖

- `io_adc`：ADC 采样。
- `io_sample`：ADC/触摸多次采样平滑。
- ESP-IDF GPIO、FreeRTOS 和触摸传感器驱动（触摸子功能）。

## 移植

- 根据开发板修改 GPIO、ADC 引脚/通道和触摸通道映射，检查输入电平、ADC 可测电压范围及触摸传感器版本。
- 当前头文件提供独立的 GPIO、ADC 和 touch 配置结构体；应用应使用这些接口，不要使用旧版 `key_cfg_t` / `key_init()` 示例。
- 组件依赖通过 `idf_component.yml` 声明。目标工程构建前应确认所用 ESP-IDF 版本、外设驱动和组件源文件列表彼此一致。

## 主要头文件

- `io_key_gpio.h`：GPIO 按键配置、初始化和释放。
- `io_key_adc.h`：ADC 分压按键及阈值更新。
- `io_key_touch.h`：触摸按键及阈值更新。
- `io_key_listen.h`：事件类型、回调注册、监听启停及长按/连击参数。
- `io_key_calibration.h`：采样型按键校准。
