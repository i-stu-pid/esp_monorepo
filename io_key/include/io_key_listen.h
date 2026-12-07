#ifndef _IO_KEY_LISTEN_H_
#define _IO_KEY_LISTEN_H_

//------------------------------------说明------------------------------------
// 通用的按键监听驱动程序 (不支持多个按键同时按下)
// 在外部实现 io_key_get_press_t() 函数, 用于获取按下的按键, 以适配不同类型的按键 (gpio/adc/touch)
//
// 初始化完成后, 按键监听方法:
//   1. 调用 io_key_listen_register() 注册事件回调
//   2. 调用 io_key_listen_start() 开始监听
//
// 注意事项:
// - 监听任务轮询周期为 IO_KEY_LISTEN_TICK_MS (20ms)
//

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
    IO_KEY_LISTEN_TICK_MS = 20,                                             // 切片时间 (ms) (一个滴答)
    IO_KEY_LONG_KEEP_TICK_MS = SECOND_TO_MS(1.5),                           // 识别为长按保持的时间 (ms)
    IO_KEY_LONG_KEEP_TICK_MAX = IO_KEY_LONG_KEEP_TICK_MS / IO_KEY_LISTEN_TICK_MS, // 识别为长按保持的滴答计数
    IO_KEY_MULTI_CLICK_WAIT_TICK_MAX = 10,                                  // 识别为连击的滴答计数
    IO_KEY_MULTI_CLICK_MAX = 255,                                           // 连击记录的最大值
    IO_KEY_LISTEN_TASK_STACK = 1024 * 4,                                    // 任务堆栈
} io_key_listen_settings_e;

// 按键状态
typedef enum
{
    IO_KEY_PRESS = 0,    // 按下
    IO_KEY_SINGLE_CLICK, // 单击
    IO_KEY_DOUBLE_CLICK, // 双击
    IO_KEY_COMBO_CLICK,  // 连击
    IO_KEY_LONG_PRESS,   // 长按
    IO_KEY_RELEASE,      // 释放
    IO_KEY_WAIT_PRESS,   // 等待按下
    IO_KEY_CLICK,        // 单击/连击完成
    IO_KEY_WAIT_READY,   // 等待就绪
    IO_KEY_WAIT_RELEASE, // 等待释放
    IO_KEY_IDLE,         // 空闲 (无事件触发)
} io_key_lis_private_state_e;

// 可注册回调事件
typedef enum
{
    IO_KEY_EVENT_NONE = 0,                                                                            // 无事件
    IO_KEY_EVENT_PRESS = BIT(IO_KEY_PRESS),                                                              // 按下
    IO_KEY_EVENT_SINGLE_CLICK = BIT(IO_KEY_SINGLE_CLICK),                                                // 单击
    IO_KEY_EVENT_DOUBLE_CLICK = BIT(IO_KEY_DOUBLE_CLICK),                                                // 双击
    IO_KEY_EVENT_COMBO_CLICK = BIT(IO_KEY_COMBO_CLICK),                                                  // 连击
    IO_KEY_EVENT_ANY_CLICK = IO_KEY_EVENT_SINGLE_CLICK | IO_KEY_EVENT_DOUBLE_CLICK | IO_KEY_EVENT_COMBO_CLICK, // 任意连击 (单击/双击/多击)
    IO_KEY_EVENT_LONG_PRESS = BIT(IO_KEY_LONG_PRESS),                                                    // 长按
    IO_KEY_EVENT_RELEASE = BIT(IO_KEY_RELEASE),                                                          // 释放
    IO_KEY_EVENT_ALL = 0xFF,
} io_key_lis_reg_event_bits_e;

// 通知值
typedef enum
{
    IO_KEY_LISTEN_NOTICE_STOP,  // 停止
    IO_KEY_LISTEN_NOTICE_START, // 运行
} io_key_listen_notice_e;

//------------------------------------结构体------------------------------------
// 获取按下的按键
// handle: [in] 控制句柄 (io_key_handle_t)
// return: =IO_KEY_INVALID, 无按键按下; =else, 对于adc按键, 对应数组索引; 对于gpio按键, 对应引脚号
typedef uint8_t (*io_key_get_press_t)(void *handle);

// 安装配置 (4字节对齐)
typedef struct
{
    io_key_get_press_t get_press; // 获取按下的按键
    uint8_t priority;          // 优先级
    uint8_t reserved[3];       // 保留
} io_key_lis_cfg_t;

// 回传参数 (4字节对齐)
typedef struct
{
    void *handle;           // 控制句柄
    uint8_t reserved;       // 保留
    uint8_t key;            // 触发按键
    uint8_t event;          // 事件 (io_key_lis_reg_event_bits_e)
    uint8_t click_cnt;      // 连按计数
    uint32_t keep_tick_cnt; // 最近一次长按保持滴答计数
} io_key_lis_edata_t;

// 回调函数
// edata: [in] 事件参数
// udata: [in] 回传用户参数
typedef void (*io_key_listen_cb_t)(const io_key_lis_edata_t *edata, void *udata);

// 回调配置
typedef struct
{
    io_key_listen_cb_t func; // 回调函数
    void *udata;          // 回传用户参数
} io_key_listen_cb_cfg_t;

// 运行参数
typedef struct
{
    io_key_get_press_t get_press;   // 获取按下的按键
    TaskHandle_t task;           // 任务句柄
    EventGroupHandle_t eg;       // 事件组
    uint8_t priority;            // 优先级
    uint8_t state;               // 状态 (io_key_lis_private_state_e)
    uint8_t key;                 // 检测到按下的按键号 (对于adc按键, 对应数组索引; 对于gpio按键, 对应引脚号)
    uint8_t temp_key;            // 临时记录, 用于消抖
    uint32_t keep_tick_cnt;      // 长按保持滴答计数 (IO_KEY_LONG_KEEP_TICK_MAX)
    uint8_t long_cb_once_en : 1; // 只触发一次长按回调
    uint8_t wait_tick_cnt : 7;   // 连击等待滴答计数 (IO_KEY_MULTI_CLICK_WAIT_TICK_MAX)
    uint8_t click_cnt;           // 连按计数 (click_cnt_max)
    uint8_t click_cnt_max;       // 连按记录界限
    uint8_t event_bitmap;        // 注册回调事件
    io_key_listen_cb_cfg_t cb;      // 回调
} io_key_listen_param_t;
// 控制句柄
typedef io_key_listen_param_t *io_key_listen_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 安装
// p_cfg: [in] 配置
// handle: [in] 控制句柄 (io_key_handle_t)
// return: =ESP_OK, 执行成功
extern esp_err_t io_key_listen_install(io_key_lis_cfg_t *p_cfg, void *handle);

// 运行时更新回调 (非阻塞, 不停止监听任务)
// 可在按键回调内部调用 (例如屏幕加载后注册该屏幕的专属按键处理), 不会死锁
// 注意: 内部直接修改回调节点, 只允许在初始化完成后、且不与回调并发的地方调用 (回调内部本身是安全的)
// handle: [in] 控制句柄 (io_key_handle_t)
// event_bitmap: [in] 事件位图 (io_key_lis_reg_event_bits_e)
// cb: [in] 回调函数, NULL 表示注销
// udata: [in] 回传用户参数
extern void io_key_listen_set_cb(void *handle, uint8_t event_bitmap, io_key_listen_cb_t cb, void *udata);

#endif //_IO_KEY_LISTEN_H_
