/** @file io_key_listen.h @brief 按键事件类型、监听任务控制及回调注册接口。 */
#ifndef _IO_KEY_LISTEN_H_
#define _IO_KEY_LISTEN_H_

//------------------------------------说明------------------------------------
// 通用的按键监听驱动程序 (不支持多个按键同时按下)
// 在外部实现 io_key_get_press_idx_t() 函数, 用于获取按下的按键, 以适配不同类型的按键 (gpio/adc/touch)
//
// 初始化完成后, 按键监听方法:
//   1. 调用 io_key_listen_register() 注册事件回调
//   2. 调用 io_key_listen_start() 开始监听
//
// 注意事项:
// - 校准过程会占用按键互斥锁 (handle->mutex), 校准期间按键监听任务无法执行

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "io_key_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 事件
typedef enum
{
    IO_KEY_PRESS = 0,    // 按下
    IO_KEY_SINGLE_CLICK, // 单击
    IO_KEY_DOUBLE_CLICK, // 双击
    IO_KEY_COMBO_CLICK,  // 连击 (> 2)
    IO_KEY_LONG_PRESS,   // 长按
    IO_KEY_RELEASE,      // 释放
    IO_KEY_EVENT_TOTAL,  // 总数
} io_key_listen_event_e;

//------------------------------------结构体------------------------------------
// 按键索引获取接口
// usr_data: [in] 用户数据
// return: 按键索引 (=-1, 无按键按下)
typedef int8_t (*io_key_get_press_idx_t)(void *usr_data);

// 配置
typedef struct
{
    io_key_get_press_idx_t get_press_idx; // 按键索引获取接口
    void *usr_data;                       // 接口回传的用户数据
    uint32_t long_press_ms;               // 达到此值, 即为长按 (毫秒)
    uint8_t priority;                     // 任务优先级
    uint8_t long_cb_once;                 // 长按只回调一次
    uint8_t reserved[2];                  // 保留
} io_key_listen_cfg_t;

// 事件参数
typedef struct
{
    uint8_t event;     // 事件 (io_key_lis_reg_event_bits_e)
    uint8_t idx;       // 触发索引
    uint8_t click_cnt; // 连按计数
    uint8_t reserved;  // 保留
    uint32_t hold_ms;  // 最近一次按下保持时间 (毫秒)
} io_key_lisent_edata_t;

// 回调函数
// edata: [in] 事件参数
// udata: [in] 回传用户参数
typedef void (*io_key_listen_cb_func_t)(const io_key_lisent_edata_t *edata, void *udata);

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 默认配置
// cfg: [in] 按键索引获取接口
// get_press_idx: [in] 配置
// usr_data: [in] 接口回传的用户数据
// priority: [in] 任务优先级
extern void io_key_listen_set_default_cfg(io_key_listen_cfg_t *cfg, io_key_get_press_idx_t get_press_idx, void *usr_data, uint8_t priority);

// 初始化
// handle: [in] 控制句柄 (要单独使用 io_key_listen 时, 构造一个空的句柄传入即可)
// cfg: [in] 配置
// return: 执行结果 (=ESP_OK, 成功)
extern esp_err_t io_key_listen_init(io_key_t handle, io_key_listen_cfg_t *cfg);

// 注销
// handle: [in] 控制句柄
extern void io_key_listen_deinit(io_key_t handle);

// 运行中
// handle: [in] 控制句柄
// return: =true, 运行中
extern bool io_key_listen_is_running(io_key_t handle);

// 启动监听
// handle: [in] 控制句柄
extern esp_err_t io_key_listen_start(io_key_t handle);

// 关闭监听
// handle: [in] 控制句柄
// wait_done: [in] 阻塞等待停止
extern esp_err_t io_key_listen_stop(io_key_t handle, bool wait_done);

// 注册回调
// handle: [in] 控制句柄
// event: [in] 事件
// cb: [in] 回调函数 (=NULL 注销)
// udata: [in] 回传用户参数
// return: 执行结果
extern esp_err_t io_key_listen_register(io_key_t handle, io_key_listen_event_e event, io_key_listen_cb_func_t cb, void *udata);

// 注销回调
// handle: [in] 控制句柄
// event: [in] 事件
// return: 执行结果
#define io_key_listen_unregister(handle, event) io_key_listen_register(handle, event, NULL, NULL)

// 长按只回调一次
// handle: [in] 控制句柄
// once; [in] =true, 只回调一次; =false, 触发长按后, 约隔120ms回调一次
// return: 执行结果
extern esp_err_t io_key_listen_set_long_press_cb_once(io_key_t handle, bool once);

// 长按检测时间 (ms)
// handle: [in] 控制句柄
// press_ms: [in] 达到此值, 即为长按 (毫秒)
// return: 执行结果
extern esp_err_t io_key_listen_set_long_press_ms(io_key_t handle, uint32_t press_ms);

// 连击达到此值, 立即回调, 然后重新计数
// handle: [in] 控制句柄
// max: [in] 数值
// return: 执行结果
extern esp_err_t io_key_listen_set_combo_max(io_key_t handle, uint8_t max);

#endif //_IO_KEY_LISTEN_H_
