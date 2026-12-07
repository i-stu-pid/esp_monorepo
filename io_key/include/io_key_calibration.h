#ifndef _IO_KEY_CAL_H_
#define _IO_KEY_CAL_H_

//------------------------------------说明------------------------------------
// 按键校准
// 建议在上电初始化时调用, 确保无任意按键按下
// 适用于 adc按键 以及 触摸按键
// 使用方法:
//   1. io_key_cal_install() 安装
//   2. io_key_cal_start() 开始校准
//   3. io_key_wait_cal_done() 等待校准结束
//
// 注意事项:
// - 校准结果通过 io_key_cal_cfg_t.result_cb 回调返回 (p_static/p_trigger)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_bit_defs.h"
#include "freertos/FreeRTOS.h"
#ifndef SECOND_TO_MS
#define SECOND_TO_MS(n) ((uint32_t)(1000UL * (n)))
#endif

//------------------------------------宏定义------------------------------------

//------------------------------------重定义------------------------------------

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_KEY_CAL_SAMPLE_TIMES = 10,                                             // 采样次数
    IO_KEY_CAL_TICK_MS = 20,                                                  // 切片时间 (ms) (一个滴答)
    IO_KEY_CAL_WAIT_READY_MS = SECOND_TO_MS(1),                               // 等待稳定 (ms)
    IO_KEY_CAL_WAIT_READY_TICK_CNT = IO_KEY_CAL_WAIT_READY_MS / IO_KEY_CAL_TICK_MS, // 等待稳定滴答计数
    IO_KEY_CAL_TASK_STACK = 1024 * 4,                                         // 任务堆栈
    IO_KEY_CAL_INVALID_VAL = UINT16_MAX,                                      // 无效值
    IO_KEY_CAL_ERR_CNT_MAX = 5,                                               // 最大出错次数
} io_key_cal_settings_e;

// 状态
typedef enum
{
    IO_KEY_CAL_RECORD_NONE,       // 记录无按键按下时的值
    IO_KEY_CAL_RECORD_NONE_AGAIN, // 再次记录无按键按下时的值
    IO_KEY_CAL_WAIT_PRESS,        // 等待按下
    IO_KEY_CAL_WAIT_PRESS_AGAIN,  // 等待重按
    IO_KEY_CAL_WAIT_READY,        // 等待就绪
    IO_KEY_CAL_WAIT_RELEASE,      // 等待释放
    IO_KEY_CAL_UPDATE_FAIL,       // 更新失败
    IO_KEY_CAL_DONE,              // 校准完毕
    IO_KEY_CAL_FAIL_DONE,         // 出错过多退出
} io_key_cal_state_e;

// 通知值
typedef enum
{
    IO_KEY_CAL_NOTICE_STOP,  // 停止
    IO_KEY_CAL_NOTICE_START, // 运行
} io_key_cal_notice_e;

// 事件组
typedef enum
{
    IO_KEY_CAL_RUNNING_BIT = BIT(0), // 校准事件标志位
} io_key_cal_event_group_bits_e;

//------------------------------------结构体------------------------------------
// 单个按键采样值获取接口
// handle: [in] 控制句柄 (io_key_handle_t)
// key: [in] 按键索引
// sample_times: [in] 采样次数
// return: 数据值
typedef uint16_t (*io_key_get_raw_t)(void *handle, uint8_t key, uint8_t sample_times);

// 校准结果回调
// handle: [in] 控制句柄 (io_key_handle_t)
// p_static: [out] 静态值
// p_trigger: [out] 触发值
typedef void (*io_key_cal_result_cb_t)(void *handle, const uint16_t *p_static, const uint16_t *p_trigger);

// 配置
typedef struct
{
    io_key_get_raw_t get_raw;         // 单个按键采样值获取接口
    uint8_t total;                 // 总数
    uint8_t priority;              // 任务优先级
    uint8_t dev_val;               // 允许偏差
    uint8_t val_is_only;           // 每个按键的值都不相同 (adc按键)
    io_key_cal_result_cb_t result_cb; // 校准结果回调
    const uint16_t *p_static;      // 静态值 (理论值, 允许为NULL)
    const uint16_t *p_trigger;     // 触发值 (理论值, 允许为NULL)
} io_key_cal_cfg_t;

// 回调函数
// handle: [in] 控制句柄 (io_key_handle_t)
// state: [in] 状态
// tips: [in] 调试信息
// usr_data: [in] 用户数据
typedef void (*io_key_cal_cb_t)(void *handle, io_key_cal_state_e state, const char *tips, void *usr_data);

// 运行参数
typedef struct
{
    io_key_get_raw_t get_raw;          // 单个按键采样值获取接口
    io_key_cal_result_cb_t result_cb;  // 校准结果回调
    uint8_t total;                  // 总数
    uint8_t dev_val;                // 允许偏差
    uint8_t priority;               // 任务优先级
    uint8_t val_is_only;            // 每个按键的值都不相同 (adc按键)
    uint16_t *p_static;             // 静态值
    uint16_t *p_trigger;            // 触发值
    EventGroupHandle_t event_group; // 事件组
    TaskHandle_t task;              // 任务句柄
    io_key_cal_cb_t cb;                // 事件回调
    void *usr_data;                 // 用户数据
    uint8_t key;                    // 当前校准的按键
    uint8_t state;                  // 状态
    uint8_t keep_tick_cnt;          // 长按保持滴答计数
    uint8_t err_cnt;                // 出错计数
} io_key_cal_param_t;
// 控制句柄
typedef io_key_cal_param_t *io_key_cal_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 安装
// p_cfg: [in] 配置
// handle: [in] 控制句柄 (io_key_handle_t)
// return: =ESP_OK, 执行成功
extern esp_err_t io_key_cal_install(io_key_cal_cfg_t *p_cfg, void *handle);

#endif //_IO_KEY_CAL_H_
