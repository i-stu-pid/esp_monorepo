//------------------------------------说明------------------------------------
// 常规按键 硬件层配置
// 将按键引脚配置为 gpio 输入, 关闭中断 (由上层监听任务轮询电平)
//
// 注意事项:
// - 上拉/下拉方向取决于 active_level: 高有效 -> 下拉, 低有效 -> 上拉

//------------------------------------引用------------------------------------
#include "io_key_gpio.h"
#include "io_key_priv.h"
#include "driver/gpio.h"

//------------------------------------宏定义------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------外部函数------------------------------------

//------------------------------------声明------------------------------------

//------------------------------------函数------------------------------------
// 引脚初始化 (输入 关中断)
// inner: [in] 控制句柄 (io_key_gpio_t)
void io_key_gpio_hal_init(io_key_gpio_t inner)
{
    io_key_gpio_item_t *p_item;
    gpio_config_t io_cfg;
    for (uint8_t i = 0; i < inner->total; i++)
    {
        p_item = &(inner->p_item[i]);
        // 重置
        // ESP_ERROR_CHECK(gpio_reset_pin(p_item->pin));
        // 配置
        io_cfg.pin_bit_mask = BIT(p_item->pin);                                                    // 引脚
        io_cfg.mode = GPIO_MODE_INPUT;                                                             // 模式
        io_cfg.pull_up_en = p_item->active_level ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE;       // 上拉
        io_cfg.pull_down_en = p_item->active_level ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE; // 下拉
        io_cfg.intr_type = GPIO_INTR_DISABLE;                                                      // 中断
        ESP_ERROR_CHECK(gpio_config(&io_cfg));
    }
}

// 获取电平状态
// pin: [in] 引脚
// return: 引脚电平 (0/1)
int io_key_gpio_hal_get_io_level(uint8_t pin)
{
    return gpio_get_level((gpio_num_t)pin);
}
