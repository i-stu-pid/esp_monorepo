/** @file io_key_adc.h @brief ADC 分压按键配置、初始化、释放及阈值更新接口。 */
#ifndef _ADC_IO_KEY_H_
#define _ADC_IO_KEY_H_

//------------------------------------说明------------------------------------
// adc 按键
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

//------------------------------------宏定义------------------------------------

//------------------------------------重定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    uint16_t *trg_arr;      // 触发阈值 (可以先随便配置, 校准后填入校准值)
    uint8_t total;          // 总数
    uint8_t io;             // 引脚号
    uint8_t allow_dev;      // 允许偏差
    uint8_t priority;       // 任务优先级
    uint8_t sample_times;   // 单次采样次数
    uint8_t sample_wait_ms; // 采样间隔时间
    uint16_t millivolt_max; // 最大电压 (毫伏)
} io_key_adc_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 默认配置
// trg_arr: [in] 触发阈值数组 (可以先随便配置, 校准后填入校准值)
// total: [in] 总数
// io: [in] 引脚号
#define IO_KEY_ADC_CFG_DEFAULT(s_tgr_arr, s_total, s_io) { \
    .trg_arr = s_tgr_arr,                                  \
    .total = s_total,                                      \
    .io = s_io,                                            \
    .allow_dev = 100,                                      \
    .priority = 5,                                         \
    .sample_times = 10,                                    \
    .sample_wait_ms = 1,                                   \
    .millivolt_max = 3300,                                 \
}

// 初始化
// cfg: [in] 配置
// return: 控制句柄
extern io_key_t io_key_adc_init(const io_key_adc_cfg_t *cfg);

// 销毁
extern void io_key_adc_deinit(io_key_t handle);

// 更新阈值
// handle: [in] 控制句柄
// arr: [in] 阈值数组
extern esp_err_t io_key_adc_update(io_key_t handle, const uint16_t *arr);

#endif //_ADC_IO_KEY_H_
