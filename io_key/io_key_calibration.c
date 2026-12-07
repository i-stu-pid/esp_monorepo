//------------------------------------说明------------------------------------
// 按键校准
// 建议在上电初始化时调用, 确保无任意按键按下
// 适用于 adc按键 以及 触摸按键
// 使用方法:
//   1. io_key_cal_install() 安装
//   2. io_key_cal_start() 开始校准
//   3. io_key_wait_cal_done() 等待校准结束
//
// 注意事项:
// - 校准过程会占用按键互斥锁 (handle->mutex), 校准期间按键监听任务无法执行

//------------------------------------引用------------------------------------
#include "io_key.h"
#include "io_key_priv.h"

//------------------------------------宏定义------------------------------------
static const char *TAG = "io_key_cal";

//------------------------------------全局变量------------------------------------

//------------------------------------外部函数------------------------------------

//------------------------------------声明------------------------------------
#define get_global_handle(handle) ((io_key_handle_t)(handle))
#define get_cal_handle(handle) (get_global_handle(handle)->p_cal)
static void cal_task(void *p_param);
static void io_key_cal_cb(io_key_handle_t handle);

//------------------------------------函数------------------------------------
// 安装
esp_err_t io_key_cal_install(io_key_cal_cfg_t *p_cfg, void *handle)
{
    ESP_LOGI(TAG, "install cal");
    io_key_handle_t global = get_global_handle(handle);

    // 句柄
    if (global->p_cal)
    {
        ESP_LOGE(TAG, "already install cal");
        return ESP_OK;
    }
    global->p_cal = calloc(1, sizeof(io_key_cal_param_t));
    if (!global->p_cal)
    {
        ESP_LOGE(TAG, "malloc cal param fail");
        return ESP_FAIL;
    }
    io_key_cal_t p_cal = global->p_cal;

    // 配置
    p_cal->total = p_cfg->total;             // 总数
    p_cal->priority = p_cfg->priority;       // 优先级
    p_cal->dev_val = p_cfg->dev_val;         // 允许偏差
    p_cal->val_is_only = p_cfg->val_is_only; // 每个按键的值都不相同 (adc按键)

    // 单个按键采样值获取接口
    if (!p_cfg->get_raw)
    {
        ESP_LOGE(TAG, "get_raw is null");
        return ESP_FAIL;
    }
    p_cal->get_raw = p_cfg->get_raw;

    // 校准结果回调
    if (!p_cfg->result_cb)
    {
        ESP_LOGE(TAG, "result_cb is null");
        return ESP_FAIL;
    }
    p_cal->result_cb = p_cfg->result_cb;

    // 静态值
    uint16_t array_size = sizeof(uint16_t) * p_cal->total;
    p_cal->p_static = (uint16_t *)malloc(array_size);
    if (!p_cal->p_static)
    {
        ESP_LOGE(TAG, "malloc none array fail");
        return ESP_FAIL;
    }
    if (p_cfg->p_static) // 理论值
    {
        memcpy(p_cal->p_static, p_cfg->p_static, array_size);
    }
    else
    {
        memset(p_cal->p_static, IO_KEY_CAL_INVALID_VAL, array_size);
    }

    // 各按键触发值
    array_size = sizeof(uint16_t) * p_cal->total;
    p_cal->p_trigger = (uint16_t *)malloc(array_size);
    if (!p_cal->p_trigger)
    {
        ESP_LOGE(TAG, "malloc raw array fail");
        return ESP_FAIL;
    }
    if (p_cfg->p_trigger) // 理论值
    {
        memcpy(p_cal->p_trigger, p_cfg->p_trigger, array_size);
    }
    else
    {
        memset(p_cal->p_trigger, IO_KEY_CAL_INVALID_VAL, array_size);
    }

    // 事件组
    p_cal->event_group = xEventGroupCreate();
    return ESP_OK;
}

// 启动校准
esp_err_t io_key_cal_start(io_key_handle_t handle, io_key_cal_cb_t cb, void *usr_data)
{
    io_key_cal_t p_cal = get_cal_handle(handle);
    if (!p_cal)
    {
        ESP_LOGE(TAG, "p_cal is NULL");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "cal start");

    //-------------参数---------------//
    p_cal->key = 0;                     // 按键
    p_cal->state = IO_KEY_CAL_RECORD_NONE; // 状态
    p_cal->keep_tick_cnt = 0;           // 长按保持滴答计数
    p_cal->err_cnt = 0;                 // 出错计数

    //-------------任务---------------//
    // 删除
    if (p_cal->task)
    {
        vTaskDelete(p_cal->task);
    }
    // 注册回调
    p_cal->cb = cb;
    p_cal->usr_data = usr_data;
    // 创建
    BaseType_t ret = xTaskCreatePinnedToCore(
        cal_task,           // 任务函数
        TAG,                // 任务名称
        IO_KEY_CAL_TASK_STACK, // 任务堆栈
        (void *)handle,     // 任务参数
        p_cal->priority,    // 任务优先级
        &(p_cal->task),     // 任务句柄
        tskNO_AFFINITY           // 指定任务运行核心 (0 或 1 或 tskNO_AFFINITY), 通常 WiFi / bt 相关放 core 0
    );
    if (ret == pdFAIL)
    {
        ESP_LOGE(TAG, "cal task create fail");
        return ESP_FAIL;
    }
    // 标记
    xEventGroupSetBits(p_cal->event_group, IO_KEY_CAL_RUNNING_BIT);
    return ESP_OK;
}

// 停止校准
void io_key_cal_stop(io_key_handle_t handle)
{
    // 获取句柄
    io_key_cal_t p_cal = get_cal_handle(handle);
    if (!p_cal)
    {
        ESP_LOGE(TAG, "p_cal is NULL");
        return;
    }
    ESP_LOGI(TAG, "cal stop");
    // 检查
    if (!p_cal->task)
    {
        ESP_LOGE(TAG, "cal task is null");
        return;
    }
    // 停止 (删除)
    rtos_notice(p_cal->task, false, IO_KEY_CAL_NOTICE_STOP); // 触发任务结束
}

// 等待校准完成
void io_key_wait_cal_done(io_key_handle_t handle)
{
    ESP_LOGI(TAG, "cal wait done");
    io_key_cal_t p_cal = get_cal_handle(handle);
    if (!p_cal)
    {
        ESP_LOGE(TAG, "p_cal is NULL");
        return;
    }
    // 等待校准完成
    xEventGroupWaitBits(
        p_cal->event_group,  // 事件组
        IO_KEY_CAL_RUNNING_BIT, // 标志位
        pdTRUE,              // 自动清标志
        pdFALSE,             // 等待全部满足
        portMAX_DELAY        // 时间
    );
}

// 是否在校准中
bool io_key_is_cal_running(io_key_handle_t handle)
{
    io_key_cal_t p_cal = get_cal_handle(handle);
    if (!p_cal)
    {
        ESP_LOGE(TAG, "p_cal is NULL");
        return false;
    }
    EventBits_t bits = xEventGroupGetBits(p_cal->event_group);
    return is_set_bit(bits, IO_KEY_CAL_RUNNING_BIT);
}

// 是否在偏差范围内
// p_cal: [in] 控制句柄
// curr: [in] 当前值
// record: [in] 记录值
// return: =true, 偏差允许
static bool is_in_dev(io_key_cal_t p_cal, uint16_t curr, uint16_t record)
{
    if (curr > (record + p_cal->dev_val))
    {
        return false;
    }
    else if (record < p_cal->dev_val)
    {
        return true;
    }
    else if (curr >= (record - p_cal->dev_val))
    {
        return true;
    }
    return false;
}

// 无按键按下
// handle: [in] 控制句柄
// return: =true, 无按键按下
static bool is_idle(io_key_handle_t handle)
{
    io_key_cal_t p_cal = get_cal_handle(handle);
    uint16_t data = p_cal->get_raw(handle, p_cal->key, IO_KEY_CAL_SAMPLE_TIMES);
    return is_in_dev(p_cal, data, p_cal->p_static[p_cal->key]);
}

// 更新记录
// handle: [in] 控制句柄
// target: [in] 更新的按键号
// return: =true, 更新成功
static bool update_record(io_key_handle_t handle, uint8_t target)
{
    // 采样
    io_key_cal_t p_cal = get_cal_handle(handle);
    uint16_t data = p_cal->get_raw(handle, p_cal->key, IO_KEY_CAL_SAMPLE_TIMES);
    // 冲突检测
    if (p_cal->val_is_only)
    {
        for (uint8_t i = 0; i < p_cal->total; i++)
        {
            if (i == target)
            {
                continue;
            }
            else if (is_in_dev(p_cal, data, p_cal->p_trigger[i]))
            {
                return false;
            }
        }
    }
    // 更新
    p_cal->p_trigger[target] = data;
    return true;
}

// 校准任务 (状态机 + 事件回调)
// p_param: [in] 任务传参 (io_key_handle_t)
static void cal_task(void *p_param)
{
    // 参数
    io_key_handle_t handle = (io_key_handle_t)p_param;
    io_key_cal_t p_cal = get_cal_handle(handle);
    uint32_t notice = 0;
    uint8_t state_updated = true;
    uint16_t val_backup = 0;

    // 获取互斥锁
    xSemaphoreTake(handle->mutex, portMAX_DELAY);

    // 执行
    io_key_cal_cb(handle); // 等待按下
    while (1)
    {
        // 状态机
        switch (p_cal->state)
        {
            // 记录无按键按下时的值
        case IO_KEY_CAL_RECORD_NONE:
        case IO_KEY_CAL_RECORD_NONE_AGAIN:
            p_cal->keep_tick_cnt += 1; // 保持计数
            if (p_cal->keep_tick_cnt == IO_KEY_CAL_WAIT_READY_TICK_CNT)
            {
                val_backup = p_cal->p_static[p_cal->key];
                p_cal->p_static[p_cal->key] = p_cal->get_raw(handle, p_cal->key, IO_KEY_CAL_SAMPLE_TIMES);
                // 校验
                if ((val_backup != IO_KEY_CAL_INVALID_VAL) && !is_in_dev(p_cal, p_cal->p_static[p_cal->key], val_backup))
                {
                    p_cal->state = IO_KEY_CAL_RECORD_NONE_AGAIN;
                    p_cal->err_cnt += 1;
                }
                else
                {
                    p_cal->state = IO_KEY_CAL_WAIT_PRESS;
                }
                state_updated = true;
            }
            break;

        // 等待按下
        case IO_KEY_CAL_WAIT_PRESS:
        case IO_KEY_CAL_WAIT_PRESS_AGAIN:
            if (is_idle(handle) == false)
            {
                p_cal->state = IO_KEY_CAL_WAIT_READY;
                state_updated = true;
                p_cal->keep_tick_cnt = 0;
            }
            break;

        // 等待就绪
        case IO_KEY_CAL_WAIT_READY:
            p_cal->keep_tick_cnt += 1; // 保持计数
            if (is_idle(handle))       // 中途释放 -> 重按
            {
                p_cal->state = IO_KEY_CAL_WAIT_PRESS_AGAIN;
                p_cal->err_cnt += 1;
                state_updated = true;
            }
            else if (p_cal->keep_tick_cnt == IO_KEY_CAL_WAIT_READY_TICK_CNT) // 稳定 -> 记录
            {
                if (update_record(handle, p_cal->key)) // 成功 -> 等待释放
                {
                    p_cal->state = IO_KEY_CAL_WAIT_RELEASE;
                    ESP_LOGI(TAG, "cal %d raw %d none %d", p_cal->key, p_cal->p_trigger[p_cal->key], p_cal->p_static[p_cal->key]);
                }
                else // 失败 -> 等待释放后重按
                {
                    p_cal->state = IO_KEY_CAL_UPDATE_FAIL;
                    p_cal->err_cnt += 1;
                }
                state_updated = true;
            }
            break;

            // 等待释放
        case IO_KEY_CAL_WAIT_RELEASE:
        case IO_KEY_CAL_UPDATE_FAIL:
            if (is_idle(handle)) // 释放
            {
                // 切换下一按键
                if (p_cal->state != IO_KEY_CAL_UPDATE_FAIL)
                {
                    p_cal->key += 1;
                    p_cal->err_cnt = 0; // 重置
                }
                // 状态更新
                if (p_cal->key == p_cal->total) // 校准完毕
                {
                    p_cal->state = IO_KEY_CAL_DONE;
                }
                else if (p_cal->val_is_only) // 值唯一
                {
                    if (p_cal->state != IO_KEY_CAL_UPDATE_FAIL)
                    {
                        p_cal->p_static[p_cal->key] = p_cal->p_static[p_cal->key - 1];
                    }
                    p_cal->state = IO_KEY_CAL_WAIT_PRESS;
                }
                else // 记录无按下的值
                {
                    p_cal->state = IO_KEY_CAL_RECORD_NONE;
                }
                state_updated = true;
            }
            break;

        default:
            ESP_LOGE(TAG, "cal state %u not cover", p_cal->state);
            break;
        }

        // 检查错误次数
        if (p_cal->err_cnt >= IO_KEY_CAL_ERR_CNT_MAX)
        {
            p_cal->state = IO_KEY_CAL_FAIL_DONE;
            state_updated = true;
        }

        // 状态改变 -> 回调
        if (state_updated)
        {
            io_key_cal_cb(handle);
            // 完成回调
            if (p_cal->state == IO_KEY_CAL_DONE)
            {
                if (p_cal->result_cb)
                {
                    ESP_LOGI(TAG, "cal result cb: [i: pressed / released]");
                    for (uint8_t i = 0; i < p_cal->total; i++)
                    {
                        ESP_LOGI(TAG, "%d: %d / %d", i, p_cal->p_trigger[i], p_cal->p_static[i]);
                    }
                    p_cal->result_cb(handle, p_cal->p_static, p_cal->p_trigger);
                }
                break;
            }
            // 出错过多退出
            else if (p_cal->state == IO_KEY_CAL_FAIL_DONE)
            {
                DELAY_MS(SECOND_TO_MS(2));
                break;
            }
            state_updated = false;
        }

        // 等待通知
        if (rtos_wait_notice_pass(&notice, IO_KEY_CAL_TICK_MS))
        {
            ESP_LOGI(TAG, "recv notice: %lu", notice);
            if (notice == IO_KEY_CAL_NOTICE_STOP)
            {
                ESP_LOGI(TAG, "notice to stop, delect self");
                break; // 收到通知 -> 结束
            }
        }
    }

    // 释放互斥锁
    xSemaphoreGive(handle->mutex);
    // 清标记
    xEventGroupClearBits(p_cal->event_group, IO_KEY_CAL_RUNNING_BIT);
    // 删除
    vTaskDelete(NULL);
}

// 事件调试信息
// handle: [in] 控制句柄
static void io_key_cal_cb(io_key_handle_t handle)
{
    // 参数
    io_key_cal_t p_cal = get_cal_handle(handle);

    // 提示信息
    char tips[32] = {0};
    switch (p_cal->state)
    {
        // 记录无按键按下时的值
    case IO_KEY_CAL_RECORD_NONE:
        strcpy(tips, "释放所有按键 ...");
        ESP_LOGI(TAG, "%s", tips);
        break;

        // 等待按下
    case IO_KEY_CAL_WAIT_PRESS:
        sprintf(tips, "按下 Key_%u 并保持", p_cal->key);
        ESP_LOGI(TAG, "%s", tips);
        break;

        // 等待重按
    case IO_KEY_CAL_WAIT_PRESS_AGAIN:
        sprintf(tips, "重按 Key_%u 并保持", p_cal->key);
        ESP_LOGI(TAG, "%s", tips);
        break;

    // 等待就绪
    case IO_KEY_CAL_WAIT_READY:
        strcpy(tips, "校准中, 请保持 ...");
        ESP_LOGI(TAG, "%s", tips);
        break;

    // 等待释放
    case IO_KEY_CAL_WAIT_RELEASE:
        strcpy(tips, "请松开 ...");
        ESP_LOGI(TAG, "%s", tips);
        break;

    // 更新失败
    case IO_KEY_CAL_UPDATE_FAIL:
        sprintf(tips, "按键错误, 请松开");
        ESP_LOGI(TAG, "%s", tips);
        break;

    // 校准完毕
    case IO_KEY_CAL_DONE:
        strcpy(tips, "已校准完毕");
        ESP_LOGI(TAG, "%s", tips);
        break;

    // 出错过多退出
    case IO_KEY_CAL_FAIL_DONE:
        strcpy(tips, "错误过多, 校准结束");
        ESP_LOGI(TAG, "%s", tips);
        break;

    default:
        strcpy(tips, "内部错误, 请重启 ...");
        ESP_LOGE(TAG, "cal event %u not cover", p_cal->state);
        break;
    }

    // 回调
    if (p_cal->cb)
    {
        p_cal->cb(handle, p_cal->state, tips, p_cal->usr_data);
    }
}
