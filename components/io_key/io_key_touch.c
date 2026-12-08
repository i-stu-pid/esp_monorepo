
/** @file io_key_touch.c @brief 实现触摸传感器通道、采样与按键阈值识别。 */
//------------------------------------说明------------------------------------
// touch 触摸按键
// 每个按键占用一个 touch 通道, 不共享引脚
//
// 注意事项:
// - 不支持多个按键同时按下
// - 手指触摸时采样值低于无触摸基准值 (手指增加对地电容, 降低振荡频率)
// - 上电校准时请保证无按键按下, 以便记录基准值

//------------------------------------引用------------------------------------
#include "io_key_touch.h"
#ifdef ESP_TOUCH_EN_ // 使能

#include "io_key_listen.h"
#include "io_key_calibration.h"
#include "io_sample.h"

#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "driver/touch_sens.h"

//------------------------------------宏定义------------------------------------
// 组件标记
#define TAG "io_key_touch"

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    INIT_SCAN_TIMES = 3, // 预热扫描次数 (初始化平滑数据)
} settings_e;

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    io_key_touch_cfg_t cfg;                               // 配置
    touch_sensor_handle_t s_sens;                         // 触摸传感器控制器句柄
    touch_channel_handle_t s_chan[TOUCH_MAX_CHAN_ID + 1]; // 触摸通道句柄 (按通道号索引)
    io_sample_t sample;                                   // 采样
} io_key_touch_param_t;

// 控制句柄
typedef io_key_touch_param_t *io_key_touch_t;

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------
static esp_err_t base_init(io_key_t handle, const io_key_touch_cfg_t *cfg);
static esp_err_t hal_init(io_key_touch_t key);
static void hal_deinit(io_key_touch_t key);
static esp_err_t get_raw(uint8_t idx, uint16_t *out, void *usr_data);
static int8_t get_press_idx(void *usr_data);
static int touch_pin_to_channel(uint8_t pin);

//------------------------------------函数------------------------------------
// 初始化
io_key_t io_key_touch_init(const io_key_touch_cfg_t *cfg)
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
        .val_only = false,           // 各按键基准值独立 (touch按键)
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
    io_key_touch_deinit(handle);
    return NULL;
}

// 销毁
void io_key_touch_deinit(io_key_t handle)
{
    if (!handle)
    {
        return;
    }

    io_key_listen_deinit(handle);
    io_key_cal_deinit(handle);
    if (handle->base)
    {
        io_key_touch_t key = (io_key_touch_t)handle->base;
        if (key->cfg.items)
        {
            free(key->cfg.items);
            key->cfg.items = NULL;
        }
        io_sample_deinit(key->sample);
        hal_deinit(key);
        free(key);
        handle->base = NULL;
    }
    free(handle);
    handle = NULL;
}

// 更新阈值
esp_err_t io_key_touch_update(io_key_t handle, const uint16_t *arr)
{
    if (!handle || !arr)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    io_key_touch_t key = (io_key_touch_t)handle->base;
    if (!key || !key->cfg.items)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    for (uint8_t i = 0; i < key->cfg.total; i++)
    {
        key->cfg.items[i].trigger = arr[i];
    }
    return ESP_OK;
}

// 初始化
static esp_err_t base_init(io_key_t handle, const io_key_touch_cfg_t *cfg)
{
    // 句柄
    io_key_touch_t key = (io_key_touch_t)calloc(1, sizeof(io_key_touch_param_t));
    if (!key)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    key->cfg = *cfg;
    handle->base = key;

    // 按键项
    key->cfg.items = (io_key_touch_item_t *)malloc(sizeof(io_key_touch_item_t) * cfg->total);
    if (!key->cfg.items)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    memcpy(key->cfg.items, cfg->items, sizeof(io_key_touch_item_t) * cfg->total);

    // 采样
    io_sample_cfg_t sample_cfg = {
        .total = cfg->total,             // 总数
        .skip_err = true,                // 某次读取出错, 该路本次不再采样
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
    esp_err_t ret = hal_init(key);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "hal init fail");
        return ret;
    }
    return ESP_OK;
}

// 引脚 -> 通道号
// pin: [in] 触摸引脚 (TOUCH_1_PIN ~ TOUCH_14_PIN)
// return: 实际通道号; =-1, 转换失败
static int touch_pin_to_channel(uint8_t pin)
{
    switch (pin)
    {
#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S3)
    case TOUCH_1_PIN:
        return 1;
    case TOUCH_2_PIN:
        return 2;
    case TOUCH_3_PIN:
        return 3;
    case TOUCH_4_PIN:
        return 4;
    case TOUCH_5_PIN:
        return 5;
    case TOUCH_6_PIN:
        return 6;
    case TOUCH_7_PIN:
        return 7;
    case TOUCH_8_PIN:
        return 8;
    case TOUCH_9_PIN:
        return 9;
#endif // defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S3)

#if defined(CONFIG_IDF_TARGET_ESP32S3)
    case TOUCH_10_PIN:
        return 10;
    case TOUCH_11_PIN:
        return 11;
    case TOUCH_12_PIN:
        return 12;
    case TOUCH_13_PIN:
        return 13;
    case TOUCH_14_PIN:
        return 14;
#endif // defined(CONFIG_IDF_TARGET_ESP32S3)

    default:
        ESP_LOGE(TAG, "pin %u conv fail", pin);
        return -1;
    }
}

// 底层初始化
// key: [in] 运行参数
static esp_err_t hal_init(io_key_touch_t key)
{
#if SOC_TOUCH_SENSOR_VERSION != 2
#error "仅支持 SOC_TOUCH_SENSOR_VERSION == 2 (ESP32-S2 / ESP32-S3)"
#endif

    // 采样配置
    touch_sensor_sample_config_t sample_cfg = TOUCH_SENSOR_V2_DEFAULT_SAMPLE_CONFIG(500, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_2V2);
    touch_sensor_config_t sens_cfg = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, &sample_cfg);
    esp_err_t ret = touch_sensor_new_controller(&sens_cfg, &key->s_sens);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "new controller fail (%s)", esp_err_to_name(ret));
        return ret;
    }

    // 通道配置 (阈值由上层软件判断, 不启用硬件阈值)
    touch_channel_config_t chan_cfg = {
        .active_thresh = {2000},
        .charge_speed = TOUCH_CHARGE_SPEED_7,
        .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT,
    };
    for (uint8_t i = 0; i < key->cfg.total; i++)
    {
        int ch = touch_pin_to_channel(key->cfg.items[i].io);
        if (ch < 0)
        {
            return ESP_ERR_INVALID_ARG;
        }
        ret = touch_sensor_new_channel(key->s_sens, ch, &chan_cfg, &key->s_chan[ch]);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "new channel %d fail (%s)", ch, esp_err_to_name(ret));
            return ret;
        }
    }

    // 过滤器 (平滑数据用于按键判断)
    touch_sensor_filter_config_t filter_cfg = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();
    ret = touch_sensor_config_filter(key->s_sens, &filter_cfg);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "config filter fail (%s)", esp_err_to_name(ret));
        return ret;
    }

    // 启用
    ret = touch_sensor_enable(key->s_sens);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "enable fail (%s)", esp_err_to_name(ret));
        return ret;
    }

    // 预热扫描 (初始化平滑数据)
    for (uint8_t i = 0; i < INIT_SCAN_TIMES; i++)
    {
        ret = touch_sensor_trigger_oneshot_scanning(key->s_sens, 2000);
        if (ret != ESP_OK)
        {
            ESP_LOGE(TAG, "init scan fail (%s)", esp_err_to_name(ret));
            return ret;
        }
    }

    // 连续扫描
    ret = touch_sensor_start_continuous_scanning(key->s_sens);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "start scan fail (%s)", esp_err_to_name(ret));
        return ret;
    }
    return ESP_OK;
}

// 底层注销
// key: [in] 运行参数
static void hal_deinit(io_key_touch_t key)
{
    if (!key->s_sens)
    {
        return;
    }

    touch_sensor_stop_continuous_scanning(key->s_sens); // 未启动时自动忽略
    touch_sensor_disable(key->s_sens);                  // 未使能时自动忽略

    for (uint8_t i = 0; i <= TOUCH_MAX_CHAN_ID; i++)
    {
        if (key->s_chan[i])
        {
            touch_sensor_del_channel(key->s_chan[i]);
            key->s_chan[i] = NULL;
        }
    }

    touch_sensor_del_controller(key->s_sens);
    key->s_sens = NULL;
}

// 获取采样值
// idx: [in] 按键索引
// out: [out] 采样值 (=IO_KEY_CAL_INVALID_VAL, 表示无效)
// usr_data: [in] 用户数据
// return: 执行结果 (=ESP_OK, 采样成功)
static esp_err_t get_raw(uint8_t idx, uint16_t *out, void *usr_data)
{
    io_key_touch_t key = (io_key_touch_t)usr_data;
    if (!key || (idx >= key->cfg.total))
    {
        return ESP_ERR_INVALID_ARG;
    }

    int ch = touch_pin_to_channel(key->cfg.items[idx].io);
    if ((ch < 0) || (key->s_chan[ch] == NULL))
    {
        return ESP_ERR_INVALID_ARG;
    }

    uint32_t data = 0;
    esp_err_t ret = touch_channel_read_data(key->s_chan[ch], TOUCH_CHAN_DATA_TYPE_SMOOTH, &data);
    *out = (ret == ESP_OK) ? (uint16_t)data : IO_KEY_CAL_INVALID_VAL;
    return ret;
}

// 获取按下的按键
// usr_data: [in] 用户数据
// return: 按键索引 (=-1, 无按键按下)
static int8_t get_press_idx(void *usr_data)
{
    io_key_touch_t key = (io_key_touch_t)usr_data;

    // 采样
    io_sample_run(key->sample, key->cfg.total, key->cfg.sample_times);
    io_sample_res_t result = io_sample_result(key->sample);

    // 阈值判断
    for (uint8_t i = 0; i < key->cfg.total; i++)
    {
        if (result[i].is_valid && io_key_val_is_in_dev(result[i].ret, key->cfg.items[i].trigger, key->cfg.allow_dev))
        {
            return i;
        }
    }
    return -1;
}

#endif // ESP_TOUCH_EN_