//------------------------------------说明------------------------------------
// 通用的按键监听驱动程序 (不支持多个按键同时按下)
// 在外部实现 io_key_get_press_t() 函数, 用于获取按下的按键, 以适配不同类型的按键 (gpio/adc/touch)
//
// 初始化完成后, 按键监听方法:
//   1. 调用 io_key_listen_register() 注册事件回调
//   2. 调用 io_key_listen_start() 开始监听
//
// 注意事项:
// - 监听任务轮询周期为 IO_KEY_LISTEN_TICK_MS (20ms)
//

//------------------------------------引用------------------------------------
#include "io_key.h"
#include "io_key_priv.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
typedef enum
{
    EG_BIT_RUNING = BIT(0), // 运行
    EG_BIT_STOP = BIT(1),   // 停止
} private_event_bits_e;

//------------------------------------全局变量------------------------------------
static const char *TAG = "io_key_lis";

//------------------------------------声明------------------------------------
// 获取控制句柄
#define get_global_handle(handle) ((io_key_handle_t)(handle))
#define get_base_handle(handle) (get_global_handle(handle)->p_listen)
// 静态
static void listen_task(void *p_param);
static void call_user(io_key_handle_t handle, io_key_lis_private_state_e event);
static void notice_handler(io_key_handle_t handle);
static void reset_state(io_key_handle_t handle);
static void click_done_handle(io_key_handle_t handle);
static void wait_pressed_handle(io_key_handle_t handle);
static void pressed_handle(io_key_handle_t handle);
static void wait_release_handle(io_key_handle_t handle);
static void release_handle(io_key_handle_t handle);

//------------------------------------函数------------------------------------
// 安装
esp_err_t io_key_listen_install(io_key_lis_cfg_t *p_cfg, void *handle)
{
    ESP_LOGI(TAG, "install");
    io_key_handle_t global = get_global_handle(handle);

    // 句柄
    if (global->p_listen)
    {
        ESP_LOGE(TAG, "already install");
        return ESP_OK;
    }
    global->p_listen = calloc(1, sizeof(io_key_listen_param_t)); // 必须清0
    if (!global->p_listen)
    {
        ESP_LOGE(TAG, "malloc listen param fail");
        return ESP_FAIL;
    }
    io_key_listen_t p_listen = global->p_listen;

    // 配置
    p_listen->priority = p_cfg->priority;   // 优先级
    p_listen->get_press = p_cfg->get_press; // 获取按下的按键

    // 默认
    p_listen->click_cnt_max = IO_KEY_MULTI_CLICK_MAX; // 连击记录的最大值 (uint8_t)
    p_listen->long_cb_once_en = true;              // 只触发一次长按回调

    // 状态
    p_listen->key = IO_KEY_INVALID;      // 按键
    p_listen->state = IO_KEY_WAIT_PRESS; // 状态

    // 事件组
    p_listen->eg = xEventGroupCreate();
    return ESP_OK;
}

// 启动监听
void io_key_listen_start(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    ESP_ERROR_CHECK(p_listen ? ESP_OK : ESP_FAIL);

    // 重置参数
    reset_state(handle);

    // 重启
    if (p_listen->task)
    {
        rtos_notice(p_listen->task, false, IO_KEY_LISTEN_NOTICE_START);
        return;
    }

    // 创建
    BaseType_t ret = xTaskCreatePinnedToCore(
        listen_task,           // 任务函数
        TAG,                   // 任务名称
        IO_KEY_LISTEN_TASK_STACK, // 任务堆栈
        (void *)handle,        // 任务参数
        p_listen->priority,    // 任务优先级
        &(p_listen->task),     // 任务句柄
        tskNO_AFFINITY              // 指定任务运行核心 (0 或 1 或 tskNO_AFFINITY), 通常 WiFi / bt 相关放 core 0
    );
    ESP_ERROR_CHECK((ret == pdFAIL) ? ESP_FAIL : ESP_OK);
}

// 关闭监听
void io_key_listen_stop(io_key_handle_t handle, bool wait_done)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    if (rtos_is_all_event_set(p_listen->eg, EG_BIT_RUNING))
    {
        rtos_notice(p_listen->task, false, IO_KEY_LISTEN_NOTICE_STOP);
        // 等待
        if (wait_done)
        {
            rtos_wait_all_event_pass(p_listen->eg, EG_BIT_STOP, -1);
            rtos_set_event(p_listen->eg, EG_BIT_STOP, false);
        }
    }
}

// 注册回调函数
void io_key_listen_register(io_key_handle_t handle, uint8_t event_bitmap, io_key_listen_cb_t cb, void *udata)
{
    // 句柄
    io_key_listen_t p_listen = get_base_handle(handle);
    io_key_listen_cb_cfg_t *p_cb = &(p_listen->cb);
    // 检查
    ESP_ERROR_CHECK(handle ? ESP_OK : ESP_FAIL);
    // 停止
    bool run_en = rtos_is_all_event_set(p_listen->eg, EG_BIT_RUNING);
    if (run_en)
    {
        io_key_listen_stop(handle, true);
    }
    // 配置
    ESP_LOGI(TAG, "%s event_bitmap %x", cb ? "reg" : "unreg", event_bitmap);
    p_listen->event_bitmap = event_bitmap;
    p_cb->func = cb;
    p_cb->udata = udata;
    // 启动
    if (run_en)
    {
        io_key_listen_start(handle);
    }
}

// 运行时更新回调 (非阻塞)
// 与 io_key_listen_register() 的区别: 不停止/重启监听任务, 因此可以在按键回调内部调用
// (例: 屏幕加载后注册该屏幕的专属按键处理, 原来走 register 会等待监听任务停止 -> 自己等自己死锁)
void io_key_listen_set_cb(void *handle, uint8_t event_bitmap, io_key_listen_cb_t cb, void *udata)
{
    if (!handle)
    {
        return;
    }
    io_key_listen_t p_listen = get_base_handle((io_key_handle_t)handle);
    if (!p_listen)
    {
        return;
    }

    ESP_LOGI(TAG, "%s event_bitmap %x", cb ? "set" : "unset", event_bitmap);
    p_listen->event_bitmap = event_bitmap;
    p_listen->cb.func = cb;
    p_listen->cb.udata = udata;
}

// 长按回调次数
void io_key_set_long_press_cb_times(io_key_handle_t handle, bool only_one){
    io_key_listen_t p_listen = get_base_handle(handle);
    // 停止
    bool run_en = rtos_is_all_event_set(p_listen->eg, EG_BIT_RUNING);
    if (run_en)
    {
        io_key_listen_stop(handle, true);
    }
    // 配置
    p_listen->long_cb_once_en = only_one;
    // 启动
    if (run_en)
    {
        io_key_listen_start(handle);
    }
}

// 最大连按计数
void io_key_set_click_cnt_max(io_key_handle_t handle, uint8_t click_cnt_max)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    // 停止
    bool run_en = rtos_is_all_event_set(p_listen->eg, EG_BIT_RUNING);
    if (run_en)
    {
        io_key_listen_stop(handle, true);
    }
    // 配置
    p_listen->click_cnt_max = click_cnt_max;
    // 启动
    if (run_en)
    {
        io_key_listen_start(handle);
    }
}

// 监听任务 (状态机轮询按键动作)
// p_param: [in] 任务传参 (io_key_handle_t)
static void listen_task(void *p_param)
{
    // 参数
    io_key_handle_t handle = (io_key_handle_t)p_param;
    io_key_listen_t p_listen = get_base_handle(handle);

    // 执行
    while (1)
    {
        // 通知处理
        notice_handler(handle);

        // 状态机
        switch (p_listen->state)
        {
            // 单击/连击完成
        case IO_KEY_CLICK:
            click_done_handle(handle);
            break;
            // 等待按下
        case IO_KEY_WAIT_PRESS:
            wait_pressed_handle(handle);
            break;
            // 按键按下
        case IO_KEY_PRESS:
            pressed_handle(handle);
            break;
            // 等待释放
        case IO_KEY_WAIT_RELEASE:
            wait_release_handle(handle);
            break;
            // 按键释放
        case IO_KEY_RELEASE:
            release_handle(handle);
            break;
        default:
            ESP_LOGE(TAG, "listen state %u not cover", p_listen->state);
            break;
        }

        // 切片
        xSemaphoreGive(handle->mutex); // 释放互斥锁
        DELAY_MS(IO_KEY_LISTEN_TICK_MS);
    }
}

// 事件回调 (记录日志, 并按注册位图调用用户回调)
// handle: [in] 控制句柄
// event: [in] 触发的事件
static void call_user(io_key_handle_t handle, io_key_lis_private_state_e event)
{
    io_key_listen_t p_listen = get_base_handle(handle);

    // 提示信息
    switch (event)
    {
        // 按下
    case IO_KEY_PRESS:
        ESP_LOGD(TAG, "io_key_%u press", p_listen->key);
        break;
        // 单击/连击
    case IO_KEY_CLICK:
        if (p_listen->click_cnt == 1)
            event = IO_KEY_SINGLE_CLICK; // 单击
        else if (p_listen->click_cnt == 2)
            event = IO_KEY_DOUBLE_CLICK; // 双击
        else
            event = IO_KEY_COMBO_CLICK; // 连击
        ESP_LOGI(TAG, "io_key_%u click %u event %d", p_listen->key, p_listen->click_cnt, event);
        break;
        // 长按
    case IO_KEY_LONG_PRESS:
        ESP_LOGI(TAG, "io_key_%u long press %ld", p_listen->key, p_listen->keep_tick_cnt);
        break;
        // 释放
    case IO_KEY_RELEASE:
        ESP_LOGD(TAG, "io_key_%u release", p_listen->key);
        break;
    default:
        ESP_LOGE(TAG, "listen event %u not cover", event);
        break;
    }

    // 回调
    event = BIT(event);
    if (is_set_bit(p_listen->event_bitmap, event))
    {
        io_key_listen_cb_cfg_t *p_cb = &(p_listen->cb);
        if (p_cb->func)
        {
            ESP_LOGI(TAG, "cb en");
            io_key_lis_edata_t args = {
                .handle = handle,
                .key = p_listen->key,
                .event = event,
                .click_cnt = p_listen->click_cnt,
                .keep_tick_cnt = p_listen->keep_tick_cnt,
            };
            p_cb->func(&args, p_cb->udata);
        }
    }
}

// 通知处理
// handle: [in] 控制句柄
static void notice_handler(io_key_handle_t handle)
{
    uint32_t notice = 0;
    int wait_ms = 0;
    uint8_t need_reset_state = false;
    io_key_listen_t p_listen = get_base_handle(handle);

    for (BaseType_t get_mutex = pdFAIL; get_mutex != pdPASS;)
    {
        // 获取互斥锁
        get_mutex = xSemaphoreTake(handle->mutex, 0);
        if (get_mutex != pdPASS)
        {
            // 暂停
            ESP_LOGW(TAG, "listen take mutex fail, waitting ...");
            rtos_set_event(p_listen->eg, EG_BIT_RUNING, false);
            rtos_set_event(p_listen->eg, EG_BIT_STOP, true);
            xSemaphoreTake(handle->mutex, portMAX_DELAY);
            // 恢复
            get_mutex = pdPASS;
            need_reset_state = true;
        }

        // 等待通知
        while (rtos_wait_notice_pass(&notice, wait_ms))
        {
            ESP_LOGI(TAG, "listen recv notice: %lu", notice);
            // 停止
            if (notice == IO_KEY_LISTEN_NOTICE_STOP)
            {
                // 暂停
                rtos_set_event(p_listen->eg, EG_BIT_RUNING, false);
                rtos_set_event(p_listen->eg, EG_BIT_STOP, true);
                // 释放互斥锁
                if (get_mutex == pdPASS)
                {
                    xSemaphoreGive(handle->mutex);
                    get_mutex = pdFAIL;
                }
                // 等待启动通知
                wait_ms = -1;
                need_reset_state = true;
            }
            // 开始
            else
            {
                wait_ms = 0;
                break;
            }
        }
    }
    // 有过等待, 放弃本次动作, 重置
    if (need_reset_state)
    {
        reset_state(handle);
    }
    // 标记
    if (!rtos_is_all_event_set(p_listen->eg, EG_BIT_RUNING))
    {
        rtos_set_event(p_listen->eg, EG_BIT_RUNING, true);
        rtos_set_event(p_listen->eg, EG_BIT_STOP, false);
    }
}

// 重置动作
// handle: [in] 控制句柄
static void reset_state(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    p_listen->key = IO_KEY_INVALID;      // 按键
    p_listen->state = IO_KEY_WAIT_PRESS; // 状态
    p_listen->click_cnt = 0;          // 连按计数
    p_listen->wait_tick_cnt = 0;      // 等待计数
}

// 单击/连击完成 处理
// handle: [in] 控制句柄
static void click_done_handle(io_key_handle_t handle)
{
    // 回调
    call_user(handle, IO_KEY_CLICK);
    // 更新
    reset_state(handle);
}

// 等待按下 处理
// handle: [in] 控制句柄
static void wait_pressed_handle(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    // 检测
    uint8_t key = p_listen->get_press((void *)handle);
    // 按下
    if (key != IO_KEY_INVALID)
    {
        p_listen->state = IO_KEY_PRESS;
        p_listen->temp_key = key;
    }
    // 检测连击中断
    else if (p_listen->click_cnt != 0)
    {
        p_listen->wait_tick_cnt += 1;
        if (p_listen->wait_tick_cnt >= IO_KEY_MULTI_CLICK_WAIT_TICK_MAX)
        {
            p_listen->state = IO_KEY_CLICK;
        }
    }
}

// 按下 处理
// handle: [in] 控制句柄
static void pressed_handle(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    // 检测
    uint8_t key = p_listen->get_press((void *)handle);
    // 消抖处理
    // 按键变更 -> 重新检测
    // 此时 p_listen->key 有可能无效, 检测上一次的值 p_listen->temp_key 消抖
    if (key != p_listen->temp_key)
    {
        p_listen->state = IO_KEY_WAIT_PRESS;
        return;
    }
    // 按键变更, 连击中断, 认为之前的按键无效, 只响应最新按键
    if ((key != p_listen->key) && (p_listen->click_cnt != 0))
    {
        p_listen->click_cnt = 0;
    }
    // 更新
    p_listen->key = key;
    p_listen->wait_tick_cnt = 0;
    p_listen->keep_tick_cnt = 0;
    p_listen->state = IO_KEY_WAIT_RELEASE;
    // 回调
    call_user(handle, IO_KEY_PRESS);
}

// 等待释放 处理
// handle: [in] 控制句柄
static void wait_release_handle(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    // 检测
    uint8_t key = p_listen->get_press((void *)handle);
    // 已释放
    if (key == IO_KEY_INVALID)
    {
        p_listen->state = IO_KEY_RELEASE;
        return;
    }
    // 按键变更 -> 当前处理无效, 只响应最新按键
    else if (key != p_listen->key)
    {
        p_listen->state = IO_KEY_WAIT_PRESS;
        return;
    }
    // 记录
    p_listen->keep_tick_cnt += 1;
    // 触发长按 -> 回调
    if (p_listen->keep_tick_cnt == IO_KEY_LONG_KEEP_TICK_MAX)
    {
        call_user(handle, IO_KEY_LONG_PRESS);
    }
    // 长按连续回调 (降低频次)
    else if ((p_listen->long_cb_once_en == false) && ((p_listen->keep_tick_cnt % 2) == 0))
    {
        call_user(handle, IO_KEY_LONG_PRESS);
    }
}

// 释放 处理
// handle: [in] 控制句柄
static void release_handle(io_key_handle_t handle)
{
    io_key_listen_t p_listen = get_base_handle(handle);
    // 回调
    call_user(handle, IO_KEY_RELEASE);
    // 短按计数
    p_listen->click_cnt = (p_listen->keep_tick_cnt >= IO_KEY_LONG_KEEP_TICK_MAX) ? (0) : (p_listen->click_cnt + 1);
    // 等待按下
    p_listen->state = (p_listen->click_cnt == p_listen->click_cnt_max) ? IO_KEY_CLICK : IO_KEY_WAIT_PRESS;
}
