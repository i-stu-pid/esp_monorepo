//------------------------------------说明------------------------------------
// 触摸按键 硬件层配置
// 需实现以下函数:
// 1. hal_init()
// 2. hal_get_raw()
//
// 注意事项:
// - 仅支持 SOC_TOUCH_SENSOR_VERSION == 2 (ESP32-S2 / ESP32-S3)
// - 阈值由上层软件判断, 硬件层不启用阈值中断

//------------------------------------引用------------------------------------
#include "io_key_sample.h"
#include "io_key_priv.h"
#include "driver/touch_sens.h"
#include "esp_touch_channel_pin.h"

// 使能
#ifdef ESP_TOUCH_EN_

//------------------------------------宏定义------------------------------------

//------------------------------------全局变量------------------------------------
static const char *TAG_HAL = "touch_k_hal";
// 触摸传感器控制器句柄
static touch_sensor_handle_t s_sens = NULL;
// 触摸通道句柄 (按通道号索引)
static touch_channel_handle_t s_chan[TOUCH_MAX_CHAN_ID + 1] = {0};

//------------------------------------外部函数------------------------------------

//------------------------------------声明------------------------------------
static int touch_pin_to_channel(uint8_t pin);
static esp_err_t touch_hal_get_raw(uint8_t pin, uint16_t *p_val);

//------------------------------------函数------------------------------------
// 初始化 (配置采样参数, 并创建触摸传感器控制器/通道)
// inner: [in] 控制句柄 (io_key_sample_t)
void io_key_touch_hal_init(io_key_sample_t inner)
{
    // 配置
    inner->allow_dev = 250;                 // 允许偏差
    inner->sample_times = 1;                // 采样次数 (触摸按键单次测量耗时较久, 只单次只采样1次)
    inner->hal_get_raw = touch_hal_get_raw; // 硬件获取单次采样值

    // 采样配置 (触摸版本2: ESP32-S2 / ESP32-S3)
#if SOC_TOUCH_SENSOR_VERSION == 2
    touch_sensor_sample_config_t sample_cfg = TOUCH_SENSOR_V2_DEFAULT_SAMPLE_CONFIG(500, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_2V2);
#else
#error "仅支持 SOC_TOUCH_SENSOR_VERSION == 2 (ESP32-S2 / ESP32-S3)"
#endif
    touch_sensor_config_t sens_cfg = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, &sample_cfg);
    ESP_ERROR_CHECK(touch_sensor_new_controller(&sens_cfg, &s_sens));

    // 通道配置
    touch_channel_config_t chan_cfg = {
        .active_thresh = {2000}, // 阈值由上层软件判断, 不启用硬件阈值
        .charge_speed = TOUCH_CHARGE_SPEED_7,
        .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT,
    };
    for (uint8_t i = 0; i < inner->total; i++)
    {
        int ch = touch_pin_to_channel(inner->p_item[i].pin);
        ESP_ERROR_CHECK(touch_sensor_new_channel(s_sens, ch, &chan_cfg, &s_chan[ch])); // 通道配置
    }

    // 启用 + 开始连续扫描
    ESP_ERROR_CHECK(touch_sensor_enable(s_sens));
    ESP_ERROR_CHECK(touch_sensor_start_continuous_scanning(s_sens));
}

// 获取单次采样值
// pin: [in] 引脚 (触摸通道号)
// p_val: [out] 采样值
// return: =ESP_OK, 执行成功; =else, 执行失败
static esp_err_t touch_hal_get_raw(uint8_t pin, uint16_t *p_val)
{
    int ch = touch_pin_to_channel(pin);
    if ((ch < 0) || (ch > TOUCH_MAX_CHAN_ID) || (s_chan[ch] == NULL))
    {
        return ESP_ERR_INVALID_ARG;
    }

    uint32_t raw = 0;
    esp_err_t ret = touch_channel_read_data(s_chan[ch], TOUCH_CHAN_DATA_TYPE_RAW, &raw);
    *p_val = (uint16_t)raw;
    return ret;
}

// 转实际通道号
// pin: [in] 引脚 (TOUCH_0 ~ TOUCH_14)
// return: 实际通道号; =-1, 转换失败
static int touch_pin_to_channel(uint8_t pin)
{
    switch (pin)
    {
#ifdef CONFIG_IDF_TARGET_ESP32
    case TOUCH_0:
        return 0;
#endif // CONFIG_IDF_TARGET_ESP32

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
#endif // CONFIG_IDF_TARGET_ESP32 || CONFIG_IDF_TARGET_ESP32S3

#ifdef CONFIG_IDF_TARGET_ESP32S3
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
#endif // CONFIG_IDF_TARGET_ESP32S3

    default:
        ESP_LOGE(TAG_HAL, "pin %d conv fail", pin);
        ESP_ERROR_CHECK(ESP_FAIL); // 未处理
        break;
    }
    return -1;
}
#endif // ESP_TOUCH_EN_
