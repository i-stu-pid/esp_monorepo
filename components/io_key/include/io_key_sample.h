#ifndef _SAMPLE_IO_KEY_H_
#define _SAMPLE_IO_KEY_H_

//------------------------------------说明------------------------------------
// 采样类型的按键
//   按键按下, 引脚获取到的值是浮动的, 不是高低电平
//   例如: adc按键 或 esp32触摸按键
// 说明:
//   adc按键: 一个引脚绑定多个按键, 根据分压值区分哪个按键按下 (不同的按键的采样值必不相同)
//   触摸按键: 一个引脚绑定一个按键, 逐个采样, 达到触发阈值即为按下 (不同的按键, 采样值可能相同)
//
// 注意事项:
// - 触摸按键仅支持 SOC_TOUCH_SENSOR_VERSION == 2 (ESP32-S2 / ESP32-S3), ESP32C3 已禁用触摸 (ESP_TOUCH_EN_ 未定义)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_bit_defs.h"
#include "freertos/FreeRTOS.h"
#ifndef SECOND_TO_MS
#define SECOND_TO_MS(n) ((uint32_t)(1000UL * (n)))
#endif
#include "io_sample.h"

//------------------------------------宏定义------------------------------------
// esp32触摸按键
#define ESP_TOUCH_EN_
#ifdef CONFIG_IDF_TARGET_ESP32C3
#undef ESP_TOUCH_EN_
#endif // CONFIG_IDF_TARGET_ESP32

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    const uint16_t *p_trigger_array; // 触发阈值 (可以先随便配置, 校准后填入校准值)
    const uint8_t *p_pin_array;      // 引脚
    uint8_t total;                   // 总数
    uint8_t is_one_pin;              // =true, 一个引脚绑定多个按键 (adc按键)
    uint8_t reserved[2];             // 保留
} io_key_sample_cfg_t;

// 单个
typedef struct
{
    uint8_t pin;      // 引脚号/通道号
    uint16_t trigger; // 触发阈值
} io_key_sample_item_t;

// 获取单次采样值
// pin: [in] 引脚号/通道号 (取决于 io_key_sample_cfg_t -> p_pin_array 的配置)
// p_val: [out] 采样值
// return: =ESP_OK, 执行成功; =ESP_FAIL, 执行失败
typedef esp_err_t (*io_key_hal_get_raw_t)(uint8_t pin, uint16_t *p_val);

// 运行参数
typedef struct
{
    io_key_hal_get_raw_t hal_get_raw; // 硬件获取单次采样值
    uint16_t allow_dev;        // 允许偏差
    uint8_t total;             // 总数
    uint8_t sample_times;      // 采样次数
    uint8_t is_one_pin;        // =true, 一个引脚绑定多个按键 (adc按键)
    uint8_t reserved[3];       // 保留
    io_key_sample_item_t *p_item; // 项
    io_sample_t sample;        // 采样情况
} io_key_sample_param_t;
// 控制句柄
typedef io_key_sample_param_t *io_key_sample_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 初始化 (申请运行参数, 安装采样与校准, 并绑定获取按下按键接口)
// cfg: [in] 配置
// handle: [in] 控制句柄 (io_key_handle_t)
extern void io_key_sample_setup(const io_key_sample_cfg_t *cfg, void *handle);

#endif //_SAMPLE_IO_KEY_H_
