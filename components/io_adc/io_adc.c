/** @file io_adc.c @brief 实现 ADC oneshot 采样和原始值到电压的校准换算。 */
//------------------------------------说明------------------------------------
// esp32 adc 驱动 (可独立导入组件)
// 只适用于 adc 单元1, 所有通道统一位宽和衰减, 便于校准方案处理
//
// 注意事项:
// - 位宽固定为 12 位, 衰减根据各通道需要测量的最大电压自动适配 (只增不减)
// - 单元2 会与 wifi 模块冲突, 不使用

//------------------------------------引用------------------------------------
#include "io_adc.h"

#include <stdbool.h>
#include <stdlib.h>

#include "esp_log.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

//------------------------------------宏定义------------------------------------
// 最多同时配置的 adc 通道数 (需 >= 芯片 adc1 通道数)
#define IO_ADC_MAX_CHANNELS (10)

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    adc_atten_t atten;                           // 当前衰减 (所有通道统一)
    adc_bitwidth_t bitwidth;                     // 位宽
    adc_oneshot_unit_handle_t unit[2];           // 单元控制句柄 (2个单元, 单元2会和wifi模块冲突)
    adc_cali_handle_t cali;                      // 校准控制句柄
    adc_cali_scheme_ver_t scheme;                // 校准方案
    bool atten_set;                              // 衰减是否已设定
    adc_channel_t channels[IO_ADC_MAX_CHANNELS]; // 已配置的通道
    uint8_t channel_cnt;                         // 已配置通道数
} io_adc_param_t;

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_adc";
// adc配置 (单例)
static io_adc_param_t *s_self = NULL;

//------------------------------------声明------------------------------------
// adc衰减等级对应的缩放系数 (放大100倍)
static uint8_t atten_to_k(adc_atten_t atten);
// 获取某衰减等级下的最大测量电压 (mv)
static uint16_t get_vol_max(adc_atten_t atten);
// 获取合适的衰减等级
static adc_atten_t get_fit_atten(uint16_t max_vol_mv);
// 创建校准方案
static esp_err_t create_cali_scheme(adc_unit_t unit_id);
// 删除校准方案
static void delete_cali_scheme(void);
// 调整衰减 (只增不减), 并重建校准 + 重配已配置通道
static esp_err_t update_atten(uint16_t max_vol_mv);
// 记录已配置通道 (去重)
static esp_err_t register_channel(adc_channel_t channel);
// 引脚转单元+通道, 并校验单元1已初始化
static esp_err_t pin_to_unit_chan(int io_num, adc_unit_t *unit_id, adc_channel_t *channel_id);

//------------------------------------函数------------------------------------
// adc 单元初始化 (放在 io_adc_init 内部)
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t unit_init(void)
{
    if (s_self)
    {
        return ESP_OK; // 已初始化
    }

    ESP_LOGI(TAG, "init");

    s_self = calloc(1, sizeof(io_adc_param_t));
    if (!s_self)
    {
        ESP_LOGE(TAG, "alloc fail");
        return ESP_ERR_NO_MEM;
    }

    // adc单元1
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,               // adc选择
        .ulp_mode = ADC_ULP_MODE_DISABLE,    // 是否在ULP模式下工作
        .clk_src = ADC_DIGI_CLK_SRC_DEFAULT, // 默认时钟源
    };
    esp_err_t ret = adc_oneshot_new_unit(&unit_cfg, &(s_self->unit[ADC_UNIT_1]));
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "new unit fail: %s", esp_err_to_name(ret));
        free(s_self);
        s_self = NULL;
        return ret;
    }

    // adc单元2 (会与wifi模块冲突, 不使用)

    // 位宽确认 (所有通道统一位宽, 便于校准方案处理)
    s_self->bitwidth = ADC_BITWIDTH_12;

    return ESP_OK;
}

// adc 通道配置 (放在需要用到的组件初始化)
esp_err_t io_adc_init(uint8_t pin, uint16_t max_vol_mv)
{
    esp_err_t ret = unit_init();
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 按需调大衰减 (重建校准并重配已配置通道)
    ret = update_atten(max_vol_mv);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 引脚转通道
    adc_unit_t unit_id;
    adc_channel_t channel_id;
    ret = pin_to_unit_chan(pin, &unit_id, &channel_id);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 通道配置
    adc_oneshot_chan_cfg_t chan_cfg = {
        .bitwidth = s_self->bitwidth, // 位宽
        .atten = s_self->atten,       // 衰减
    };
    ret = adc_oneshot_config_channel(s_self->unit[unit_id], channel_id, &chan_cfg);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 记录通道 (供后续调大衰减时统一重配)
    return register_channel(channel_id);
}

// adc衰减等级对应的缩放系数 (放大100倍)
// atten: [in] 衰减等级
// return: 缩放系数 (放大100倍)
static uint8_t atten_to_k(adc_atten_t atten)
{
    switch (atten)
    {
    case ADC_ATTEN_DB_0:
        return 100;
    case ADC_ATTEN_DB_2_5:
        return 75;
    case ADC_ATTEN_DB_6:
        return 50;
    case ADC_ATTEN_DB_12:
        return 25;
    default:
        ESP_LOGE(TAG, "atten %d not cover", (int)atten);
        return 100;
    }
}

// 获取某衰减等级下的最大测量电压 (mv)
// atten: [in] 衰减等级
// return: 最大测量电压 (mv)
static uint16_t get_vol_max(adc_atten_t atten)
{
    return (uint16_t)(CONFIG_IO_ADC_VREF_MV * 100 / atten_to_k(atten));
}

// 获取合适的衰减等级
// max_vol_mv: [in] 想要测到多大的电压 (mv)
// return: 衰减等级
static adc_atten_t get_fit_atten(uint16_t max_vol_mv)
{
    for (int atten = ADC_ATTEN_DB_0; atten <= ADC_ATTEN_DB_12; atten++)
    {
        if (max_vol_mv <= get_vol_max((adc_atten_t)atten))
        {
            return (adc_atten_t)atten;
        }
    }
    ESP_LOGW(TAG, "vol %u out of range, use max atten", (unsigned)max_vol_mv);
    return ADC_ATTEN_DB_12;
}

// 原始采样最大值
// return: 当前位宽下的原始采样最大值 (=2^位宽-1); =0, 未初始化
uint16_t io_adc_get_raw_max(void)
{
    if (!s_self)
    {
        return 0;
    }
    return (uint16_t)((1UL << s_self->bitwidth) - 1);
}

// 创建校准方案
// unit_id: [in] 单元
// return: =ESP_OK, 创建成功; 其他, 失败
static esp_err_t create_cali_scheme(adc_unit_t unit_id)
{
    // 获取支持的方案
    esp_err_t ret = adc_cali_check_scheme(&(s_self->scheme));
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "no supported cal scheme (%s)", esp_err_to_name(ret));
        return ret;
    }

    // 创建校准方案
    switch (s_self->scheme)
    {
    case ADC_CALI_SCHEME_VER_LINE_FITTING: // 线性校准
#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
        ESP_LOGI(TAG, "line fitting scheme");
        adc_cali_line_fitting_config_t cali_cfg = {
            .unit_id = unit_id,
            .atten = s_self->atten,
            .bitwidth = s_self->bitwidth,
        };
        ret = adc_cali_create_scheme_line_fitting(&cali_cfg, &(s_self->cali));
        break;
#endif // ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED

    case ADC_CALI_SCHEME_VER_CURVE_FITTING: // 曲线拟合
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
        ESP_LOGI(TAG, "curve fitting scheme");
        adc_cali_curve_fitting_config_t cali_cfg = {
            .unit_id = unit_id,
            .atten = s_self->atten,
            .bitwidth = s_self->bitwidth,
        };
        ret = adc_cali_create_scheme_curve_fitting(&cali_cfg, &(s_self->cali));
        break;
#endif // ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED

    default:
        ESP_LOGE(TAG, "unhandle scheme %d", (int)s_self->scheme);
        ret = ESP_ERR_NOT_SUPPORTED;
        break;
    }

    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "create cali scheme fail (%s)", esp_err_to_name(ret));
        return ret;
    }
    return ESP_OK;
}

// 删除校准方案
static void delete_cali_scheme(void)
{
    if (!s_self || !s_self->cali)
    {
        return;
    }

    switch (s_self->scheme)
    {
    case ADC_CALI_SCHEME_VER_LINE_FITTING:
#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
        adc_cali_delete_scheme_line_fitting(s_self->cali);
#endif
        break;

    case ADC_CALI_SCHEME_VER_CURVE_FITTING:
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
        adc_cali_delete_scheme_curve_fitting(s_self->cali);
#endif
        break;

    default:
        break;
    }
    s_self->cali = NULL;
}

// 调整衰减 (只增不减), 并重建校准 + 重配已配置通道
// max_vol_mv: [in] 需要测量的最大电压 (mv)
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t update_atten(uint16_t max_vol_mv)
{
    adc_atten_t new_atten = get_fit_atten(max_vol_mv);

    // 已设定且范围无需扩大时, 保持现状
    if (s_self->atten_set && (new_atten <= s_self->atten))
    {
        return ESP_OK;
    }

    // 调大衰减
    s_self->atten = new_atten;
    s_self->atten_set = true;

    // 重建校准方案
    delete_cali_scheme();
    if (create_cali_scheme(ADC_UNIT_1) != ESP_OK)
    {
        s_self->cali = NULL;
    }

    // 重配已配置的通道 (保持统一衰减)
    for (int i = 0; i < s_self->channel_cnt; i++)
    {
        adc_oneshot_chan_cfg_t chan_cfg = {
            .bitwidth = s_self->bitwidth,
            .atten = s_self->atten,
        };
        adc_oneshot_config_channel(s_self->unit[ADC_UNIT_1], s_self->channels[i], &chan_cfg);
    }
    return ESP_OK;
}

// 记录已配置通道 (去重)
// channel: [in] adc 通道
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t register_channel(adc_channel_t channel)
{
    for (int i = 0; i < s_self->channel_cnt; i++)
    {
        if (s_self->channels[i] == channel)
        {
            return ESP_OK; // 已记录
        }
    }

    if (s_self->channel_cnt >= IO_ADC_MAX_CHANNELS)
    {
        ESP_LOGE(TAG, "too many channels (%d)", IO_ADC_MAX_CHANNELS);
        return ESP_ERR_NO_MEM;
    }
    s_self->channels[s_self->channel_cnt++] = channel;
    return ESP_OK;
}

// 引脚转单元+通道, 并校验单元1已初始化
// io_num: [in] adc 引脚号
// unit_id: [out] adc 单元
// channel_id: [out] adc 通道
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t pin_to_unit_chan(int io_num, adc_unit_t *unit_id, adc_channel_t *channel_id)
{
    if (!s_self || !s_self->unit[ADC_UNIT_1])
    {
        ESP_LOGE(TAG, "not init, call io_adc_init first");
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = adc_oneshot_io_to_channel(io_num, unit_id, channel_id);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "invalid adc pin %d", io_num);
        return ret;
    }

    // 单元2 会与 wifi 模块冲突, 不支持
    if (*unit_id != ADC_UNIT_1)
    {
        ESP_LOGE(TAG, "pin %d -> unit %d, only unit 1 supported", io_num, (int)*unit_id);
        return ESP_ERR_NOT_SUPPORTED;
    }
    return ESP_OK;
}

// 采样原始值
esp_err_t io_adc_get_raw(int io_num, int *p_raw)
{
    if (!p_raw)
    {
        return ESP_ERR_INVALID_ARG;
    }

    adc_unit_t unit_id;
    adc_channel_t channel_id;
    esp_err_t ret = pin_to_unit_chan(io_num, &unit_id, &channel_id);
    if (ret != ESP_OK)
    {
        return ret;
    }

    return adc_oneshot_read(s_self->unit[unit_id], channel_id, p_raw);
}

// 原始采样值转电压值 mv
uint16_t io_adc_raw_to_vol(uint8_t io_num, uint16_t raw)
{
    adc_unit_t unit_id;
    adc_channel_t channel_id;
    if (pin_to_unit_chan(io_num, &unit_id, &channel_id) != ESP_OK)
    {
        return IO_ADC_INVALID_VAL;
    }

    // 从校准方案中获取
    if (s_self->cali)
    {
        int vol = 0;
        if (adc_cali_raw_to_voltage(s_self->cali, raw, &vol) == ESP_OK)
        {
            return (uint16_t)vol;
        }
        ESP_LOGW(TAG, "cali fail, fallback to linear convert");
    }

    // 常规转换
    return (uint16_t)((uint32_t)raw * get_vol_max(s_self->atten) / io_adc_get_raw_max());
}
