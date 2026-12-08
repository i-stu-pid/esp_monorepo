/** @file io_sample.c @brief 实现多路采样、错误处理及去极值平均计算。 */
//------------------------------------说明------------------------------------
// 公用采样函数 (均值), 可独立导入组件
// 对一路或多路模拟量/传感器值连续采样, 去掉最大最小值后取平均
//
// 注意事项:
// - 采样次数 times > 2 时才去极值, 否则直接取平均
// - 采样读取出错且 cfg.skip_err=true 时, 该路后续不再采样

//------------------------------------引用------------------------------------
#include "io_sample.h"

#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

//------------------------------------宏定义------------------------------------
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

//------------------------------------结构体------------------------------------
// 运行参数
struct io_sample_param_t
{
    io_sample_cfg_t cfg;      // 配置
    io_sample_item_t *p_item; // 结果
};

//------------------------------------函数------------------------------------
// 初始化
io_sample_t io_sample_init(const io_sample_cfg_t *p_cfg)
{
    if (!p_cfg || p_cfg->total == 0)
    {
        return NULL;
    }

    // 句柄
    io_sample_t handle = calloc(1, sizeof(struct io_sample_param_t));
    if (!handle)
    {
        return NULL;
    }

    // 配置
    handle->cfg = *p_cfg;

    // 单项
    handle->p_item = calloc(p_cfg->total, sizeof(io_sample_item_t));
    if (!handle->p_item)
    {
        free(handle);
        return NULL;
    }
    return handle;
}

// 反初始化
esp_err_t io_sample_deinit(io_sample_t handle)
{
    if (!handle)
    {
        return ESP_ERR_INVALID_ARG;
    }
    free(handle->p_item);
    handle->p_item = NULL;
    free(handle);
    return ESP_OK;
}

// 采样值
uint16_t io_sample_run(io_sample_t handle, uint8_t target, uint8_t sample_times)
{
    if (!handle)
    {
        return IO_SAMPLE_INVALID_VAL;
    }

    io_sample_item_t *p_item;
    const io_sample_cfg_t *p_cfg = &(handle->cfg);

    const uint8_t is_single = (target < p_cfg->total) ? true : false;
    const uint8_t start = is_single ? target : 0;
    const uint8_t end = is_single ? (target + 1) : p_cfg->total;

    // 重置
    memset(&(handle->p_item[start]), 0, sizeof(io_sample_item_t) * (end - start));
    for (uint8_t i = start; i < end; i++)
    {
        p_item = &(handle->p_item[i]);
        p_item->min = UINT16_MAX;
        p_item->is_valid = true;
    }

    // 采样
    uint16_t val = 0;
    for (uint8_t t = 0; t < sample_times; t++)
    {
        for (uint8_t i = start; i < end; i++)
        {
            p_item = &(handle->p_item[i]);
            if (p_cfg->skip_err && p_item->is_skip)
            {
                continue;
            }
            if (p_cfg->get_data(i, &val, p_cfg->usr_data) == ESP_OK)
            {
                p_item->times += 1;
                p_item->sum += val;
                p_item->min = MIN(val, p_item->min);
                p_item->max = MAX(val, p_item->max);
            }
            else
            {
                p_item->is_skip = true;
            }
        }
        if (p_cfg->delay_ms != 0)
        {
            vTaskDelay(pdMS_TO_TICKS(p_cfg->delay_ms));
        }
    }

    // 去掉最大、最小值, 取均值
    for (uint8_t i = start; i < end; i++)
    {
        p_item = &(handle->p_item[i]);
        if (p_item->times == 0)
        {
            p_item->is_valid = false;
            p_item->ret = IO_SAMPLE_INVALID_VAL;
        }
        else
        {
            if (p_item->times > 2)
            {
                p_item->sum -= (p_item->min + p_item->max);
                p_item->times -= 2;
            }
            p_item->ret = p_item->sum / p_item->times;
        }
    }
    return handle->p_item[start].ret;
}

// 各项的结果
io_sample_res_t io_sample_result(const io_sample_t handle)
{
    return handle ? handle->p_item : NULL;
}
