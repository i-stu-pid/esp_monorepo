/** @file io_key_gpio.h @brief GPIO 按键引脚配置、初始化与释放接口。 */
#ifndef _GPIO_IO_KEY_H_
#define _GPIO_IO_KEY_H_

//------------------------------------说明------------------------------------
// gpio 按键
// 每个按键占用一个 gpio 引脚, 硬件层配置 io 输入、关闭中断
//
// 注意事项:
// - 轮询检测电平, 不支持多个按键同时按下

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "io_key_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------重定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 按键配置
typedef struct
{
    uint8_t io;    // 引脚号
    uint8_t level; // 按下时的有效电平
} io_key_gpio_item_t;

// 配置
typedef struct
{
    io_key_gpio_item_t *items; // 按键数组
    uint8_t total;             // 总数
    uint8_t priority;          // 任务优先级
    uint8_t reset_io_cfg;      // 重置引脚配置
    uint8_t reserved;          // 保留
} io_key_gpio_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 初始化
// cfg: [in] 配置
// return: [in] 控制句柄
extern io_key_t io_key_gpio_init(const io_key_gpio_cfg_t *cfg);

// 销毁
extern void io_key_gpio_deinit(io_key_t handle);

#endif //_GPIO_IO_KEY_H_
