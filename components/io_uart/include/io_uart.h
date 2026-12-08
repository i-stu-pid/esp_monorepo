/** @file io_uart.h @brief UART 配置、接收回调、发送和资源释放接口。 */
#ifndef _IO_UART_H_
#define _IO_UART_H_

//------------------------------------说明------------------------------------
// esp32 uart 驱动 (可独立导入组件)
// 通过事件队列接收数据, 支持 包间隔超时 / 接收中断 (break) 判定完整数据包
//
// 使用方法:
//   1. io_uart_cfg_t cfg = IO_UART_CFG_DEFAULT();  // 默认配置
//   2. 覆盖必要字段 (波特率/引脚/回调)
//   3. io_uart_handle_t handle = io_uart_init(&cfg); // 安装驱动 + 创建接收任务
//   4. io_uart_send(handle, "hello", 5, true);        // 发送
//
// 注意事项:
// - 用户回调统一在接收任务 (栈大小 recv.stack_size) 中执行, 避免栈溢出
// - 完整数据包判定: (1) 包间隔超过 recv.wait_ms; (2) 检测到接收中断信号 (break)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_log.h"
#include "driver/uart.h"

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_UART_EVENT_QUEUE_SIZE = 20,     // 事件队列大小
    IO_UART_INTR_ENABLE = 0,           // 中断使能
    IO_UART_LOG_LEVEL = ESP_LOG_INFO,  // 日志等级
    IO_UART_WAIT_DATA_DEFAULT_MS = 50, // 相邻数据包最大间隔时间 (ms)
} io_uart_settings_e;

// 回调事件
typedef enum
{
    IO_UART_CB_RX_BUFF_FULL, // 接收缓存已满
    IO_UART_CB_RX_TIMEOUT,   // 超时 (完成)
    IO_UART_CB_RX_BREAK,     // 检测到接收中断信号
    IO_UART_CB_TOTAL,
} io_uart_cb_event_e;

//------------------------------------结构体------------------------------------
// 回调数据
typedef struct
{
    uint8_t *p_buff;  // 缓存地址
    uint16_t len;     // 有效长度
    uint8_t event;    // 事件 (io_uart_cb_event_e)
    uint8_t reserved; // 保留
} io_uart_cb_t;

// 回调函数
// handle: [in] 串口控制句柄
// p_cb: [in] 回调参数
// usr_data: [in] 用户参数
typedef void (*io_uart_cb_func_t)(void *handle, const io_uart_cb_t *p_cb, void *usr_data);

// 用户配置
typedef struct
{
    struct // 底层
    {
        int baud_rate;         // 波特率
        uint8_t port;          // 串口号 (uart_port_t)
        int tx_pin;            // tx 引脚 (=UART_PIN_NO_CHANGE, 使用默认引脚)
        int rx_pin;            // rx 引脚 (=UART_PIN_NO_CHANGE, 使用默认引脚)
        uint16_t tx_buff_size; // 发送缓存区大小
        uint16_t rx_buff_size; // 接收缓存区大小
    } hal;
    struct // 接收
    {
        uint16_t stack_size; // 任务堆栈
        uint8_t priority;    // 任务优先级
        uint8_t wait_ms;     // 第2包等待时间 (ms) (超过则判断接收完毕)
    } recv;
    struct
    {
        io_uart_cb_func_t func; // 回调函数
        void *usr_data;         // 回调参数
    } cb;
} io_uart_cfg_t;

// 控制句柄 (不透明, 内部结构体在 .c)
typedef struct io_uart_param_t *io_uart_handle_t;

//------------------------------------宏定义------------------------------------
// 默认配置 (用户只需覆盖必要字段, 如波特率/引脚/回调)
#define IO_UART_CFG_DEFAULT()                                       \
    {                                                               \
        .hal = {                                                    \
            .baud_rate = 115200,                                    \
            .port = UART_NUM_1,                                     \
            .tx_pin = UART_PIN_NO_CHANGE,                           \
            .rx_pin = UART_PIN_NO_CHANGE,                           \
            .tx_buff_size = 1024,                                   \
            .rx_buff_size = 1024,                                   \
        },                                                          \
        .recv = {                                                   \
            .stack_size = 4096,                                     \
            .priority = 5,                                          \
            .wait_ms = IO_UART_WAIT_DATA_DEFAULT_MS,                \
        },                                                          \
        .cb = { .func = NULL, .usr_data = NULL },                   \
    }

//------------------------------------函数------------------------------------
// 初始化 (安装驱动 + 创建接收任务)
// p_cfg: [in] 用户配置 (波特率/引脚/缓存/回调/任务参数)
// return: 控制句柄 (io_uart_handle_t); =NULL, 失败
extern io_uart_handle_t io_uart_init(const io_uart_cfg_t *p_cfg);

// 反初始化 (删除任务 + 卸载驱动 + 释放资源)
// handle: [in] 控制句柄
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t io_uart_deinit(io_uart_handle_t handle);

// 发送
// handle: [in] 控制句柄
// src: [in] 数据buffer
// size: [in] 数据量
// wait_done: [in] =true, 等待发送完成; =false, 仅压入缓存
// return: =ESP_OK, 执行成功; 其他, 失败
extern esp_err_t io_uart_send(io_uart_handle_t handle, const void *src, size_t size, bool wait_done);

#endif //_IO_UART_H_
