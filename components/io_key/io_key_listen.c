/** @file io_key_listen.c @brief 实现按键去抖、点击/长按状态机和事件分发。 */
//------------------------------------说明------------------------------------
// 通用的按键监听驱动程序 (不支持多个按键同时按下)
// 在外部实现 io_key_get_press_idx_t() 函数, 用于获取按下的按键, 以适配不同类型的按键 (gpio/adc/touch)
//
// 初始化完成后, 按键监听方法:
//   1. 调用 io_key_listen_register() 注册事件回调
//   2. 调用 io_key_listen_start() 开始监听
//
// 注意事项:
// - 监听任务轮询周期为 TASK_LOOP_MS (20ms)

//------------------------------------引用------------------------------------
#include "io_key_listen.h"
#include "esp_log.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    TASK_LOOP_MS = 20,                                                       // 切片时间 (ms)
    TASK_STACK = 1024 * 4,                                                   // 任务堆栈
    COMBO_MAX = ((1UL << 8) - 1),                                            // 最大连按次数
    MULTI_CLICK_WAIT_NEXT_MAX_MS = 200,                                      // 等待下一次时间 (超过限额, 连击失败)
    MULTI_CLICK_WAIT_NEXT_MAX = MULTI_CLICK_WAIT_NEXT_MAX_MS / TASK_LOOP_MS, // 等待下一次计数 (超过限额, 连击失败)
    LONG_PRESS_MULTI_CB_MS = 120,                                            // 长按 多次回调 回调间隔时间 (ms)
    LONG_PRESS_MULTI_CB_CNT = LONG_PRESS_MULTI_CB_MS / TASK_LOOP_MS,         // 长按 多次回调 回调间隔次数
} settings_e;

// 状态
typedef enum
{
    IO_KEY_WAIT_PRESS = IO_KEY_EVENT_TOTAL, // 等待按下
    IO_KEY_WAIT_RELEASE,                    // 等待释放
    IO_KEY_CLICK_DONE,                      // 单击/连击完成
} state_e;

// 事件
typedef enum
{
    EG_BIT_RUNING = (1UL << 0), // 运行
    EG_BIT_STOP = (1UL << 1),   // 停止
} event_bits_e;

// 通知值
typedef enum
{
    NOTICE_INVALID = 0, // 无效
    NOTICE_STOP,        // 停止
    NOTICE_START,       // 运行
} notice_e;

//------------------------------------结构体------------------------------------
// 回调
typedef struct
{
    io_key_listen_cb_func_t func; // 回调函数
    void *udata;                  // 回传用户参数
} io_key_listen_cb_t;

// 运行参数
typedef struct
{
    io_key_listen_cb_t cb[IO_KEY_EVENT_TOTAL]; // 回调
    io_key_get_press_idx_t get_press_idx;      // 按键索引获取接口
    void *usr_data;                            // 接口回传的用户数据
    TaskHandle_t task;                         // 任务句柄
    EventGroupHandle_t eg;                     // 事件组
    int8_t idx;                                // 触发索引
    int8_t temp_idx;                           // 临时索引, 用于消抖
    uint8_t state;                             // 状态
    uint8_t click_cnt;                         // 连按计数
    uint32_t hold_cnt;                         // 长按保持计数
    uint32_t hold_cnt_min;                     // 达到此值即为长按
    uint8_t wait_next_cnt;                     // 等待下一次计数 (超过限额, 连击失败)
    uint8_t long_cb_once;                      // 长按只回调一次
    uint8_t combo_max;                         // 连击达到此值, 立即回调, 然后重新计数
    uint8_t reserved;                          // 保留
} io_key_listen_param_t;

// 控制句柄
typedef io_key_listen_param_t *io_key_listen_t;

//------------------------------------全局变量------------------------------------
// 标签
static const char *TAG = "io_key_lis";

//------------------------------------声明------------------------------------
static void reset_state(io_key_listen_t listen);
static esp_err_t set_run_state(io_key_listen_t listen, bool start);
static esp_err_t run_ctrl(io_key_listen_t listen, bool start, bool wait_done);
static void call_user(io_key_listen_t listen, uint8_t event);
static void task_process(void *p_param);
static void wait_pressed_handle(io_key_listen_t listen);
static void pressed_handle(io_key_listen_t listen);
static void wait_release_handle(io_key_listen_t listen);
static void release_handle(io_key_listen_t listen);
static void click_done_handle(io_key_listen_t listen);

//------------------------------------函数------------------------------------
// 获取句柄
static inline io_key_listen_t listen_handle(io_key_t handle)
{
    return handle ? handle->listen : NULL;
}

// 默认配置
void io_key_listen_set_default_cfg(io_key_listen_cfg_t *cfg, io_key_get_press_idx_t get_press_idx, void *usr_data, uint8_t priority)
{
    cfg->get_press_idx = get_press_idx;
    cfg->usr_data = usr_data;
    cfg->priority = priority;
    cfg->long_press_ms = 1000 * 1.5;
    cfg->long_cb_once = true;
}

// 初始化
esp_err_t io_key_listen_init(io_key_t handle, io_key_listen_cfg_t *cfg)
{
    if (!cfg || !cfg->get_press_idx)
    {
        ESP_LOGE(TAG, "invalid arg");
        return ESP_ERR_INVALID_ARG;
    }

    // 创建
    io_key_listen_t listen = (io_key_listen_t)calloc(1, sizeof(io_key_listen_param_t));
    if (!listen)
    {
        ESP_LOGE(TAG, "malloc fail");
        return ESP_ERR_NO_MEM;
    }
    handle->listen = listen;

    // 事件组
    listen->eg = xEventGroupCreate();
    if (!listen->eg)
    {
        ESP_LOGE(TAG, "creat eg fail");
        io_key_listen_deinit(handle);
        return ESP_ERR_NO_MEM;
    }

    // 任务
    BaseType_t ret = xTaskCreate(
        task_process,   // 任务函数
        TAG,            // 任务名称
        TASK_STACK,     // 任务堆栈
        (void *)listen, // 任务参数
        cfg->priority,  // 任务优先级
        &(listen->task) // 任务句柄
    );
    if ((ret == pdFAIL) || !listen->task)
    {
        ESP_LOGE(TAG, "creat task fail");
        io_key_listen_deinit(handle);
        return ESP_ERR_NO_MEM;
    }

    // 成功
    listen->get_press_idx = cfg->get_press_idx;                      // 按键索引获取接口
    listen->usr_data = cfg->usr_data;                                // 接口回传的用户数据
    listen->hold_cnt = 0;                                            // 长按保持计数
    io_key_listen_set_long_press_ms(handle, cfg->long_press_ms);     // 达到此值即为长按
    io_key_listen_set_long_press_cb_once(handle, cfg->long_cb_once); // 长按只回调一次
    io_key_listen_set_combo_max(handle, COMBO_MAX);                  // 连击达到此值, 立即回调, 然后重新计数
    reset_state(listen);                                             // 状态重置
    set_run_state(listen, false);                                    // 事件组状态
    return ESP_OK;
}

// 注销
void io_key_listen_deinit(io_key_t handle)
{
    ESP_LOGI(TAG, "deinit");
    io_key_listen_t listen = listen_handle(handle);
    if (listen)
    {
        if (listen->task)
        {
            vTaskDelete(listen->task);
            listen->task = NULL;
        }
        if (listen->eg)
        {
            vEventGroupDelete(listen->eg);
            listen->eg = NULL;
        }
        free(listen);
        handle->listen = NULL; // 清空句柄, 防止悬空
    }
}

// 长按只回调一次
esp_err_t io_key_listen_set_long_press_cb_once(io_key_t handle, bool once)
{
    io_key_listen_t listen = listen_handle(handle);
    if (!listen)
        return ESP_ERR_INVALID_ARG;
    listen->long_cb_once = once;
    return ESP_OK;
}

// 长按检测时间 (ms)
esp_err_t io_key_listen_set_long_press_ms(io_key_t handle, uint32_t press_ms)
{
    io_key_listen_t listen = listen_handle(handle);
    if (!listen)
        return ESP_ERR_INVALID_ARG;
    listen->hold_cnt_min = (press_ms + (TASK_LOOP_MS - 1)) / TASK_LOOP_MS;
    return ESP_OK;
}

// 连击达到此值, 立即回调, 然后重新计数
esp_err_t io_key_listen_set_combo_max(io_key_t handle, uint8_t max)
{
    io_key_listen_t listen = listen_handle(handle);
    if (!listen)
        return ESP_ERR_INVALID_ARG;
    listen->combo_max = max;
    return ESP_OK;
}

// 状态重置
// listen: [in] 控制句柄
static void reset_state(io_key_listen_t listen)
{
    listen->idx = -1;                  // 触发索引
    listen->temp_idx = -1;             // 临时索引, 用于消抖
    listen->state = IO_KEY_WAIT_PRESS; // 状态
    listen->click_cnt = 0;             // 连按计数
    listen->wait_next_cnt = 0;         // 等待下一次计数 (超过限额, 连击失败)
}

// 标记运行状态
static esp_err_t set_run_state(io_key_listen_t listen, bool start)
{
    if (!listen)
        return ESP_ERR_INVALID_ARG;

    if (start)
    {
        xEventGroupSetBits(listen->eg, EG_BIT_RUNING);
        xEventGroupClearBits(listen->eg, EG_BIT_STOP);
    }
    else
    {
        xEventGroupClearBits(listen->eg, EG_BIT_RUNING);
        xEventGroupSetBits(listen->eg, EG_BIT_STOP);
    }
    return ESP_OK;
}

// 运行中
bool io_key_listen_is_running(io_key_t handle)
{
    io_key_listen_t listen = listen_handle(handle);
    if (!listen)
        return false;
    return (xEventGroupGetBits(listen->eg) & EG_BIT_RUNING) != 0;
}

// 启停
static esp_err_t run_ctrl(io_key_listen_t listen, bool start, bool wait_done)
{
    if (!listen)
        return ESP_ERR_INVALID_ARG;

    ESP_LOGI(TAG, "run %d", start);
    uint32_t bits = start ? EG_BIT_RUNING : EG_BIT_STOP;
    if ((xEventGroupGetBits(listen->eg) & bits) == 0)
    {
        // 通知
        xTaskNotify(listen->task, start ? NOTICE_START : NOTICE_STOP, eSetValueWithOverwrite);
        if (wait_done) // 等待
        {
            ESP_LOGI(TAG, "wait done");
            xEventGroupWaitBits(listen->eg, bits, pdFALSE, pdFALSE, portMAX_DELAY);
        }
    }
    return ESP_OK;
}

// 启动监听
esp_err_t io_key_listen_start(io_key_t handle)
{
    io_key_listen_t listen = listen_handle(handle);
    return run_ctrl(listen, true, false);
}

// 关闭监听
esp_err_t io_key_listen_stop(io_key_t handle, bool wait_done)
{
    io_key_listen_t listen = listen_handle(handle);
    return run_ctrl(listen, false, wait_done);
}

// 注册回调函数
esp_err_t io_key_listen_register(io_key_t handle, io_key_listen_event_e event, io_key_listen_cb_func_t func, void *udata)
{
    io_key_listen_t listen = listen_handle(handle);
    if (!listen)
        return ESP_ERR_INVALID_ARG;
    if (event >= IO_KEY_EVENT_TOTAL)
        return ESP_ERR_INVALID_ARG;
    ESP_LOGI(TAG, "reg %d", event);
    io_key_listen_cb_t *cb = &(listen->cb[event]);
    cb->func = func;
    cb->udata = udata;
    return ESP_OK;
}

// 事件回调
// listen: [in] 控制句柄
// event: [in] 触发的事件
static void call_user(io_key_listen_t listen, uint8_t event)
{
    ESP_LOGD(TAG, "e %d, k %d, c %u, h %u", event, listen->idx, listen->click_cnt, listen->hold_cnt);

    // 区分
    if (event == IO_KEY_CLICK_DONE)
    {
        switch (listen->click_cnt)
        {
        case 1:
            event = IO_KEY_SINGLE_CLICK;
            break;
        case 2:
            event = IO_KEY_DOUBLE_CLICK;
            break;
        default:
            event = IO_KEY_COMBO_CLICK;
            break;
        }
    }
    // 边界
    else if (event >= IO_KEY_EVENT_TOTAL)
    {
        return;
    }

    // 回调
    io_key_listen_cb_t *cb = &(listen->cb[event]);
    if (!cb->func)
        return;
    ESP_LOGI(TAG, "cb %d", event);
    io_key_lisent_edata_t edata = {
        .event = event,
        .idx = listen->idx,
        .click_cnt = listen->click_cnt,
        .hold_ms = listen->hold_cnt * TASK_LOOP_MS,
    };
    cb->func(&edata, cb->udata);
}

// 监听任务 (状态机轮询按键动作)
// p_param: [in] 任务传参 (io_key_listen_t)
static void task_process(void *p_param)
{
    // 参数
    io_key_listen_t listen = (io_key_listen_t)p_param;
    uint32_t notice = NOTICE_INVALID;
    uint32_t wait_ticks = portMAX_DELAY;

    // 执行
    while (1)
    {
        // 通知处理
        if (xTaskNotifyWait(0, ULONG_MAX, &notice, wait_ticks) == pdPASS)
        {
            if (notice != NOTICE_START)
            {
                set_run_state(listen, false);
                wait_ticks = portMAX_DELAY;
                continue;
            }
            // 启动
            reset_state(listen);
            set_run_state(listen, true);
            wait_ticks = pdMS_TO_TICKS(TASK_LOOP_MS);
        }

        // 状态机
        switch (listen->state)
        {
            // 等待按下
        case IO_KEY_WAIT_PRESS:
            wait_pressed_handle(listen);
            break;
            // 按键按下
        case IO_KEY_PRESS:
            pressed_handle(listen);
            break;
            // 等待释放
        case IO_KEY_WAIT_RELEASE:
            wait_release_handle(listen);
            break;
            // 按键释放
        case IO_KEY_RELEASE:
            release_handle(listen);
            break;
            // 单击/连击完成
        case IO_KEY_CLICK_DONE:
            click_done_handle(listen);
            break;
        default:
            ESP_LOGE(TAG, "listen state %u not cover", listen->state);
            break;
        }
    }
}

// 等待按下 处理
static void wait_pressed_handle(io_key_listen_t listen)
{
    // 按下
    int8_t idx = listen->get_press_idx(listen->usr_data);
    if (idx >= 0)
    {
        listen->state = IO_KEY_PRESS;
        listen->temp_idx = idx;
    }
    // 检测连击中断
    else if (listen->click_cnt != 0)
    {
        listen->wait_next_cnt += 1;
        if (listen->wait_next_cnt >= MULTI_CLICK_WAIT_NEXT_MAX)
        {
            listen->state = IO_KEY_CLICK_DONE;
        }
    }
}

// 按下 处理
static void pressed_handle(io_key_listen_t listen)
{
    // 检测
    int8_t idx = listen->get_press_idx(listen->usr_data);
    // 消抖处理
    // 按键变更 -> 重新检测
    // 此时 listen->idx 有可能无效, 检测上一次的值 listen->temp_idx 消抖
    if (idx != listen->temp_idx)
    {
        listen->state = IO_KEY_WAIT_PRESS;
        return;
    }
    // 按键变更, 连击中断, 认为之前的按键无效, 只响应最新按键
    if ((idx != listen->idx) && (listen->click_cnt != 0))
    {
        listen->click_cnt = 0;
    }
    // 更新
    listen->idx = idx;
    listen->wait_next_cnt = 0;
    listen->hold_cnt = 0;
    listen->state = IO_KEY_WAIT_RELEASE;
    // 回调
    call_user(listen, IO_KEY_PRESS);
}

// 等待释放 处理
static void wait_release_handle(io_key_listen_t listen)
{
    // 检测
    int8_t idx = listen->get_press_idx(listen->usr_data);
    // 已释放
    if (idx < 0)
    {
        listen->state = IO_KEY_RELEASE;
        return;
    }
    // 按键变更 -> 当前处理无效, 只响应最新按键
    else if (idx != listen->idx)
    {
        listen->state = IO_KEY_WAIT_PRESS;
        return;
    }
    // 保持计数
    listen->hold_cnt += 1;
    // 首次触发长按
    if (listen->hold_cnt == listen->hold_cnt_min)
    {
        call_user(listen, IO_KEY_LONG_PRESS);
    }
    // 需多次回调
    else if (!listen->long_cb_once)
    {
        listen->wait_next_cnt += 1;
        if (listen->wait_next_cnt >= LONG_PRESS_MULTI_CB_CNT)
        {
            listen->wait_next_cnt = 0;
            call_user(listen, IO_KEY_LONG_PRESS);
        }
    }
}

// 释放 处理
static void release_handle(io_key_listen_t listen)
{
    listen->wait_next_cnt = 0;
    // 回调
    call_user(listen, IO_KEY_RELEASE);
    // 短按计数 (已触发长按, 直接清零)
    listen->click_cnt = (listen->hold_cnt >= listen->hold_cnt_min) ? (0) : (listen->click_cnt + 1);
    // 等待按下
    listen->state = (listen->click_cnt == listen->combo_max) ? IO_KEY_CLICK_DONE : IO_KEY_WAIT_PRESS;
}

// 单击/连击完成 处理
static void click_done_handle(io_key_listen_t listen)
{
    // 回调
    call_user(listen, IO_KEY_CLICK_DONE);
    // 更新
    reset_state(listen);
}
