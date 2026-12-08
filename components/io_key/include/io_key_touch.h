/** @file io_key_touch.h @brief 触摸按键通道配置、初始化、释放及阈值更新接口。 */
#ifndef _TOUCH_IO_KEY_H_
#define _TOUCH_IO_KEY_H_

//------------------------------------说明------------------------------------
// touch 按键
// 一个引脚绑定多个按键, 利用电阻分压, 不同按键按下对应不同电压
//
// 注意事项:
// - 不支持多个按键同时按下

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "io_key_base.h"
#include "esp_touch_channel_pin.h"

//------------------------------------宏定义------------------------------------
// 触摸使能
#define ESP_TOUCH_EN_
#ifdef CONFIG_IDF_TARGET_ESP32C3
#undef ESP_TOUCH_EN_
#endif // CONFIG_IDF_TARGET_ESP32

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 按键配置
typedef struct
{
    uint8_t io;       // 引脚号
    uint16_t trigger; // 触发阈值 (可以先随便配置, 校准后填入校准值)
} io_key_touch_item_t;

// 配置
typedef struct
{
    io_key_touch_item_t *items; // 按键
    uint8_t total;              // 总数
    uint8_t allow_dev;          // 允许偏差
    uint8_t priority;           // 任务优先级
    uint8_t sample_times;       // 单次采样次数
    uint8_t sample_wait_ms;     // 采样间隔时间
    uint8_t reserved[3];        // 保留
} io_key_touch_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 默认配置
// trg_arr: [in] 触发阈值数组 (可以先随便配置, 校准后填入校准值)
// total: [in] 总数
// io: [in] 引脚号
#define IO_KEY_TOUCH_CFG_DEFAULT(s_items, s_total) { \
    .items = s_items,                                \
    .total = s_total,                                \
    .allow_dev = 250,                                \
    .priority = 5,                                   \
    .sample_times = 3,                               \
    .sample_wait_ms = 1,                             \
}

#ifdef ESP_TOUCH_EN_
// 初始化
// cfg: [in] 配置
// return: [in] 控制句柄
extern io_key_t io_key_touch_init(const io_key_touch_cfg_t *cfg);

// 销毁
extern void io_key_touch_deinit(io_key_t handle);

// 更新阈值
// handle: [in] 控制句柄
// arr: [in] 阈值数组
extern esp_err_t io_key_touch_update(io_key_t handle, const uint16_t *arr);
#endif // ESP_TOUCH_EN_

#endif //_TOUCH_IO_KEY_H_
