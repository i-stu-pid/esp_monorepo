/** @file io_key_adc.c @brief 实现 ADC 分压按键采样、按键识别及阈值更新。 */
//------------------------------------说明------------------------------------
// adc 按键
// 一个引脚绑定多个按键, 利用电阻分压, 不同按键按下对应不同电压
//
// 注意事项:
// - 不支持多个按键同时按下

//------------------------------------引用------------------------------------
#include "io_key_adc.h"
#include "io_key_listen.h"
#include "io_key_calibration.h"
#include "io_adc.h"
#include "io_sample.h"
#include <string.h>
#include <stdlib.h>
#include "esp_log.h"

//------------------------------------宏定义------------------------------------
// 组件标记
#define TAG "io_key_adc"

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    io_key_adc_cfg_t cfg; // 配置
    io_sample_t sample;   // 采样
} io_key_adc_param_t;

// 控制句柄
typedef io_key_adc_param_t *io_key_adc_t;

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------
static esp_err_t base_init(io_key_t handle, const io_key_adc_cfg_t *cfg);
static esp_err_t hal_init(const io_key_adc_cfg_t *cfg);
static esp_err_t get_raw(uint8_t idx, uint16_t *out, void *usr_data);
static int8_t get_press_idx(void *usr_data);

//------------------------------------函数------------------------------------
// 初始化
io_key_t io_key_adc_init(const io_key_adc_cfg_t *cfg)
{
    if (!cfg || !cfg->trg_arr)
    {
        ESP_LOGE(TAG, "invalid arg");
        return NULL;
    }

    // 创建
    io_key_t handle = (io_key_t)calloc(1, sizeof(io_key_param_t));
    if (!handle)
    {
        ESP_LOGE(TAG, "malloc fail");
        goto FUNC_FAIL;
    }

    // 基类
    if (base_init(handle, cfg) != ESP_OK)
    {
        goto FUNC_FAIL;
    }

    // 监听
    io_key_listen_cfg_t listen_cfg;
    io_key_listen_set_default_cfg(&listen_cfg, get_press_idx, handle->base, cfg->priority);
    if (io_key_listen_init(handle, &listen_cfg) != ESP_OK)
    {
        ESP_LOGE(TAG, "install listen fail");
        goto FUNC_FAIL;
    }

    // 校准
    io_key_cal_cfg_t cal_cfg = {
        .get_raw = get_raw,          // 采样值获取接口
        .usr_data = handle->base,    // 接口回传的用户数据
        .total = cfg->total,         // 总数
        .priority = cfg->priority,   // 任务优先级
        .allow_dev = cfg->allow_dev, // 允许偏差
        .val_only = true,            // 每个按键的值都不相同 (adc按键)
    };
    if (io_key_cal_init(handle, &cal_cfg, NULL) != ESP_OK)
    {
        ESP_LOGE(TAG, "install cal fail");
        goto FUNC_FAIL;
    }

    // 成功
    return handle;

FUNC_FAIL:
    // 失败
    io_key_adc_deinit(handle);
    return NULL;
}

// 销毁
void io_key_adc_deinit(io_key_t handle)
{
    if (!handle)
    {
        return;
    }
    io_key_listen_deinit(handle);
    io_key_cal_deinit(handle);
    if (handle->base)
    {
        io_key_adc_t key = (io_key_adc_t)(handle->base);
        if (key->cfg.trg_arr)
        {
            free(key->cfg.trg_arr);
            key->cfg.trg_arr = NULL;
        }
        io_sample_deinit(key->sample);
        free(key);
        handle->base = NULL;
    }
    free(handle);
    handle = NULL;
}

// 更新阈值
esp_err_t io_key_adc_update(io_key_t handle, const uint16_t *arr)
{
    if (!handle || !arr)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    io_key_adc_t key = (io_key_adc_t)handle->base;
    if (!key || !key->cfg.trg_arr)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    memcpy(key->cfg.trg_arr, arr, sizeof(uint16_t) * key->cfg.total);
    return ESP_OK;
}

// 初始化
static esp_err_t base_init(io_key_t handle, const io_key_adc_cfg_t *cfg)
{
    // 句柄
    io_key_adc_t key = (io_key_adc_t)calloc(1, sizeof(io_key_adc_param_t));
    if (!key)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    memcpy(&(key->cfg), cfg, sizeof(io_key_adc_cfg_t));
    handle->base = key;

    // 初值
    key->cfg.trg_arr = (uint16_t *)malloc(sizeof(uint16_t) * cfg->total);
    if (!key->cfg.trg_arr)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    memcpy(key->cfg.trg_arr, cfg->trg_arr, sizeof(uint16_t) * cfg->total);

    // 采样
    io_sample_cfg_t sample_cfg = {
        .total = 1,                      // 总数
        .skip_err = false,               // =true, 某次读取出错, 该路后续不再采样
        .delay_ms = cfg->sample_wait_ms, // 采样间隔时间
        .get_data = get_raw,             // 采样值获取接口
        .usr_data = handle->base,        // 接口回传的用户数据
    };
    key->sample = io_sample_init(&sample_cfg);
    if (!key->sample)
    {
        ESP_LOGE(TAG, "create sample fail");
        return ESP_ERR_NO_MEM;
    }

    // 底层
    esp_err_t ret = hal_init(cfg);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "hal init fail");
        return ret;
    }
    return ESP_OK;
}

// 底层初始化 (输入 关中断)
// cfg: [in] 配置
static esp_err_t hal_init(const io_key_adc_cfg_t *cfg)
{
    return io_adc_init(cfg->io, cfg->millivolt_max);
}

// 获取采样值
// idx: [in] 按键索引
// out: [out] 采样值 (=IO_KEY_CAL_INVALID_VAL, 表示无效)
// usr_data: [in] 用户数据
// return: 执行结果 (=ESP_OK, 采样成功)
static esp_err_t get_raw(uint8_t idx, uint16_t *out, void *usr_data)
{
    (void)idx;
    int raw;
    const io_key_adc_t key = (const io_key_adc_t)usr_data;
    esp_err_t ret = io_adc_get_raw(key->cfg.io, &raw);
    *out = (ret == ESP_OK) ? raw : IO_KEY_CAL_INVALID_VAL;
    return ret;
}

// 获取按下的按键
// usr_data: [in] 用户数据
// return: 按键索引 (=-1, 无按键按下)
static int8_t get_press_idx(void *usr_data)
{
    const io_key_adc_t key = (const io_key_adc_t)usr_data;

    // 采样
    uint16_t raw = io_sample_run(key->sample, 0, key->cfg.sample_times);

    // 阈值判断
    for (uint8_t i = 0; i < key->cfg.total; i++)
    {
        if (io_key_val_is_in_dev(raw, key->cfg.trg_arr[i], key->cfg.allow_dev))
            return i;
    }
    return -1;
}
