//------------------------------------说明------------------------------------
// 常规按键 (连接到普通 gpio 引脚)
// 每个按键占用一个 gpio 引脚, 硬件层配置 io 输入、关闭中断
//
// 注意事项:
// - 轮询检测电平, 不支持多个按键同时按下 (由 key 组件统一处理)
// - 有效电平由 io_key_gpio_cfg_t.p_active_level 指定

//------------------------------------引用------------------------------------
#include "io_key.h"
#include "io_key_priv.h"

//------------------------------------宏定义------------------------------------

//------------------------------------全局变量------------------------------------
// 组件标记
// static const char *TAG = "io_key";

//------------------------------------外部函数------------------------------------
extern void io_key_gpio_hal_init(io_key_gpio_t inner);
extern int io_key_gpio_hal_get_io_level(uint8_t pin);

//------------------------------------声明------------------------------------
#define get_global_handle(handle) ((io_key_handle_t)(handle))
#define get_inner_handle(handle) (get_global_handle(handle)->p_inner.p_gpio)
static io_key_gpio_t param_init(const io_key_gpio_cfg_t *p_cfg, io_key_handle_t handle);

//------------------------------------函数------------------------------------
// 初始化
void io_key_gpio_setup(const io_key_gpio_cfg_t *p_cfg, void *v_handle)
{
    io_key_handle_t handle = get_global_handle(v_handle);
    handle->get_press = io_key_gpio_get_press; // 获取按下的按键

    // 运行参数
    io_key_gpio_t inner = param_init(p_cfg, handle);

    // 硬件层
    io_key_gpio_hal_init(inner);
}

// 参数初始化 (申请运行参数并按配置填充引脚/有效电平)
// p_cfg: [in] 配置
// handle: [in] 控制句柄 (io_key_handle_t)
// return: 底层控制句柄 (io_key_gpio_t)
static io_key_gpio_t param_init(const io_key_gpio_cfg_t *p_cfg, io_key_handle_t handle)
{
    // 申请
    io_key_gpio_t inner = malloc(sizeof(io_key_gpio_param_t));
    ESP_ERROR_CHECK(inner ? ESP_OK : ESP_FAIL);

    // 绑定
    handle->p_inner.p_gpio = inner;

    // 配置
    inner->total = p_cfg->total;                                    // 总数
    inner->p_item = malloc(sizeof(io_key_gpio_item_t) * inner->total); // 申请
    ESP_ERROR_CHECK(inner->p_item ? ESP_OK : ESP_FAIL);
    for (uint8_t i = 0; i < inner->total; i++)
    {
        inner->p_item[i].pin = p_cfg->p_pin_array[i];             // 引脚
        inner->p_item[i].active_level = p_cfg->p_active_level[i]; // 有效电平
    }
    return inner;
}

// 获取按下的按键索引
uint8_t io_key_gpio_get_press(void *v_handle)
{
    io_key_gpio_t inner = get_inner_handle(v_handle);
    for (uint8_t i = 0; i < inner->total; i++)
    {
        io_key_gpio_item_t *p_item = &(inner->p_item[i]);
        if (io_key_gpio_hal_get_io_level(p_item->pin) == p_item->active_level)
        {
            return i;
        }
    }
    return IO_KEY_INVALID;
}
