/** @file io_key_calibration.c @brief 实现采样型按键的基准采集与阈值校准状态机。 */
//------------------------------------说明------------------------------------
// 按键校准
// 建议在上电初始化时调用, 确保无任意按键按下
// 适用于 adc按键 以及 触摸按键
// 使用方法:
//   1. io_key_cal_install() 安装
//   2. io_key_cal_start() 开始校准
//   3. io_key_cal_wait_done() 等待校准结束

//------------------------------------引用------------------------------------
#include "io_key_calibration.h"
#include "esp_log.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    TASK_LOOP_MS = 20,     // 切片时间 (ms) (一个滴答)
    WAIT_READY_MS = 1000,  // 等待稳定 (ms)
    TASK_STACK = 1024 * 4, // 任务堆栈
    ERR_CNT_MAX = 5,       // 最大出错次数
} settings_e;

// 通知值
typedef enum
{
    NOTICE_INVALID = 0, // 无效
    NOTICE_STOP,        // 停止
    NOTICE_START,       // 运行
} notice_e;

// 事件组
typedef enum
{
    EG_BIT_RUNING = (1UL << 0), // 运行
    EG_BIT_STOP = (1UL << 1),   // 停止
} event_bits_e;

//------------------------------------结构体------------------------------------
// 运行参数
typedef struct
{
    io_key_cal_cfg_t cfg;     // 配置
    io_key_cal_ext_cfg_t ext; // 扩展配置
    EventGroupHandle_t eg;    // 事件组
    TaskHandle_t task;        // 任务句柄
    io_key_cal_cb_func_t cb;  // 回调函数
    void *udata;              // 回传用户参数
    uint8_t idx;              // 当前校准索引
    uint8_t step;             // 阶段
    uint8_t hold_cnt;         // 长按保持滴答计数
    uint8_t err_cnt;          // 出错计数
    uint16_t *p_static;       // 静态值
    uint16_t *p_trigger;      // 触发值
} io_key_cal_param_t;

// 控制句柄
typedef io_key_cal_param_t *io_key_cal_t;

//------------------------------------全局变量------------------------------------
static const char *TAG = "io_key_cal";

//------------------------------------声明------------------------------------
static uint16_t *create_val_array(uint16_t size);
static esp_err_t set_run_state(io_key_cal_t cal, bool start);
static bool is_idle(io_key_cal_t cal);
static void task_process(void *param);
static void call_user_step(io_key_cal_t cal);

//------------------------------------函数------------------------------------
// 获取句柄
static inline io_key_cal_t cal_handle(io_key_t handle)
{
    return handle ? handle->cal : NULL;
}

// 初始化
esp_err_t io_key_cal_init(io_key_t handle, io_key_cal_cfg_t *cfg, io_key_cal_ext_cfg_t *ext)
{
    if (!cfg || !cfg->get_raw)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    // 创建
    io_key_cal_t cal = (io_key_cal_t)calloc(1, sizeof(io_key_cal_param_t));
    if (!cal)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    handle->cal = cal;

    // 静态值
    cal->p_static = create_val_array(cfg->total * sizeof(uint16_t));
    if (!cal->p_static)
    {
        ESP_LOGE(TAG, "malloc fail");
        io_key_cal_deinit(handle);
        return ESP_ERR_NO_MEM;
    }

    // 触发值
    cal->p_trigger = create_val_array(cfg->total * sizeof(uint16_t));
    if (!cal->p_trigger)
    {
        ESP_LOGE(TAG, "malloc fail");
        io_key_cal_deinit(handle);
        return ESP_ERR_NO_MEM;
    }

    // 事件组
    cal->eg = xEventGroupCreate();
    if (!cal->eg)
    {
        ESP_LOGE(TAG, "create eg fail");
        io_key_cal_deinit(handle);
        return ESP_ERR_NO_MEM;
    }

    // 成功
    cal->cfg = *cfg; // 配置
    if (ext)         // 扩展配置
    {
        cal->ext = *ext;
    }
    else
    {
        cal->ext.err_cnt_max = ERR_CNT_MAX;
        cal->ext.task_loop_ms = TASK_LOOP_MS;
        cal->ext.wait_ready_ms = WAIT_READY_MS;
    }
    set_run_state(cal, false); // 运行状态
    return ESP_OK;
}

// 创建数据数组
// size: [in] 数组大小
static uint16_t *create_val_array(uint16_t size)
{
    uint16_t *arr = (uint16_t *)malloc(size);
    if (arr)
    {
        for (uint16_t i = 0; i < (size / sizeof(uint16_t)); i++)
        {
            arr[i] = IO_KEY_CAL_INVALID_VAL;
        }
    }
    return arr;
}

// 注销
void io_key_cal_deinit(io_key_t handle)
{
    ESP_LOGI(TAG, "deinit");
    io_key_cal_t cal = cal_handle(handle);
    if (cal)
    {
        if (cal->task)
        {
            vTaskDelete(cal->task);
            cal->task = NULL;
        }
        if (cal->eg)
        {
            vEventGroupDelete(cal->eg);
            cal->eg = NULL;
        }
        if (cal->p_static)
        {
            free(cal->p_static);
            cal->p_static = NULL;
        }
        if (cal->p_trigger)
        {
            free(cal->p_trigger);
            cal->p_trigger = NULL;
        }
        free(cal);
        handle->cal = NULL; // 清空句柄, 防止悬空
    }
}

// 标记运行状态
static esp_err_t set_run_state(io_key_cal_t cal, bool start)
{
    if (!cal)
        return ESP_ERR_INVALID_ARG;

    if (start)
    {
        xEventGroupSetBits(cal->eg, EG_BIT_RUNING);
        xEventGroupClearBits(cal->eg, EG_BIT_STOP);
    }
    else
    {
        xEventGroupClearBits(cal->eg, EG_BIT_RUNING);
        xEventGroupSetBits(cal->eg, EG_BIT_STOP);
    }
    return ESP_OK;
}

// 启动校准
esp_err_t io_key_cal_start(io_key_t handle, io_key_cal_cb_func_t cb, void *udata)
{
    io_key_cal_t cal = cal_handle(handle);
    if (!cal)
        return ESP_ERR_INVALID_ARG;

    // 运行状态
    if (cal->task)
    {
        ESP_LOGW(TAG, "already run");
        return ESP_OK;
    }
    ESP_LOGI(TAG, "start");

    // 参数
    cal->idx = 0;                       // 按键索引
    cal->step = IO_KEY_CAL_RECORD_NONE; // 状态
    cal->hold_cnt = 0;                  // 长按保持滴答计数
    cal->err_cnt = 0;                   // 出错计数

    // 创建
    BaseType_t ret = xTaskCreate(
        task_process,      // 任务函数
        TAG,               // 任务名称
        TASK_STACK,        // 任务堆栈
        (void *)cal,       // 任务参数
        cal->cfg.priority, // 任务优先级
        &(cal->task)       // 任务句柄
    );
    if ((ret == pdFAIL) || !cal->task)
    {
        ESP_LOGE(TAG, "create task fail");
        return ESP_FAIL;
    }

    // 运行状态
    set_run_state(cal, true);
    return ESP_OK;
}

// 停止校准
esp_err_t io_key_cal_stop(io_key_t handle)
{
    io_key_cal_t cal = cal_handle(handle);
    if (!cal->task)
        return ESP_ERR_INVALID_ARG;

    ESP_LOGI(TAG, "stop");
    xTaskNotify(cal->task, NOTICE_STOP, eSetValueWithOverwrite);
    return ESP_OK;
}

// 等待校准完成
esp_err_t io_key_cal_wait_done(io_key_t handle)
{
    io_key_cal_t cal = cal_handle(handle);
    if (!cal)
        return ESP_ERR_INVALID_ARG;

    ESP_LOGI(TAG, "wait done");
    xEventGroupWaitBits(cal->eg, EG_BIT_STOP, pdFALSE, pdFALSE, portMAX_DELAY);
    return ESP_OK;
}

// 是否在偏差范围内
bool io_key_val_is_in_dev(uint16_t curr, uint16_t record, uint8_t allow_dev)
{
    if (curr > (record + allow_dev))
    {
        return false;
    }
    else if (record < allow_dev)
    {
        return true;
    }
    else if (curr >= (record - allow_dev))
    {
        return true;
    }
    return false;
}

// 无按键按下
// cal: [in] 控制句柄
// return: =true, 无按键按下
static bool is_idle(io_key_cal_t cal)
{
    io_key_cal_cfg_t *cfg = &(cal->cfg);
    uint16_t data;
    if (cfg->get_raw(cal->idx, &data, cfg->usr_data) != ESP_OK)
        return true;
    return io_key_val_is_in_dev(data, cal->p_static[cal->idx], cfg->allow_dev);
}

// 更新记录
// cal: [in] 控制句柄
// target: [in] 更新的按键号
// return: =true, 更新成功
static bool update_record(io_key_cal_t cal, uint8_t target)
{
    io_key_cal_cfg_t *cfg = &(cal->cfg);
    // 采样
    uint16_t data;
    if (cfg->get_raw(cal->idx, &data, cfg->usr_data) != ESP_OK)
        return false;
    // 冲突检测
    if (cfg->val_only)
    {
        for (uint8_t i = 0; i < cfg->total; i++)
        {
            if (i == target)
            {
                continue;
            }
            else if (io_key_val_is_in_dev(data, cal->p_trigger[i], cfg->allow_dev))
            {
                return false;
            }
        }
    }
    // 更新
    cal->p_trigger[target] = data;
    return true;
}

// 校准任务 (状态机 + 事件回调)
// param: [in] 任务传参 (io_key_cal_t)
static void task_process(void *param)
{
    // 参数
    io_key_cal_t cal = (io_key_cal_t)param;
    io_key_cal_cfg_t *cfg = &(cal->cfg);
    esp_err_t ret = ESP_OK;
    uint32_t notice = NOTICE_INVALID;
    uint16_t val_backup = 0;
    uint8_t step_updated = true;
    const uint8_t err_cnt_max = cal->ext.err_cnt_max;
    const uint8_t task_loop_ms = cal->ext.task_loop_ms;
    const uint16_t wait_ready_cnt = cal->ext.wait_ready_ms / task_loop_ms;

    // 执行
    call_user_step(cal); // 等待按下
    while (1)
    {
        // 状态机
        switch (cal->step)
        {
            // 记录无按键按下时的值
        case IO_KEY_CAL_RECORD_NONE:
        case IO_KEY_CAL_RECORD_NONE_AGAIN:
            cal->hold_cnt += 1; // 保持计数
            if (cal->hold_cnt == wait_ready_cnt)
            {
                val_backup = cal->p_static[cal->idx];
                ret = cfg->get_raw(cal->idx, &(cal->p_static[cal->idx]), cfg->usr_data);
                // 校验
                if ((ret != ESP_OK) ||
                    ((val_backup != IO_KEY_CAL_INVALID_VAL) && !io_key_val_is_in_dev(cal->p_static[cal->idx], val_backup, cfg->allow_dev)))
                {
                    cal->step = IO_KEY_CAL_RECORD_NONE_AGAIN;
                    cal->err_cnt += 1;
                }
                else
                {
                    cal->step = IO_KEY_CAL_WAIT_PRESS;
                }
                step_updated = true;
            }
            break;

        // 等待按下
        case IO_KEY_CAL_WAIT_PRESS:
        case IO_KEY_CAL_WAIT_PRESS_AGAIN:
            if (is_idle(cal) == false)
            {
                cal->step = IO_KEY_CAL_WAIT_READY;
                step_updated = true;
                cal->hold_cnt = 0;
            }
            break;

        // 等待就绪
        case IO_KEY_CAL_WAIT_READY:
            cal->hold_cnt += 1; // 保持计数
            if (is_idle(cal))   // 中途释放 -> 重按
            {
                cal->step = IO_KEY_CAL_WAIT_PRESS_AGAIN;
                cal->err_cnt += 1;
                step_updated = true;
            }
            else if (cal->hold_cnt == wait_ready_cnt) // 稳定 -> 记录
            {
                if (update_record(cal, cal->idx)) // 成功 -> 等待释放
                {
                    cal->step = IO_KEY_CAL_WAIT_RELEASE;
                    ESP_LOGI(TAG, "cal %d raw %d none %d", cal->idx, cal->p_trigger[cal->idx], cal->p_static[cal->idx]);
                }
                else // 失败 -> 等待释放后重按
                {
                    cal->step = IO_KEY_CAL_UPDATE_FAIL;
                    cal->err_cnt += 1;
                }
                step_updated = true;
            }
            break;

            // 等待释放
        case IO_KEY_CAL_WAIT_RELEASE:
        case IO_KEY_CAL_UPDATE_FAIL:
            if (is_idle(cal)) // 释放
            {
                // 切换下一按键
                if (cal->step != IO_KEY_CAL_UPDATE_FAIL)
                {
                    cal->idx += 1;
                    cal->err_cnt = 0; // 重置
                }
                // 状态更新
                if (cal->idx == cfg->total) // 校准完毕
                {
                    cal->step = IO_KEY_CAL_DONE;
                }
                else if (cfg->val_only) // 值唯一
                {
                    if (cal->step != IO_KEY_CAL_UPDATE_FAIL)
                    {
                        cal->p_static[cal->idx] = cal->p_static[cal->idx - 1];
                    }
                    cal->step = IO_KEY_CAL_WAIT_PRESS;
                }
                else // 记录无按下的值
                {
                    cal->step = IO_KEY_CAL_RECORD_NONE;
                }
                step_updated = true;
            }
            break;

        default:
            ESP_LOGE(TAG, "cal state %u not cover", cal->step);
            break;
        }

        // 检查错误次数
        if (cal->err_cnt >= err_cnt_max)
        {
            cal->step = IO_KEY_CAL_FAIL_DONE;
            step_updated = true;
        }

        // 状态改变 -> 回调
        if (step_updated)
        {
            call_user_step(cal);
            // 完成
            if (cal->step == IO_KEY_CAL_DONE)
            {
                ESP_LOGI(TAG, "cal result cb: [i: trigger / static]");
                for (uint8_t i = 0; i < cfg->total; i++)
                {
                    ESP_LOGI(TAG, "%d: %d / %d", i, cal->p_trigger[i], cal->p_static[i]);
                }
                break;
            }
            // 出错过多退出
            else if (cal->step == IO_KEY_CAL_FAIL_DONE)
            {
                vTaskDelay(pdMS_TO_TICKS(1000 * 2)); // 用户体验延时
                break;
            }
            step_updated = false;
        }

        // 等待通知
        if (xTaskNotifyWait(0, ULONG_MAX, &notice, pdMS_TO_TICKS(task_loop_ms)) == pdPASS)
        {
            if (notice == NOTICE_STOP)
            {
                ESP_LOGI(TAG, "notice to stop, delect self");
                break; // 收到通知 -> 结束
            }
        }
    }

    // 清标记
    set_run_state(cal, false);
    // 删除 (先置空句柄, 再删除自身, 防止二次 start 读到悬空句柄)
    cal->task = NULL;
    vTaskDelete(NULL);
}

// 获取静态值
const uint16_t *io_key_cal_get_static_result(io_key_t handle)
{
    io_key_cal_t cal = cal_handle(handle);
    return cal ? cal->p_static : NULL;
}

// 获取触发值
const uint16_t *io_key_cal_get_trigger_result(io_key_t handle)
{
    io_key_cal_t cal = cal_handle(handle);
    return cal ? cal->p_trigger : NULL;
}

// 事件调试信息
// cal: [in] 控制句柄
static void call_user_step(io_key_cal_t cal)
{
    // 提示信息
    char tips[32] = {0};
    switch (cal->step)
    {
        // 记录无按键按下时的值
    case IO_KEY_CAL_RECORD_NONE:
        strcpy(tips, "释放所有按键 ...");
        break;

        // 等待按下
    case IO_KEY_CAL_WAIT_PRESS:
        sprintf(tips, "按下 Key_%u 并保持", cal->idx);
        break;

        // 等待重按
    case IO_KEY_CAL_WAIT_PRESS_AGAIN:
        sprintf(tips, "重按 Key_%u 并保持", cal->idx);
        break;

    // 等待就绪
    case IO_KEY_CAL_WAIT_READY:
        strcpy(tips, "校准中, 请保持 ...");
        break;

    // 等待释放
    case IO_KEY_CAL_WAIT_RELEASE:
        strcpy(tips, "请松开 ...");
        break;

    // 更新失败
    case IO_KEY_CAL_UPDATE_FAIL:
        sprintf(tips, "按键错误, 请松开");
        break;

    // 校准完毕
    case IO_KEY_CAL_DONE:
        strcpy(tips, "已校准完毕");
        break;

    // 出错过多退出
    case IO_KEY_CAL_FAIL_DONE:
        strcpy(tips, "错误过多, 校准结束");
        break;

    default:
        strcpy(tips, "内部错误, 请重启 ...");
        ESP_LOGE(TAG, "cal event %u not cover", cal->step);
        break;
    }

    // 回调
    ESP_LOGI(TAG, "%s", tips);
    if (cal->cb)
    {
        cal->cb(cal->step, tips, cal->udata);
    }
}
