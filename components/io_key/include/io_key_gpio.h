#ifndef _GPIO_IO_KEY_H_
#define _GPIO_IO_KEY_H_

//------------------------------------说明------------------------------------
// 常规按键 (连接到普通 gpio 引脚)
// 每个按键占用一个 gpio 引脚, 硬件层将引脚配置为输入并关闭中断 (由上层监听任务轮询电平)
//
// 注意事项:
// - 不支持多个按键同时按下 (由 key 组件统一处理)
// - 按下有效电平由 io_key_gpio_cfg_t.p_active_level 指定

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

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    const uint8_t *p_pin_array;    // 引脚号
    const uint8_t *p_active_level; // 按下时的有效电平
    uint8_t total;                 // 总数
    uint8_t reserved[3];           // 保留
} io_key_gpio_cfg_t;

// 单个
typedef struct
{
    uint8_t pin;          // 引脚号
    uint8_t active_level; // 按下时的有效电平
} io_key_gpio_item_t;

// 运行参数
typedef struct
{
    io_key_gpio_item_t *p_item; // 项
    uint8_t total;           // 总数
    uint8_t reserved[3];     // 保留
} io_key_gpio_param_t;
// 控制句柄
typedef io_key_gpio_param_t *io_key_gpio_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 初始化 (配置硬件层 io 输入关中断, 并绑定获取按下按键接口)
// cfg: [in] 配置
// v_handle: [in] 控制句柄 (io_key_handle_t)
extern void io_key_gpio_setup(const io_key_gpio_cfg_t *cfg, void *v_handle);

// 获取按下的按键索引
// v_handle: [in] 控制句柄 (io_key_handle_t)
// return: =IO_KEY_INVALID, 无按键按下; =else, 按下的按键索引
extern uint8_t io_key_gpio_get_press(void *v_handle);

#endif //_GPIO_IO_KEY_H_
