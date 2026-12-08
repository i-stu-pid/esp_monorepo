/** @file io_adc.h @brief ADC1 通道初始化、原始采样及电压换算接口。 */
#ifndef _IO_ADC_H_
#define _IO_ADC_H_

//------------------------------------说明------------------------------------
// esp32 adc 驱动 (可独立导入组件)
// 只适用于 adc 单元1, 所有通道统一位宽和衰减, 便于校准方案处理
// 通过引脚号自动映射到 adc 单元/通道, 并内部创建校准方案
//
// 使用方法:
//   1. io_adc_init(pin, max_vol_mv);       // 配置指定引脚的 adc 通道 (放在需用到的组件初始化)
//   2. io_adc_get_raw(pin, &raw);          // 采样原始值
//   3. io_adc_raw_to_vol(pin, raw);        // 原始采样值转电压 (mv)
//
// 注意事项:
// - 只支持 adc 单元1 (单元2 会与 wifi 模块冲突)
// - 位宽固定为 12 位, 衰减根据各通道需要测量的最大电压自动适配 (只增不减)
// - max_vol_mv 为当前通道需要测量的最大电压 (mv); 若大于已配置的范围, 会调大衰减并重配已配置通道

//------------------------------------引用------------------------------------
#include <stdint.h>
#include "esp_err.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_ADC_INVALID_VAL = UINT16_MAX - 1, // 无效电压值
} io_adc_settings_e;

//------------------------------------函数------------------------------------
// adc 通道配置 (放在需要用到的组件初始化)
// pin: [in] adc 引脚号
// max_vol_mv: [in] 该通道需要测量的最大电压 (mv), 用于适配衰减等级
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t io_adc_init(uint8_t pin, uint16_t max_vol_mv);

// 原始采样最大值
// return: 当前位宽下的原始采样最大值 (=2^位宽-1); =0, 未初始化
extern uint16_t io_adc_get_raw_max(void);

// 采样原始值
// io_num: [in] adc 引脚号
// p_raw: [out] 原始采样值
// return: =ESP_OK, 执行成功; 其他, 失败
extern esp_err_t io_adc_get_raw(int io_num, int *p_raw);

// 原始采样值转电压值 (mv)
// io_num: [in] adc 引脚号
// raw: [in] 原始采样值
// return: 电压值 (mv); =IO_ADC_INVALID_VAL, 失败
extern uint16_t io_adc_raw_to_vol(uint8_t io_num, uint16_t raw);

#endif //_IO_ADC_H_
