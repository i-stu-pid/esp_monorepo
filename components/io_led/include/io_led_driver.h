/** @file io_led_driver.h @brief LED PWM 底层开关、亮度和渐变驱动接口。 */
#ifndef _IO_LED_DRIVER_H_
#define _IO_LED_DRIVER_H_

//------------------------------------说明------------------------------------
// led 灯珠驱动 pwm 调控
// 有效点亮电平在硬件层配置 pwm 时直接指定
// 灯珠最佳 pwm 频率为 1000Hz (800-2kHz)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "io_led.h"

//------------------------------------函数------------------------------------
// led 初始化 (配置 pwm, 申请并初始化控制句柄)
// pin: [in] 引脚
// active_high: [in] =true, 高电平点亮
// return: 控制句柄
extern io_led_handle_t io_led_driver_init(uint8_t pin, uint8_t active_high);

// 点亮/关闭 led
// handle: [in] 控制句柄
// on: [in] =true, 点亮
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_turn_on(io_led_handle_t handle, bool on);

// 状态反转
// handle: [in] 控制句柄
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_toggle(io_led_handle_t handle);

// 设置亮度
// handle: [in] 控制句柄
// percent: [in] 百分比 (0-100)
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_set_percent(io_led_handle_t handle, uint8_t percent);

// 渐变
// handle: [in] 控制句柄
// percent: [in] 百分比 (0-100)
// max_fade_ms: [in] 最大渐变时间 (ms)
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_fade(io_led_handle_t handle, uint8_t percent, uint32_t max_fade_ms);

#endif //_IO_LED_DRIVER_H_
