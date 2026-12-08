/** @file io_pwm.h @brief LEDC PWM 引脚初始化、频率、占空比及渐变接口。 */
#ifndef _IO_PWM_H_
#define _IO_PWM_H_

//------------------------------------说明------------------------------------
// esp32 ledc (PWM) 配置, 将引脚与 ledc 通道/定时器绑定, 输出指定频率/占空比的 PWM
// 参考 arduino esp32 库 esp32-hal-ledc.c
//
// 使用方法:
//   1. io_pwm_init(pin, freq, active_high) 绑定引脚并配置定时器/通道
//   2. io_pwm_set_percent(pin, percent) 设置占空比
//   3. (可选) io_pwm_set_freq(pin, freq) 调整频率; io_pwm_fade(...) 渐变
//
// 应用示例:
//   - 无源蜂鸣器电子琴: io_pwm_set_freq() 换音符, io_pwm_set_percent(50) 发声 / (0) 停止
//   - LED 呼吸灯: io_pwm_fade() 渐变亮度
//
// 注意事项:
// - 频率越高, 分辨率越低 (由 find_suitable_duty_resolution 自动选择)
// - 若外部组件自行配置 ledc, 先用 io_pwm_occupy() 占用通道/定时器, 避免冲突

//------------------------------------引用------------------------------------
#include <stdint.h>
#include "esp_err.h"
#include "driver/ledc.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------函数------------------------------------
// 初始化 (将引脚与 ledc 通道/定时器绑定, 并配置频率)
// pin: [in] 引脚
// freq: [in] 输出频率 (Hz)
// active_high: [in] =true, 高电平有效
// return: =ESP_OK, 执行成功
extern esp_err_t io_pwm_init(const uint8_t pin, const uint32_t freq, const uint8_t active_high);

// 占用通道/定时器 (不配置 ledc, 由外部自行配置, 避免与 io_pwm 分配的通道冲突)
// pin: [in] 引脚
// p_channel: [out] 通道号
// p_timer: [out] 定时器
// return: =ESP_OK, 执行成功
extern esp_err_t io_pwm_occupy(uint8_t pin, ledc_channel_t *p_channel, ledc_timer_t *p_timer);

// 设置输出频率 (按新频率重新适配分辨率, 并保持当前占空比)
// pin: [in] 引脚
// freq_hz: [in] 频率 (需在当前分辨率可应用的范围内)
// return: 实际配置的频率 (=0, 配置失败)
extern uint32_t io_pwm_set_freq(uint8_t pin, uint32_t freq_hz);

// 设置占空比 (百分比)
// pin: [in] 引脚
// percent: [in] 百分比 (0-100)
// return: =ESP_OK, 执行成功
extern esp_err_t io_pwm_set_percent(uint8_t pin, uint8_t percent);

// 启动渐变 (渐入渐出)
// pin: [in] 引脚
// target_percent: [in] 目标百分比 (0-100)
// max_fade_time_ms: [in] 最大渐变时间 (毫秒)
// return: =ESP_OK, 执行成功
extern esp_err_t io_pwm_fade(uint8_t pin, uint8_t target_percent, uint32_t max_fade_time_ms);

#endif //_IO_PWM_H_
