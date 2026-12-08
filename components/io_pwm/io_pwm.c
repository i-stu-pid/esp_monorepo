/** @file io_pwm.c @brief 实现 LEDC 通道分配、频率/占空比及渐变控制。 */
//------------------------------------说明------------------------------------
// esp32 ledc (PWM) 配置, 将引脚与 ledc 通道/定时器绑定, 输出 PWM
// 参考 arduino esp32 库 esp32-hal-ledc.c
//
// 注意事项:
// - 频率越高, 分辨率越低 (由 find_suitable_duty_resolution 自动选择)

//------------------------------------引用------------------------------------
#include "io_pwm.h"

#include <stdbool.h>

#include "esp_log.h"
#include "esp_check.h"
#include "esp_clk_tree.h"

//------------------------------------宏定义------------------------------------
// 无效引脚 (空闲通道标记)
#define IO_PWM_INVALID_PIN (0xFF)

//------------------------------------结构体------------------------------------
// 通道信息
typedef struct
{
    uint8_t pin;                 // 绑定的引脚
    uint8_t timer_id;            // 定时器
    uint8_t speed_mode;          // 速度模式 (定时器组)
    uint8_t channel;             // 通道号
    ledc_timer_bit_t resolution; // 分辨率 (频率越高, 分辨率越低)
    uint32_t target_duty;        // 目标占空比
} io_pwm_channel_info_t;

// 运行参数
typedef struct
{
    uint8_t is_init;                              // 初始化标记
    uint8_t curr_channel;                         // 当前已搜索的通道 (加速搜索)
    uint8_t reserved[2];                          // 保留
    io_pwm_channel_info_t info[LEDC_CHANNEL_MAX]; // 通道绑定的引脚
} io_pwm_t;

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_pwm";
// 运行参数 (单例)
static io_pwm_t s_pwm = {0};

//------------------------------------声明------------------------------------
// 通道号 -> 定时器组 (speed mode)
static ledc_mode_t channel_to_timer_group(uint8_t channel);
// 通道号 -> 定时器
static ledc_timer_t channel_to_timer_id(uint8_t channel);
// 获取指定引脚绑定到的通道信息
static io_pwm_channel_info_t *pin_to_info(uint8_t pin);
// 获取空闲通道
static io_pwm_channel_info_t *find_free_info(void);
// 将引脚绑定到通道 (已绑定则返回原通道)
static esp_err_t bind_pin(uint8_t pin, io_pwm_channel_info_t **pp_info);
// 最大占空比
static uint32_t conv_to_max_duty(ledc_timer_bit_t resolution);
// 实际占空比转百分比
static uint8_t duty_to_percent(uint32_t duty, ledc_timer_bit_t resolution);
// 百分比转实际占空比
static uint32_t percent_to_duty(uint8_t percent, ledc_timer_bit_t resolution);
// 根据频率寻找适配分辨率
static esp_err_t find_suitable_duty_resolution(io_pwm_channel_info_t *p_info, const uint32_t freq);

//------------------------------------函数------------------------------------
// 初始化 (惰性: 仅首次调用时重置通道记录并安装渐变功能)
static void base_init(void)
{
    if (s_pwm.is_init)
    {
        return;
    }
    s_pwm.is_init = true;

    // 重置信息
    s_pwm.curr_channel = 0;
    for (uint8_t i = 0; i < LEDC_CHANNEL_MAX; ++i)
    {
        s_pwm.info[i].pin = IO_PWM_INVALID_PIN;
        s_pwm.info[i].channel = i; // 通道号
    }

    // 安装渐变功能 (占用 LEDC 模块的中断)
    esp_err_t ret = ledc_fade_func_install(0);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) // 已安装过视为正常
    {
        ESP_LOGW(TAG, "fade func install fail: %s", esp_err_to_name(ret));
    }
}

// 通道号 -> 定时器组 (speed mode)
static ledc_mode_t channel_to_timer_group(uint8_t channel)
{
    return (ledc_mode_t)(channel / 8);
}

// 通道号 -> 定时器
static ledc_timer_t channel_to_timer_id(uint8_t channel)
{
    return (ledc_timer_t)(channel % LEDC_TIMER_MAX);
}

// 获取指定引脚绑定到的通道信息
// pin: [in] 引脚 (=IO_PWM_INVALID_PIN, 获取空闲通道)
// return: 通道信息句柄 (=NULL, 获取失败)
static io_pwm_channel_info_t *pin_to_info(uint8_t pin)
{
    // 加速
    if (pin == s_pwm.info[s_pwm.curr_channel].pin)
    {
        return &(s_pwm.info[s_pwm.curr_channel]);
    }
    // 从头遍历
    for (uint8_t i = 0; i < LEDC_CHANNEL_MAX; ++i)
    {
        if (pin == s_pwm.info[i].pin)
        {
            s_pwm.curr_channel = i;
            return &(s_pwm.info[i]);
        }
    }
    // 失败
    return NULL;
}

// 获取空闲通道
static io_pwm_channel_info_t *find_free_info(void)
{
    return pin_to_info(IO_PWM_INVALID_PIN);
}

// 将引脚绑定到通道 (已绑定则返回原通道)
// pin: [in] 引脚
// pp_info: [out] 通道信息
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t bind_pin(uint8_t pin, io_pwm_channel_info_t **pp_info)
{
    base_init();

    // 已绑定
    *pp_info = pin_to_info(pin);
    if (*pp_info)
    {
        return ESP_OK;
    }

    // 分配空闲通道
    *pp_info = find_free_info();
    if (!*pp_info)
    {
        ESP_LOGE(TAG, "get free channel fail");
        return ESP_ERR_NO_MEM;
    }

    // 更新记录信息
    (*pp_info)->pin = pin;
    (*pp_info)->target_duty = 0;
    (*pp_info)->speed_mode = channel_to_timer_group((*pp_info)->channel);
    (*pp_info)->timer_id = channel_to_timer_id((*pp_info)->channel);
    return ESP_OK;
}

// 根据频率寻找适配分辨率 (频率越高, 分辨率越低)
// p_info: [in/out] 通道信息 (写入 resolution)
// freq: [in] 输出频率 (Hz)
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t find_suitable_duty_resolution(io_pwm_channel_info_t *p_info, const uint32_t freq)
{
    if (freq == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    uint32_t src_clk_freq = 0;
    esp_err_t ret = esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_RC_FAST, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &src_clk_freq);
    if (ret != ESP_OK)
    {
        return ret;
    }
    if (src_clk_freq < freq)
    {
        ret = esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_APB, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &src_clk_freq);
        if (ret != ESP_OK)
        {
            return ret;
        }
    }

    p_info->resolution = (ledc_timer_bit_t)ledc_find_suitable_duty_resolution(src_clk_freq, freq);
    if (p_info->resolution == 0)
    {
        ESP_LOGE(TAG, "find suitable resolution fail (freq %lu)", (unsigned long)freq);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// 将引脚与ledc通道绑定 (详见 .h)
esp_err_t io_pwm_init(const uint8_t pin, const uint32_t freq, const uint8_t active_high)
{
    io_pwm_channel_info_t *p_info;
    esp_err_t ret = bind_pin(pin, &p_info);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 根据频率寻找适配分辨率 (频率越高, 分辨率越低)
    ret = find_suitable_duty_resolution(p_info, freq);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 定时器配置
    ledc_timer_config_t ledc_timer = {
        .speed_mode = p_info->speed_mode,      // 速度模式
        .freq_hz = freq,                       // 输出频率
        .duty_resolution = p_info->resolution, // 分辨率 (频率越高, 分辨率越低)
        .timer_num = p_info->timer_id,         // 定时器
        .clk_cfg = LEDC_AUTO_CLK,              // 时钟源
    };
    ret = ledc_timer_config(&ledc_timer);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 通道配置
    ledc_channel_config_t ledc_channel = {
        .speed_mode = p_info->speed_mode,           // 速度模式
        .channel = (ledc_channel_t)p_info->channel, // 通道
        .timer_sel = p_info->timer_id,              // 定时器
        .intr_type = LEDC_INTR_DISABLE,             // 中断 关
        .gpio_num = pin,                            // 输出引脚
        .duty = 0,                                  // 占空比 0
        .hpoint = 0,                                // 一个周期内产生上升沿的时间点
        .flags = {
            .output_invert = !active_high, // 输出极性反转 (低电平有效)
        },
    };
    return ledc_channel_config(&ledc_channel);
}

// 占用通道/定时器 (详见 .h)
esp_err_t io_pwm_occupy(uint8_t pin, ledc_channel_t *p_channel, ledc_timer_t *p_timer)
{
    if (!p_channel || !p_timer)
    {
        return ESP_ERR_INVALID_ARG;
    }

    io_pwm_channel_info_t *p_info;
    esp_err_t ret = bind_pin(pin, &p_info);
    if (ret != ESP_OK)
    {
        return ret;
    }

    *p_channel = (ledc_channel_t)p_info->channel;
    *p_timer = p_info->timer_id;
    return ESP_OK;
}

// 最大占空比
static uint32_t conv_to_max_duty(ledc_timer_bit_t resolution)
{
    uint32_t max_duty = (1UL << resolution) - 1;
    return max_duty == 0 ? 1 : max_duty;
}

// 实际占空比转百分比
// duty: [in] 实际占空比
// resolution: [in] 分辨率
// return: 百分比 (0-100)
static uint8_t duty_to_percent(uint32_t duty, ledc_timer_bit_t resolution)
{
    if (duty == 0)
    {
        return 0;
    }
    return (uint8_t)((duty * 100) / conv_to_max_duty(resolution));
}

// 百分比转实际占空比
// percent: [in] 百分比 (0-100)
// resolution: [in] 分辨率
// return: 占空比
static uint32_t percent_to_duty(uint8_t percent, ledc_timer_bit_t resolution)
{
    if (percent == 0)
    {
        return 0;
    }
    uint32_t max_duty = conv_to_max_duty(resolution);
    if (percent >= 100)
    {
        return max_duty;
    }
    // 向上取整
    return ((uint32_t)max_duty * percent + 99) / 100;
}

// 设置输出频率 (详见 .h)
uint32_t io_pwm_set_freq(uint8_t pin, uint32_t freq_hz)
{
    io_pwm_channel_info_t *p_info = pin_to_info(pin);
    if (!p_info)
    {
        ESP_LOGE(TAG, "get pin %u channel fail", (unsigned)pin);
        return 0;
    }

    // 停止渐变
#if SOC_LEDC_SUPPORT_FADE_STOP
    ledc_fade_stop(p_info->speed_mode, (ledc_channel_t)p_info->channel);
#endif // SOC_LEDC_SUPPORT_FADE_STOP

    // 当前输出百分比
    uint8_t percent = duty_to_percent(p_info->target_duty, p_info->resolution);

    // 根据频率寻找适配分辨率 (频率越高, 分辨率越低)
    esp_err_t ret = find_suitable_duty_resolution(p_info, freq_hz);
    if (ret != ESP_OK)
    {
        return 0;
    }

    // 定时器配置
    ledc_timer_config_t ledc_timer = {
        .speed_mode = p_info->speed_mode,      // 速度模式
        .freq_hz = freq_hz,                    // 输出频率
        .duty_resolution = p_info->resolution, // 分辨率
        .timer_num = p_info->timer_id,         // 定时器
        .clk_cfg = LEDC_AUTO_CLK,              // 时钟源
    };
    ret = ledc_timer_config(&ledc_timer);
    if (ret != ESP_OK)
    {
        return 0;
    }

    // 重新配置占空比 (保持原百分比)
    p_info->target_duty = percent_to_duty(percent, p_info->resolution);
    ret = ledc_set_duty(p_info->speed_mode, (ledc_channel_t)p_info->channel, p_info->target_duty);
    if (ret != ESP_OK)
    {
        return 0;
    }
    ret = ledc_update_duty(p_info->speed_mode, (ledc_channel_t)p_info->channel);
    if (ret != ESP_OK)
    {
        return 0;
    }

    // 实际配置频率
    return ledc_get_freq(p_info->speed_mode, p_info->timer_id);
}

// 设置占空比 (百分比) (详见 .h)
esp_err_t io_pwm_set_percent(uint8_t pin, uint8_t percent)
{
    io_pwm_channel_info_t *p_info = pin_to_info(pin);
    if (!p_info)
    {
        ESP_LOGE(TAG, "get pin %u channel fail", (unsigned)pin);
        return ESP_FAIL;
    }

    // 停止渐变
#if SOC_LEDC_SUPPORT_FADE_STOP
    ledc_fade_stop(p_info->speed_mode, (ledc_channel_t)p_info->channel);
#endif // SOC_LEDC_SUPPORT_FADE_STOP

    // 实际占空比
    p_info->target_duty = percent_to_duty(percent, p_info->resolution);

    // 更新占空比
    esp_err_t ret = ledc_set_duty(p_info->speed_mode, (ledc_channel_t)p_info->channel, p_info->target_duty);
    if (ret != ESP_OK)
    {
        return ret;
    }
    return ledc_update_duty(p_info->speed_mode, (ledc_channel_t)p_info->channel);
}

// 启动渐变(渐入渐出) (详见 .h)
esp_err_t io_pwm_fade(uint8_t pin, uint8_t target_percent, uint32_t max_fade_time_ms)
{
    io_pwm_channel_info_t *p_info = pin_to_info(pin);
    if (!p_info)
    {
        ESP_LOGE(TAG, "get pin %u channel fail", (unsigned)pin);
        return ESP_FAIL;
    }

    // 停止渐变
#if SOC_LEDC_SUPPORT_FADE_STOP
    ledc_fade_stop(p_info->speed_mode, (ledc_channel_t)p_info->channel);
#endif // SOC_LEDC_SUPPORT_FADE_STOP

    // 配置并启动渐变 (不等待渐变完成)
    uint32_t target_duty = percent_to_duty(target_percent, p_info->resolution);
    p_info->target_duty = target_duty;
    return ledc_set_fade_time_and_start(p_info->speed_mode, (ledc_channel_t)p_info->channel, target_duty, max_fade_time_ms, LEDC_FADE_NO_WAIT);
}
