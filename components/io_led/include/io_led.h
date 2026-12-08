/** @file io_led.h @brief LED 亮度、工作模式和自定义时序控制接口。 */
#ifndef _IO_LED_H_
#define _IO_LED_H_

//------------------------------------说明------------------------------------
// led 灯珠驱动 (可独立导入组件)
// 通过 pwm 占空比调光, 支持 点亮/熄灭/渐变/闪烁/呼吸/自定义时序
//
// 使用方法:
//   1. io_led_handle_t led = io_led_init(pin, active_high, priority);
//   2. io_led_set(led, IO_LED_ON, 80, IO_LED_HOLD_MS);     // 点亮 80%
//   3. io_led_set(led, IO_LED_FADE, 0, 1000);              // 1s 渐灭
//   4. io_led_play_sequence(led, steps, cnt, true);        // 播放自定义时序
//
// 注意事项:
// - 亮度通过 pwm 占空比调控, 渐变由 io_pwm_fade 实现

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_LED_PWM_FREQ = 1000, // 频率 Hz (频率越高, 分辨率越低)
} io_led_cfg_e;

// 任务配置
typedef enum
{
    IO_LED_TASK_STACK = 1024 * 3, // 任务堆栈
} io_led_task_cfg_e;

// 工作模式
typedef enum
{
    IO_LED_OFF = 0,   // 熄灭
    IO_LED_ON,        // 点亮
    IO_LED_FADE,      // 渐变
    IO_LED_TOGGLE,    // 反转
    IO_LED_TWINKLE,   // 闪烁
    IO_LED_BREATHING, // 呼吸
    IO_LED_SEQUENCE,  // 自定义时序
} io_led_mode_e;

// 参数
typedef enum
{
    IO_LED_PRECENT_IGNORE = 0, // 忽略 (使用内置亮度)
    IO_LED_HOLD_MS = 0,        // 保持 (持续该状态)
} io_led_param_e;

//------------------------------------结构体------------------------------------
// 时序步骤 (自定义亮/灭/亮度时序)
typedef struct
{
    uint8_t percent;      // 目标亮度 (0-100)
    uint16_t duration_ms; // 渐变到该亮度的时间 (ms)
} io_led_step_t;

// 控制参数
typedef struct io_led_t
{
    char tag[8];                    // 组件名称 (led_pin)
    uint8_t pin;                    // 引脚
    uint8_t percent;                // 亮度百分比 (不会为0)
    uint8_t is_on;                  // 点亮状态
    uint8_t mode;                   // 运行模式
    TaskHandle_t task;              // 任务句柄
    const io_led_step_t *seq_steps; // 时序步骤数组 (播放期间需保持有效)
    uint8_t seq_count;              // 步骤数
    uint8_t seq_idx;                // 当前步骤索引
    uint8_t seq_loop;               // 循环播放
} io_led_t;
// 控制句柄
typedef io_led_t *io_led_handle_t;

// 通知 (uint32_t)
typedef struct
{
    uint8_t mode;     // 工作模式 (io_led_mode_e)
    uint8_t percent;  // 亮度百分比
    uint16_t time_ms; // 时间间隔 (ms)
} io_led_notice_t;

//------------------------------------函数------------------------------------
// led 初始化 (初始化驱动并创建控制任务)
// pin: [in] 引脚
// active_high: [in] =true, 高电平点亮
// priority: [in] 任务优先级
// return: 控制句柄
extern io_led_handle_t io_led_init(uint8_t pin, uint8_t active_high, uint8_t priority);

// 只更新内置亮度, 不改变状态
// handle: [in] 控制句柄
// percent: [in] 新的亮度百分比 (=0, 无效)
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_set_precent_only(io_led_handle_t handle, uint8_t percent);

// 设置工作模式
// handle: [in] 控制句柄
// mode: [in] 工作模式
// percent: [in] 亮度百分比 (mode=IO_LED_FADE 外 percent=0 被忽略)
// time_ms: [in] 时间 (ms) (=0, 保持)
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_set(io_led_handle_t handle, io_led_mode_e mode, uint8_t percent, uint16_t time_ms);

// 播放自定义时序 (亮/灭/亮度按步骤渐变)
// handle: [in] 控制句柄
// steps: [in] 步骤数组 (播放期间需保持有效)
// step_count: [in] 步骤数
// loop: [in] =true, 循环播放; =false, 播放一次后停止
// return: =ESP_OK, 执行成功
extern esp_err_t io_led_play_sequence(io_led_handle_t handle, const io_led_step_t *steps, uint8_t step_count, bool loop);

// led 是否点亮
// handle: [in] 控制句柄
// return: =true, 点亮
extern bool io_led_is_turn_on(io_led_handle_t handle);

// led 当前亮度百分比
// handle: [in] 控制句柄
// return: 亮度百分比
extern uint8_t io_led_get_percent(io_led_handle_t handle);

#endif //_IO_LED_H_
