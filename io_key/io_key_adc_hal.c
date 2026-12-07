//------------------------------------说明------------------------------------
// adc按键 硬件层配置
// 需实现以下函数:
// 1. hal_init()
// 2. hal_get_raw()
//
// 注意事项:
// - 采样次数固定为 10 次 (取均值), 允许偏差 100

//------------------------------------引用------------------------------------
#include "io_key_sample.h"
#include "io_key_priv.h"
#include "io_adc.h"

//------------------------------------宏定义------------------------------------
// adc 按键分压电路的最大测量电压 (mv), 用于适配衰减等级
#define ADC_IO_KEY_MAX_VOL_MV (3300)

//------------------------------------全局变量------------------------------------
// static const char *TAG_HAL = "adc_k_hal";

//------------------------------------外部函数------------------------------------

//------------------------------------声明------------------------------------
static esp_err_t adc_hal_get_raw(uint8_t pin, uint16_t *p_val);

//------------------------------------函数------------------------------------
// 初始化 (配置采样参数, 并初始化 adc)
// inner: [in] 控制句柄 (io_key_sample_t)
void io_key_adc_hal_init(io_key_sample_t inner)
{
    // 配置
    inner->allow_dev = 100;               // 允许偏差
    inner->sample_times = 10;             // 采样次数
    inner->hal_get_raw = adc_hal_get_raw; // 硬件获取单次采样值

    // 初始化
    io_adc_init(inner->p_item[0].pin, ADC_IO_KEY_MAX_VOL_MV);
}

// 获取单次采样值
// pin: [in] 引脚
// p_val: [out] 采样值
// return: =ESP_OK, 执行成功; =else, 执行失败
static esp_err_t adc_hal_get_raw(uint8_t pin, uint16_t *p_val)
{
    int raw;
    esp_err_t ret = io_adc_get_raw(pin, &raw);
    *p_val = raw;
    return ret;
}
