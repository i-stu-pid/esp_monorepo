/** @file io_key_gpio.c @brief 实现 GPIO 按键输入配置和有效电平扫描。 */
//------------------------------------说明------------------------------------
// gpio 按键
// 每个按键占用一个 gpio 引脚, 硬件层配置 io 输入、关闭中断
//
// 注意事项:
// - 轮询检测电平, 不支持多个按键同时按下

//------------------------------------引用------------------------------------
#include "io_key_gpio.h"
#include "io_key_listen.h"
#include "driver/gpio.h"
#include "esp_log.h"

//------------------------------------宏定义------------------------------------
// 组件标记
#define TAG "io_key_gpio"

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------
static esp_err_t hal_init(const io_key_gpio_cfg_t *cfg);
static int8_t get_press_idx(void *usr_data);

//------------------------------------函数------------------------------------
// 初始化
io_key_t io_key_gpio_init(const io_key_gpio_cfg_t *cfg)
{
    if (!cfg || !cfg->items)
    {
        ESP_LOGE(TAG, "invalid arg");
        return NULL;
    }

    // 创建
    io_key_t handle = (io_key_t)calloc(1, sizeof(io_key_param_t));
    if (!handle)
    {
        ESP_LOGE(TAG, "malloc fail");
        return NULL;
    }

    // 基类
    handle->base = calloc(1, sizeof(io_key_gpio_cfg_t));
    if (!handle->base)
    {
        ESP_LOGE(TAG, "malloc fail");
        io_key_gpio_deinit(handle);
        return NULL;
    }
    memcpy(handle->base, cfg, sizeof(io_key_gpio_cfg_t));

    // 深拷贝按键数组 (避免调用方栈变量失效后 items 悬空)
    io_key_gpio_cfg_t *base_cfg = (io_key_gpio_cfg_t *)handle->base;
    base_cfg->items = (io_key_gpio_item_t *)malloc(sizeof(io_key_gpio_item_t) * cfg->total);
    if (!base_cfg->items)
    {
        ESP_LOGE(TAG, "malloc fail");
        io_key_gpio_deinit(handle);
        return NULL;
    }
    memcpy(base_cfg->items, cfg->items, sizeof(io_key_gpio_item_t) * cfg->total);

    // 底层
    if (hal_init(cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "hal init fail");
        io_key_gpio_deinit(handle);
        return NULL;
    }

    // 监听
    io_key_listen_cfg_t listen_cfg;
    io_key_listen_set_default_cfg(&listen_cfg, get_press_idx, handle->base, cfg->priority);
    if (io_key_listen_init(handle, &listen_cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "install listen fail");
        io_key_gpio_deinit(handle);
        return NULL;
    }

    return handle;
}

// 销毁
void io_key_gpio_deinit(io_key_t handle)
{
    if (handle)
    {
        io_key_listen_deinit(handle);
        if (handle->base)
        {
            io_key_gpio_cfg_t *base_cfg = (io_key_gpio_cfg_t *)handle->base;
            if (base_cfg->items)
            {
                free(base_cfg->items);
                base_cfg->items = NULL;
            }
            free(handle->base);
            handle->base = NULL;
        }
        free(handle);
        handle = NULL;
    }
}

// 初始化 (输入 关中断)
// cfg: [in] 配置
static esp_err_t hal_init(const io_key_gpio_cfg_t *cfg)
{
    const io_key_gpio_item_t *item;
    gpio_config_t io_cfg;
    esp_err_t ret;

    for (uint8_t i = 0; i < cfg->total; i++)
    {
        item = &(cfg->items[i]);

        // 重置
        if (cfg->reset_io_cfg)
        {
            ret = gpio_reset_pin(item->io);
            if (ret != ESP_OK)
            {
                ESP_LOGE(TAG, "io reset fail (%s)", esp_err_to_name(ret));
                return ret;
            }
        }

        // 配置
        io_cfg.pin_bit_mask = (1UL << item->io);                                          // 引脚
        io_cfg.mode = GPIO_MODE_INPUT;                                                    // 模式
        io_cfg.pull_up_en = item->level ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE;       // 上拉
        io_cfg.pull_down_en = item->level ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE; // 下拉
        io_cfg.intr_type = GPIO_INTR_DISABLE;                                             // 中断
        ret = gpio_config(&io_cfg);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "io cfg fail (%s)", esp_err_to_name(ret));
            return ret;
        }
    }
    return ESP_OK;
}

// 获取按下的按键索引
// usr_data: [in] 用户数据
// return: 按键索引 (=-1, 无按键按下)
static int8_t get_press_idx(void *usr_data)
{
    const io_key_gpio_cfg_t *cfg = (const io_key_gpio_cfg_t *)usr_data;
    const io_key_gpio_item_t *item = NULL;

    for (uint8_t i = 0; i < cfg->total; i++)
    {
        item = &(cfg->items[i]);
        if (gpio_get_level(item->io) == item->level)
        {
            return i;
        }
    }
    return -1;
}
