/** @file io_led.c @brief 实现 LED 模式任务、渐变控制和自定义时序播放。 */
//------------------------------------说明------------------------------------
// led 亮灭控制任务 (可独立导入组件)
// 通过任务通知接收工作模式, 由任务循环执行

//------------------------------------引用------------------------------------
#include "io_led.h"
#include "io_led_driver.h"

#include <stdlib.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

//------------------------------------声明------------------------------------
// 任务执行
static void task_process(void *p_param);

//------------------------------------函数------------------------------------
// led 初始化
io_led_handle_t io_led_init(uint8_t pin, uint8_t active_high, uint8_t priority)
{
    // 初始化驱动
    io_led_handle_t handle = io_led_driver_init(pin, active_high);
    if (!handle)
    {
        return NULL;
    }

    // 创建任务
    BaseType_t ret = xTaskCreate(
        task_process,     // 任务函数
        handle->tag,      // 任务名称
        IO_LED_TASK_STACK,// 任务堆栈
        (void *)handle,   // 任务参数
        priority,         // 任务优先级
        &(handle->task)   // 任务句柄
    );
    if (ret != pdPASS)
    {
        free(handle);
        return NULL;
    }
    handle->mode = IO_LED_OFF;

    return handle;
}

// 只更新内置亮度, 不改变状态
esp_err_t io_led_set_precent_only(io_led_handle_t handle, uint8_t percent)
{
    if (percent == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    handle->percent = percent;
    return ESP_OK;
}

// 设置工作模式
esp_err_t io_led_set(io_led_handle_t handle, io_led_mode_e mode, uint8_t percent, uint16_t time_ms)
{
    if (mode == IO_LED_FADE && time_ms == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    // 发送通知
    uint32_t notice = 0;
    io_led_notice_t *p_notice = (io_led_notice_t *)&notice;
    p_notice->mode = mode;
    p_notice->percent = percent > 100 ? 100 : percent;
    p_notice->time_ms = time_ms;
    return (xTaskNotify(handle->task, notice, eSetValueWithOverwrite) == pdPASS) ? ESP_OK : ESP_FAIL;
}

// 播放自定义时序
esp_err_t io_led_play_sequence(io_led_handle_t handle, const io_led_step_t *steps, uint8_t step_count, bool loop)
{
    if (!handle || !steps || step_count == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }
    handle->seq_steps = steps;
    handle->seq_count = step_count;
    handle->seq_idx = 0;
    handle->seq_loop = loop ? 1 : 0;
    return io_led_set(handle, IO_LED_SEQUENCE, IO_LED_PRECENT_IGNORE, 0);
}

// 任务 (循环接收通知并执行对应工作模式)
static void task_process(void *p_param)
{
    io_led_handle_t handle = (io_led_handle_t)p_param;
    uint32_t notice;
    io_led_notice_t param = {0};
    int wait_ms = -1;

    while (1)
    {
        // 等待通知
        TickType_t ticks = (wait_ms < 0) ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
        if (xTaskNotifyWait(0, 0xFFFFFFFFUL, &notice, ticks) == pdPASS)
        {
            *(uint32_t *)&param = notice;
            // 提前更新 (闪烁/呼吸使用新亮度)
            if ((param.percent != IO_LED_PRECENT_IGNORE) && ((param.mode == IO_LED_TWINKLE) || (param.mode == IO_LED_BREATHING)))
            {
                handle->percent = param.percent;
            }
            // 反转
            if (param.mode == IO_LED_TOGGLE)
            {
                param.mode = io_led_is_turn_on(handle) ? IO_LED_OFF : IO_LED_ON;
            }
        }

        // 工作模式
        switch (param.mode)
        {
        case IO_LED_OFF: // 熄灭
            io_led_set_percent(handle, 0);
            if (param.time_ms == IO_LED_HOLD_MS)
            {
                wait_ms = -1;
            }
            else
            {
                wait_ms = param.time_ms;
                param.mode = IO_LED_ON;
                param.time_ms = IO_LED_HOLD_MS;
            }
            break;

        case IO_LED_ON: // 点亮
            io_led_set_percent(handle, param.percent == IO_LED_PRECENT_IGNORE ? handle->percent : param.percent);
            if (param.time_ms == IO_LED_HOLD_MS)
            {
                wait_ms = -1;
            }
            else
            {
                wait_ms = param.time_ms;
                param.mode = IO_LED_OFF;
                param.time_ms = IO_LED_HOLD_MS;
            }
            break;

        case IO_LED_FADE: // 渐变
            io_led_fade(handle, param.percent, param.time_ms);
            wait_ms = param.time_ms;
            param.mode = param.percent ? IO_LED_ON : IO_LED_OFF;
            param.time_ms = IO_LED_HOLD_MS;
            break;

        case IO_LED_TWINKLE: // 闪烁
            io_led_toggle(handle);
            wait_ms = param.time_ms;
            break;

        case IO_LED_BREATHING: // 呼吸
            io_led_fade(handle, io_led_is_turn_on(handle) ? 0 : handle->percent, param.time_ms);
            wait_ms = param.time_ms;
            break;

        case IO_LED_SEQUENCE: // 自定义时序
            if (handle->seq_steps && handle->seq_idx < handle->seq_count)
            {
                const io_led_step_t *step = &handle->seq_steps[handle->seq_idx];
                io_led_set_percent(handle, step->percent); // 瞬时设置亮度
                wait_ms = step->duration_ms;               // 保持
                handle->seq_idx++;
            }
            else if (handle->seq_loop)
            {
                handle->seq_idx = 0; // 循环重播
                wait_ms = 0;
            }
            else
            {
                wait_ms = -1; // 播放完成, 停止
            }
            break;

        default:
            ESP_LOGE(handle->tag, "mode %u not cover", param.mode);
            wait_ms = -1;
            break;
        }
    }
}
