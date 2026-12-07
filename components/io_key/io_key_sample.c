//------------------------------------说明------------------------------------
// 采样类型的按键
//   按键按下, 引脚获取到的值是浮动的, 不是高低电平
//   例如: adc按键 或 esp32触摸按键
// 说明:
//   adc按键: 一个引脚绑定多个按键, 根据分压值区分哪个按键按下 (不同的按键的采样值必不相同)
//   触摸按键: 一个引脚绑定一个按键, 逐个采样, 达到触发阈值即为按下 (不同的按键, 采样值可能相同)
//
// 注意事项:
// - 采样值需经校准得到触发阈值 (io_key_cal 组件), 校准结果写入 p_item[].trigger

//------------------------------------引用------------------------------------
#include "io_key.h"
#include "io_key_priv.h"

//------------------------------------宏定义------------------------------------

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "s_key";

//------------------------------------外部函数------------------------------------
extern void io_key_adc_hal_init(io_key_sample_t inner);
extern void io_key_touch_hal_init(io_key_sample_t inner);

//------------------------------------声明------------------------------------
#define get_global_handle(handle) ((io_key_handle_t)(handle))
#define get_inner_handle(handle) (get_global_handle(handle)->p_inner.p_sample)
static io_key_sample_t param_init(const io_key_sample_cfg_t *p_cfg, io_key_handle_t handle);
static void install_sample(io_key_sample_t inner);
static void install_cal(io_key_handle_t handle);
static uint16_t s_get_raw(void *handle, uint8_t key, uint8_t sample_times);
static uint8_t s_get_press(void *handle);
static void cal_result_handler(void *handle, const uint16_t *p_none, const uint16_t *p_raw);

//------------------------------------函数------------------------------------
// 初始化
void io_key_sample_setup(const io_key_sample_cfg_t *p_cfg, void *v_handle)
{
    io_key_handle_t handle = get_global_handle(v_handle);
    handle->get_press = s_get_press;

    // 运行参数
    io_key_sample_t inner = param_init(p_cfg, handle);

    // 硬件层配置
    if (handle->type == IO_KEY_TYPE_ADC)
    {
        io_key_adc_hal_init(inner);
    }
#ifdef ESP_TOUCH_EN_
    else if (handle->type == IO_KEY_TYPE_TOUCH)
    {
        io_key_touch_hal_init(inner);
    }
#endif // ESP_TOUCH_EN_
    // 安装采样
    install_sample(inner);

    // 安装校准
    install_cal(handle);
}

// 运行参数 (申请并按配置填充 引脚/触发阈值)
// p_cfg: [in] 配置
// handle: [in] 控制句柄 (io_key_handle_t)
// return: 底层控制句柄 (io_key_sample_t)
static io_key_sample_t param_init(const io_key_sample_cfg_t *p_cfg, io_key_handle_t handle)
{
    // 申请
    io_key_sample_t inner = calloc(1, sizeof(io_key_sample_param_t));
    ESP_ERROR_CHECK(inner ? ESP_OK : ESP_FAIL);

    // 绑定
    handle->p_inner.p_sample = inner;

    // 总数
    inner->total = p_cfg->total;
    inner->is_one_pin = p_cfg->is_one_pin; // 一个引脚绑定多个按键 (adc按键)

    // 项
    inner->p_item = malloc(sizeof(io_key_sample_item_t) * inner->total);
    ESP_ERROR_CHECK(inner->p_item ? ESP_OK : ESP_FAIL);

    // 参数
    ESP_ERROR_CHECK(p_cfg->p_pin_array ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(p_cfg->p_trigger_array ? ESP_OK : ESP_FAIL);
    for (uint8_t i = 0; i < inner->total; i++)
    {
        // 通道
        inner->p_item[i].pin = inner->is_one_pin ? p_cfg->p_pin_array[0] : p_cfg->p_pin_array[i];
        // 触发阈值
        inner->p_item[i].trigger = p_cfg->p_trigger_array[i];
    }
    return inner;
}

// 获取单次采样值
// index: [in] 按键索引
// p_val: [out] 采样值
// usr_data: [in] 用户参数 (io_key_sample_t)
// return: =ESP_OK, 执行成功; =else, 执行失败
static esp_err_t sample_get_data(uint8_t index, uint16_t *p_val, void *usr_data)
{
    io_key_sample_t inner = (io_key_sample_t)usr_data;
    return inner->hal_get_raw(inner->p_item[index].pin, p_val);
}

// 安装采样
// inner: [in] 控制句柄 (io_key_sample_t)
static void install_sample(io_key_sample_t inner)
{
    io_sample_cfg_t sample_cfg = {
        .total = inner->total,       // 总数
        .skip_err = true,            // 出错跳过, 不再尝试
        .delay_ms = 0,               // 采样间隔时间
        .get_data = sample_get_data, // 获取单次采样值
        .usr_data = inner,           // 用户参数
    };
    inner->sample = io_sample_init(&sample_cfg);
}

// 安装校准
// handle: [in] 控制句柄 (io_key_handle_t)
static void install_cal(io_key_handle_t handle)
{
    io_key_sample_t inner = get_inner_handle(handle);
    io_key_cal_cfg_t cal_cfg;
    cal_cfg.result_cb = cal_result_handler;  // 校准结果回调
    cal_cfg.get_raw = s_get_raw;             // 数据获取接口
    cal_cfg.total = inner->total;            // 总数
    cal_cfg.dev_val = inner->allow_dev;      // 允许偏差
    cal_cfg.val_is_only = inner->is_one_pin; // 每个按键的值都不相同 (adc按键)
    cal_cfg.p_static = NULL;                 // 静态值 (理论值, 允许为NULL)
    cal_cfg.p_trigger = NULL;                // 触发值 (理论值, 允许为NULL)
    cal_cfg.priority = handle->priority + 1; // 任务优先级
    io_key_cal_install(&cal_cfg, handle);
}

// 采样值 (取均值)
// v_handle: [in] 控制句柄 (io_key_handle_t)
// key: [in] <TOTAL, 指定按键; =else, 全部按键
// sample_times: [in] 采样次数 (取均值)
// return: 返回起始项的结果 (=IO_SAMPLE_INVALID_VAL, 无效值)
static uint16_t s_get_raw(void *v_handle, uint8_t key, uint8_t sample_times)
{
    io_key_sample_t inner = get_inner_handle(v_handle);
    return io_sample_run(inner->sample, key, sample_times);
}

// 是否在偏差范围内
// inner: [in] 控制句柄 (io_key_sample_t)
// curr: [in] 当前值
// record: [in] 记录值
// return: =true, 偏差允许
static bool is_in_dev(io_key_sample_t inner, uint16_t curr, uint16_t record)
{
    if (curr > (record + inner->allow_dev))
    {
        return false;
    }
    else if (record < inner->allow_dev)
    {
        return true;
    }
    else if (curr >= (record - inner->allow_dev))
    {
        return true;
    }
    return false;
}

// 获取按下的按键
// v_handle: [in] 控制句柄 (io_key_handle_t)
// return: =IO_KEY_INVALID, 无按键按下; =else, 按下的按键索引
static uint8_t s_get_press(void *v_handle)
{
    io_key_handle_t handle = get_global_handle(v_handle);
    io_key_sample_t inner = get_inner_handle(v_handle);

    // 读取数据
    uint8_t key = inner->is_one_pin ? 0 : inner->total;
    uint16_t raw = s_get_raw(handle, key, inner->sample_times);
    io_sample_res_t sample = io_sample_result(inner->sample);

    // 阈值判断
    const io_key_sample_item_t *p_item;
    for (uint8_t i = 0; i < inner->total; ++i)
    {
        p_item = &(inner->p_item[i]);
        if (!inner->is_one_pin)
        {
            if (!sample[i].is_valid)
            {
                continue;
            }
            raw = sample[i].ret;
        }
        if (is_in_dev(inner, raw, p_item->trigger))
        {
            ESP_LOGD(TAG, "idx %d channel_%d pressed", i, p_item->pin);
            return i;
        }
    }
    return IO_KEY_INVALID;
}

// 校准结果处理 (将校准得到的触发值写入各按键)
// v_handle: [in] 控制句柄 (io_key_handle_t)
// p_static: [in] 静态值
// p_trigger: [in] 触发值
static void cal_result_handler(void *v_handle, const uint16_t *p_static, const uint16_t *p_trigger)
{
    io_key_sample_t inner = get_inner_handle(v_handle);
    for (uint8_t i = 0; i < inner->total; i++)
    {
        io_key_sample_item_t *p_item = &(inner->p_item[i]);
        p_item->trigger = p_trigger[i];
    }
}

// 校准结果(触发值)
void io_key_get_cal_result(io_key_handle_t handle, uint16_t *p_result)
{
    io_key_sample_t inner = get_inner_handle(handle);
    for (uint8_t i = 0; i < inner->total; i++)
    {
        const io_key_sample_item_t *p_item = (const io_key_sample_item_t *)&(inner->p_item[i]);
        p_result[i] = p_item->trigger;
    }
}
