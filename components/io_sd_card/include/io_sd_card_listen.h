/** @file io_sd_card_listen.h @brief SD 卡插拔状态监听、事件回调及任务控制接口。 */
#ifndef _SD_CARD_LISTEN_H_
#define _SD_CARD_LISTEN_H_

//------------------------------------说明------------------------------------
// sd卡监听 (双卡槽分时复用)
// 创建后台任务持续检测 sd 卡插拔状态, 并自动执行挂载/卸载/切换。
//
// 状态机:
//   - 无卡 (NO_CARD)       : 等待插入
//   - 单卡 (SINGLE)        : 保持挂载
//   - 多卡冲突 (CONFLICT)  : 检测到 2 张卡同时插入, 立即卸载当前卡并暂停一切操作,
//                            直到只剩 1 张卡才恢复挂载
//
// 使用方法:
//   1. io_sd_card_init 后调用 io_sd_card_listen_start() 启动监听任务。
//   2. 任务按固定周期检测卡插入状态与挂载状态, 自动挂载/卸载, 失败会重试。
//
// 注意事项:
// - 任务优先级通过 listen.priority 配置, 运行核心不绑定 (tskNO_AFFINITY)。

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 事件
typedef enum
{
    SD_CARD_EVENT_INSERT = 0,   // 插入 (某槽出现卡)
    SD_CARD_EVENT_REMOVE,       // 移除 (某槽拔出卡)
    SD_CARD_EVENT_MOUNT,        // 挂载成功
    SD_CARD_EVENT_UNMOUNT,      // 解挂成功
    SD_CARD_EVENT_MOUNT_FAIL,   // 挂载失败
    SD_CARD_EVENT_UNMOUNT_FAIL, // 解挂失败
    SD_CARD_EVENT_MULTI_CARD,   // 多卡冲突 (2 张同时插入, 已暂停)
    SD_CARD_EVENT_SINGLE_RECOVER, // 冲突解除回到单卡
    SD_CARD_EVENT_TOTAL,
} io_sd_card_event_e;

//------------------------------------结构体------------------------------------
// 配置
typedef struct
{
    uint8_t priority; // 任务优先级
} io_sd_card_listen_cfg_t;

// 回调
// event: [in] 事件
// usr_data: [in] 用户数据
typedef void (*io_sd_card_event_cb_t)(io_sd_card_event_e event, void *usr_data);

// 回调注册项
typedef struct
{
    io_sd_card_event_cb_t func;
    void *usr_data;
} sd_card_listen_cb_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 创建并启动 sd 卡监听任务
// return: 执行结果
extern esp_err_t io_sd_card_listen_start(void);

// 停止监听任务
// return: 执行结果
extern esp_err_t io_sd_card_listen_stop(void);

// 注册事件回调
// event: [in] 事件
// cb: [in] 回调函数
// usr_data: [in] 用户数据
extern esp_err_t io_sd_card_listen_register(io_sd_card_event_e event, io_sd_card_event_cb_t cb, void *usr_data);

// 取消注册
// event: [in] 事件
#define io_sd_card_listen_unregister(event) io_sd_card_listen_register(event, NULL, NULL)

#endif //_SD_CARD_LISTEN_H_
