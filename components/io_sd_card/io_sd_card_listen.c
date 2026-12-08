/** @file io_sd_card_listen.c @brief 实现卡插拔/冲突监听与自动挂载状态机。 */
//------------------------------------说明------------------------------------
// sd卡监听 (双卡槽分时复用)
// 创建后台任务持续检测 sd 卡插拔状态, 并自动执行挂载/卸载/切换。
//
// 状态机:
// - 插拔/冲突事件 (INSERT / REMOVE / MULTI_CARD / SINGLE_RECOVER) 基于物理状态
//   边沿触发, 与挂载状态解耦; 因此 MSC (U盘) 模式下也能感知卡的插拔。
// - 挂载/卸载仅当持有者为 IO_SD_CARD_OWNER_APP (内部 FATFS) 时由本任务驱动;
//   MSC 模式下本任务不碰卡, 由 MSC 模块自行管理。
// - 检测到 2 张卡同时插入: 进入冲突态, 卸载当前卡并暂停挂载, 直到仅剩 1 张卡。

//------------------------------------引用------------------------------------
#include "io_sd_card_listen.h"
#include "io_sd_card.h"
#include "io_sd_card_priv.h"

//------------------------------------宏定义------------------------------------
#define TASK_STACK_SIZE (1024 * 4) // 任务栈大小 (字节)

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    CHECK_WAIT_MS = 200,             // 状态检查间隔 (ms)
    RETRY_WAIT_MS = SECOND_TO_MS(1), // 重试间隔 (ms)
    HOLD_CNT_MIN = 5,                // 达到此值才认为状态稳定
    RETRY_CNT_MAX = 10,              // 重试次数 (超过后需重新拔插)
} private_cfg_e;

// 通知
typedef enum
{
    NOTICE_INVALID,
    NOTICE_START,
    NOTICE_STOP,
} private_notice_e;

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "sd_card_listen";

// 监听单例 (内部持有)
static struct
{
    TaskHandle_t task;                               // 任务句柄
    sd_card_listen_cb_cfg_t cb[SD_CARD_EVENT_TOTAL]; // 回调
} s_listen = {0};

//------------------------------------声明------------------------------------
static void task_process(void *p_param);
static void call_user(io_sd_card_event_e event);

//------------------------------------函数------------------------------------
// 创建并启动 sd 卡监听任务
esp_err_t io_sd_card_listen_start(void)
{
    // 通知
    if (s_listen.task)
    {
        return rtos_notice(s_listen.task, false, NOTICE_START);
    }
    // 创建
    const io_sd_card_cfg_t *cfg = io_sd_card_get_cfg();
    uint8_t prio = cfg ? cfg->listen.priority : 3;

    BaseType_t ret = xTaskCreatePinnedToCore(
        task_process,    // 执行函数
        TAG,             // 名称
        TASK_STACK_SIZE, // 堆栈 (字节)
        NULL,            // 参数 (使用内部单例)
        prio,            // 优先级
        &(s_listen.task), // 控制句柄
        tskNO_AFFINITY        // 指定任务运行核心
    );
    ESP_ERROR_CHECK((ret == pdFAIL) ? ESP_FAIL : ESP_OK);
    ESP_ERROR_CHECK(!s_listen.task ? ESP_FAIL : ESP_OK);
    return ESP_OK;
}

// 停止监听任务
esp_err_t io_sd_card_listen_stop(void)
{
    if (!s_listen.task)
        return ESP_OK;
    return rtos_notice(s_listen.task, false, NOTICE_STOP);
}

// 检测任务执行函数 (检测插拔状态 -> 状态机 -> 挂载/卸载)
// p_param: [in] 任务参数 (未使用)
static void task_process(void *p_param)
{
    bool prev_multi = false;    // 上一轮多卡冲突
    bool prev_inserted = false; // 上一轮有卡
    uint8_t hold_cnt = 0;       // 保持计数
    uint8_t retry_cnt = 0;      // 重试次数
    uint32_t notice = NOTICE_INVALID;
    int wait_ms = CHECK_WAIT_MS;

    while (1)
    {
        bool multi = io_sd_card_is_multi_card();
        bool inserted = io_sd_card_is_inserted();
        bool mounted = io_sd_card_is_mounted();
        io_sd_card_owner_e owner = io_sd_card_get_owner();

        // ---- 插拔 / 冲突事件 (基于物理状态边沿, 与挂载状态解耦) ----
        if (multi && !prev_multi)
        {
            call_user(SD_CARD_EVENT_MULTI_CARD);
        }
        if (!multi && prev_multi)
        {
            call_user(SD_CARD_EVENT_SINGLE_RECOVER);
        }
        if (inserted && !prev_inserted)
        {
            call_user(SD_CARD_EVENT_INSERT);
        }
        if (!inserted && prev_inserted)
        {
            call_user(SD_CARD_EVENT_REMOVE);
        }
        prev_multi = multi;
        prev_inserted = inserted;

        // ---- 挂载 / 卸载 (仅内部 APP 模式由本任务驱动) ----
        if (owner == IO_SD_CARD_OWNER_APP)
        {
            bool want_mount = inserted && !multi;

            if (want_mount && !mounted)
            {
                // 有卡未挂载 -> 等待稳定后挂载
                if (hold_cnt < HOLD_CNT_MIN)
                {
                    hold_cnt += 1;
                }
                else if (retry_cnt < RETRY_CNT_MAX)
                {
                    ESP_LOGI(TAG, "try mount %d", retry_cnt);
                    if (io_sd_card_mount() == ESP_OK)
                    {
                        call_user(SD_CARD_EVENT_MOUNT);
                        hold_cnt = 0;
                        retry_cnt = 0;
                    }
                    else
                    {
                        retry_cnt += 1;
                        wait_ms = RETRY_WAIT_MS;
                        if (retry_cnt >= RETRY_CNT_MAX)
                        {
                            call_user(SD_CARD_EVENT_MOUNT_FAIL);
                        }
                    }
                }
            }
            else if (!want_mount && mounted)
            {
                // 无卡(或多卡冲突)但仍挂载 -> 等待稳定后卸载
                if (hold_cnt < HOLD_CNT_MIN)
                {
                    hold_cnt += 1;
                }
                else if (retry_cnt < RETRY_CNT_MAX)
                {
                    ESP_LOGW(TAG, "try unmount %d", retry_cnt);
                    if (io_sd_card_unmount() == ESP_OK)
                    {
                        call_user(SD_CARD_EVENT_UNMOUNT);
                        hold_cnt = 0;
                        retry_cnt = 0;
                    }
                    else
                    {
                        retry_cnt += 1;
                        wait_ms = RETRY_WAIT_MS;
                        if (retry_cnt >= RETRY_CNT_MAX)
                        {
                            call_user(SD_CARD_EVENT_UNMOUNT_FAIL);
                        }
                    }
                }
            }
            else
            {
                // 状态一致 (已挂载 / 无卡未挂载), 复位计数
                hold_cnt = 0;
                retry_cnt = 0;
                wait_ms = CHECK_WAIT_MS;
            }
        }
        else
        {
            // MSC / NONE 模式: 本任务不驱动挂载/卸载
            hold_cnt = 0;
            retry_cnt = 0;
        }

        // 等待下一个检测周期
        if (rtos_wait_notice_pass(&notice, wait_ms))
        {
            if (notice == NOTICE_STOP)
            {
                while (notice != NOTICE_START)
                {
                    rtos_wait_notice_pass(&notice, -1);
                }
            }
            // 重置边沿与计数, 避免恢复后误触发事件
            prev_multi = io_sd_card_is_multi_card();
            prev_inserted = io_sd_card_is_inserted();
            hold_cnt = 0;
            retry_cnt = 0;
            wait_ms = CHECK_WAIT_MS;
        }
    }
}

// 注册事件回调
esp_err_t io_sd_card_listen_register(io_sd_card_event_e event, io_sd_card_event_cb_t cb, void *usr_data)
{
    if (event >= SD_CARD_EVENT_TOTAL)
        return ESP_ERR_INVALID_ARG;
    s_listen.cb[event].func = cb;
    s_listen.cb[event].usr_data = usr_data;
    return ESP_OK;
}

// 回调
static void call_user(io_sd_card_event_e event)
{
    ESP_LOGI(TAG, "event %d", event);
    sd_card_listen_cb_cfg_t *cb = &(s_listen.cb[event]);
    if (cb->func)
        cb->func(event, cb->usr_data);
}
