//------------------------------------说明------------------------------------
// 通用按键驱动 (可独立导入组件), 不支持多个按键同时按下
// 每种按键类型提供独立的初始化函数 (参考 espressif__button)

//------------------------------------引用------------------------------------
#include "io_key.h"

#include <stdlib.h>

//------------------------------------声明------------------------------------
// 创建控制句柄 (公共部分: 申请 + 互斥锁)
static io_key_handle_t create_handle(io_key_type_e type, uint8_t priority);
// 安装监听
static void s_install_listen(io_key_handle_t handle);

//------------------------------------函数------------------------------------
// 创建控制句柄
static io_key_handle_t create_handle(io_key_type_e type, uint8_t priority)
{
    io_key_handle_t handle = (io_key_handle_t)calloc(1, sizeof(io_key_param_t)); // 必须初始化为 0
    if (!handle)
    {
        return NULL;
    }

    // 基础
    handle->type = type;
    handle->priority = priority ? priority : IO_KEY_DEFAULT_PRIORITY;

    // 互斥锁
    handle->mutex = xSemaphoreCreateMutex();
    if (!handle->mutex)
    {
        free(handle);
        return NULL;
    }
    xSemaphoreGive(handle->mutex);
    return handle;
}

// 安装监听 (组装监听配置并安装)
static void s_install_listen(io_key_handle_t handle)
{
    io_key_lis_cfg_t lis_cfg;
    lis_cfg.get_press = handle->get_press; // 获取按下的按键
    lis_cfg.priority = handle->priority;   // 任务优先级
    io_key_listen_install(&lis_cfg, handle);
}

// gpio 按键初始化
io_key_handle_t io_key_gpio_init(const io_key_gpio_cfg_t *gpio_cfg, uint8_t priority, bool install_listen)
{
    io_key_handle_t handle = create_handle(IO_KEY_TYPE_GPIO, priority);
    if (!handle)
    {
        return NULL;
    }
    io_key_gpio_setup(gpio_cfg, handle);
    if (install_listen)
    {
        s_install_listen(handle);
    }
    return handle;
}

// adc 按键初始化
io_key_handle_t io_key_adc_init(const io_key_sample_cfg_t *sample_cfg, uint8_t priority, bool install_listen)
{
    io_key_handle_t handle = create_handle(IO_KEY_TYPE_ADC, priority);
    if (!handle)
    {
        return NULL;
    }
    io_key_sample_setup(sample_cfg, handle);
    if (install_listen)
    {
        s_install_listen(handle);
    }
    return handle;
}

// 触摸按键初始化
io_key_handle_t io_key_touch_init(const io_key_sample_cfg_t *sample_cfg, uint8_t priority, bool install_listen)
{
    io_key_handle_t handle = create_handle(IO_KEY_TYPE_TOUCH, priority);
    if (!handle)
    {
        return NULL;
    }
    io_key_sample_setup(sample_cfg, handle);
    if (install_listen)
    {
        s_install_listen(handle);
    }
    return handle;
}

// 按键类型
io_key_type_e io_key_get_type(io_key_handle_t handle)
{
    return (io_key_type_e)(handle->type);
}

// 获取按下的按键
uint8_t io_key_get_press(io_key_handle_t handle)
{
    return handle->get_press(handle);
}

// 按键任务的互斥锁句柄
SemaphoreHandle_t io_key_task_mutex(io_key_handle_t handle)
{
    return handle->mutex;
}
