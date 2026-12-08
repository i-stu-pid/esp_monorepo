/** @file io_led_driver.c @brief 实现 LED 与 PWM 的底层亮度/开关适配。 */
//------------------------------------说明------------------------------------
// led 灯珠驱动 pwm 调控 (可独立导入组件)
// 有效点亮电平在硬件层配置 pwm 时直接指定

//------------------------------------引用------------------------------------
#include "io_led.h"
#include "io_led_driver.h"
#include "io_pwm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"

//------------------------------------函数------------------------------------
// led 初始化
io_led_handle_t io_led_driver_init(uint8_t pin, uint8_t active_high)
{
    // 申请
    io_led_handle_t handle = (io_led_handle_t)malloc(sizeof(io_led_t));
    if (!handle)
    {
        return NULL;
    }
    memset(handle, 0, sizeof(io_led_t));

    // 硬件层配置 pwm
    if (io_pwm_init(pin, IO_LED_PWM_FREQ, active_high) != ESP_OK)
    {
        free(handle);
        return NULL;
    }

    // 参数
    snprintf(handle->tag, sizeof(handle->tag), "led_%u", pin);
    handle->pin = pin;
    handle->percent = 100;
    handle->is_on = false;
    io_led_turn_on(handle, handle->is_on);

    return handle;
}

// 点亮/关闭 led
esp_err_t io_led_turn_on(io_led_handle_t handle, bool on)
{
    handle->is_on = on;
    return io_led_fade(handle, on ? handle->percent : 0, 0);
}

// led 是否点亮
bool io_led_is_turn_on(io_led_handle_t handle)
{
    return handle->is_on;
}

// 状态反转
esp_err_t io_led_toggle(io_led_handle_t handle)
{
    return io_led_turn_on(handle, !handle->is_on);
}

// 设置亮度 (百分比)
esp_err_t io_led_set_percent(io_led_handle_t handle, uint8_t percent)
{
    return io_led_fade(handle, percent, 0);
}

// led 当前亮度百分比
uint8_t io_led_get_percent(io_led_handle_t handle)
{
    return handle->is_on ? handle->percent : 0;
}

// 渐变
esp_err_t io_led_fade(io_led_handle_t handle, uint8_t percent, uint32_t max_fade_ms)
{
    // 更新状态
    if (percent == 0)
    {
        handle->is_on = false;
    }
    else
    {
        handle->is_on = true;
        handle->percent = percent;
    }

    // 常规
    if (max_fade_ms == 0)
    {
        return io_pwm_set_percent(handle->pin, percent);
    }
    // 渐变
    return io_pwm_fade(handle->pin, percent, max_fade_ms);
}
