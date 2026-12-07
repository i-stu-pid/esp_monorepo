#ifndef _IO_KEY_H_
#define _IO_KEY_H_

//------------------------------------说明------------------------------------
// 通用按键驱动 (可独立导入组件), 不支持多个按键同时按下
// 每种按键类型提供独立的初始化函数 (参考 espressif__button):
//   - io_key_gpio_init()   gpio 按键
//   - io_key_adc_init()    adc 按键
//   - io_key_touch_init()  触摸按键
// 无合适类型时, 可自行实现 get_press 后直接调用 io_key_listen_install() 安装监听
//
// 初始化完成后, 按键监听方法:
//   1. io_key_listen_register() 注册事件回调
//   2. io_key_listen_start() 开始监听

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "io_key_gpio.h"
#include "io_key_sample.h"
#include "io_key_listen.h"
#include "io_key_calibration.h"

//------------------------------------枚举------------------------------------
// 监听配置
typedef enum
{
    IO_KEY_INVALID = UINT8_MAX,   // 无效按键
    IO_KEY_DEFAULT_PRIORITY = 5,  // 默认监听任务优先级
} io_key_settings_e;

// 按键类型
typedef enum
{
    IO_KEY_TYPE_GPIO = 0, // gpio
    IO_KEY_TYPE_ADC,      // adc
    IO_KEY_TYPE_TOUCH,    // 触摸
    IO_KEY_TYPE_TOTAL,
} io_key_type_e;

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    uint8_t type;              // 类型 (io_key_type_e)
    uint8_t priority;          // 任务优先级
    uint8_t reserved[2];       // 保留
    SemaphoreHandle_t mutex;   // 互斥锁
    io_key_get_press_t get_press; // 获取按下的按键
    union
    {
        io_key_gpio_t p_gpio;     // gpio 按键
        io_key_sample_t p_sample; // adc/触摸按键
    } p_inner;
    io_key_listen_t p_listen; // 监听
    io_key_cal_t p_cal;       // 校准
} io_key_param_t;
// 控制句柄
typedef io_key_param_t *io_key_handle_t;

//------------------------------------初始化------------------------------------
// gpio 按键初始化
// gpio_cfg: [in] gpio 配置
// priority: [in] 监听任务优先级 (=0, 使用默认优先级)
// install_listen: [in] =true, 初始化后自动安装监听
// return: 控制句柄; =NULL, 失败
extern io_key_handle_t io_key_gpio_init(const io_key_gpio_cfg_t *gpio_cfg, uint8_t priority, bool install_listen);

// adc 按键初始化 (一个引脚绑定多个按键)
// sample_cfg: [in] 采样配置
// priority: [in] 监听任务优先级 (=0, 使用默认优先级)
// install_listen: [in] =true, 初始化后自动安装监听
// return: 控制句柄; =NULL, 失败
extern io_key_handle_t io_key_adc_init(const io_key_sample_cfg_t *sample_cfg, uint8_t priority, bool install_listen);

// 触摸按键初始化 (一个引脚绑定一个按键)
// sample_cfg: [in] 采样配置
// priority: [in] 监听任务优先级 (=0, 使用默认优先级)
// install_listen: [in] =true, 初始化后自动安装监听
// return: 控制句柄; =NULL, 失败
extern io_key_handle_t io_key_touch_init(const io_key_sample_cfg_t *sample_cfg, uint8_t priority, bool install_listen);

//------------------------------------通用------------------------------------
// 按键类型
// handle: [in] 控制句柄
// return: 按键类型 (io_key_type_e)
extern io_key_type_e io_key_get_type(io_key_handle_t handle);

// 获取按下的按键
// handle: [in] 控制句柄
// return: =IO_KEY_INVALID, 无按键按下; =else, 按下的按键索引/引脚号
uint8_t io_key_get_press(io_key_handle_t handle);

// 按键任务的互斥锁句柄
// handle: [in] 控制句柄
// return: 互斥锁句柄
extern SemaphoreHandle_t io_key_task_mutex(io_key_handle_t handle);

//------------------------------------监听------------------------------------
// 最大连按计数
// handle: [in] 控制句柄
// click_cnt_max: [in] 最大连按计数
extern void io_key_set_click_cnt_max(io_key_handle_t handle, uint8_t click_cnt_max);

// 注册/注销事件回调
// handle: [in] 控制句柄
// event_bitmap: [in] 要注册的事件位图 (io_key_lis_reg_event_bits_e, =IO_KEY_EVENT_NONE 注销)
// cb: [in] 回调函数 (=NULL, 注销)
// usr_data: [in] 回传用户参数
extern void io_key_listen_register(io_key_handle_t handle, uint8_t event_bitmap, io_key_listen_cb_t cb, void *usr_data);
#define io_key_listen_unregister(handle, event) io_key_listen_register(handle, IO_KEY_EVENT_NONE, NULL, NULL)

// 长按回调次数
// handle: [in] 控制句柄
// only_one: [in] =true, 触发长按后只回调 1 次; =false, 每次都会回调
extern void io_key_set_long_press_cb_times(io_key_handle_t handle, bool only_one);

// 启动监听
// handle: [in] 控制句柄
extern void io_key_listen_start(io_key_handle_t handle);

// 关闭监听
// handle: [in] 控制句柄
// wait_done: [in] =true, 等待任务结束
extern void io_key_listen_stop(io_key_handle_t handle, bool wait_done);

//------------------------------------校准------------------------------------
// 校准
// handle: [in] 控制句柄
// cb: [in] 校准回调函数 (允许为 NULL)
// usr_data: [in] 用户数据 (允许为 NULL)
// return: =ESP_OK, 执行成功
extern esp_err_t io_key_cal_start(io_key_handle_t handle, io_key_cal_cb_t cb, void *usr_data);

// 停止校准
// handle: [in] 控制句柄
extern void io_key_cal_stop(io_key_handle_t handle);

// 获取校准结果 (触发值)
// handle: [in] 控制句柄
// p_result: [out] 触发值 (长度 total)
extern void io_key_get_cal_result(io_key_handle_t handle, uint16_t *p_result);

// 等待校准完成
// handle: [in] 控制句柄
extern void io_key_wait_cal_done(io_key_handle_t handle);

// 是否在校准中
// handle: [in] 控制句柄
// return: =true, 在校准中
extern bool io_key_is_cal_running(io_key_handle_t handle);

#endif //_IO_KEY_H_
