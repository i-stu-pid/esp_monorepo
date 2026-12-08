/** @file io_uart.c @brief 实现 UART 初始化、接收任务、事件分帧和数据发送。 */
//------------------------------------说明------------------------------------
// esp32 uart 驱动 (可独立导入组件)
// 判定已接收到完整数据包的条件:
// 1. 指定时间内, 未收到第二包数据 (由接收任务通过事件队列超时实现, 不依赖软件定时器)
// 2. 检测到接收中断信号 (发送端将数据线(Tx)强制拉低, 并保持了一段时间)
//
// 注意: 用户回调统一在接收任务中执行, 避免在定时器守护任务(栈较小)中执行导致栈溢出

//------------------------------------引用------------------------------------
#include "io_uart.h"

#include <stdlib.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_uart";

//------------------------------------结构体------------------------------------
// 运行参数 (不透明句柄)
struct io_uart_param_t
{
    char tag[12];               // 组件标记
    QueueHandle_t event_queue;  // 事件队列
    TaskHandle_t event_task;    // 任务句柄
    struct
    {
        uart_port_t port; // 串口号
        uint16_t tx_size; // 发送缓存区大小
        uint16_t rx_size; // 接收缓存区大小
    } hal;
    struct
    {
        uint8_t wait_ms;     // 第2包等待时间
        uint8_t reserved[3];
        uint8_t *p_buff;     // 接收缓存
        uint16_t pos;        // 接收到的位置
        uint16_t max_size;   // 缓存大小
    } rx;
    struct
    {
        io_uart_cb_func_t func; // 回调函数
        void *usr_data;         // 回调参数
    } cb;
};

//------------------------------------函数------------------------------------
// 回调处理
// handle: [in] 控制句柄
// event: [in] 回调事件
static void call_user(io_uart_handle_t handle, io_uart_cb_event_e event)
{
    // 日志
    esp_log_level_t level = (event == IO_UART_CB_RX_TIMEOUT) ? ESP_LOG_VERBOSE : ESP_LOG_WARN;
    ESP_LOG_LEVEL(level, handle->tag, "event %u, len %u", event, handle->rx.pos);
    // 检测
    if (handle->rx.pos == 0)
    {
        return;
    }
    // 追加停止符
    if (handle->rx.pos != handle->rx.max_size)
    {
        handle->rx.p_buff[handle->rx.pos] = '\0';
    }
    // 回调
    io_uart_cb_t cb = {
        .p_buff = handle->rx.p_buff, // 缓存地址
        .len = handle->rx.pos,       // 有效长度
        .event = event,              // 事件
    };
    handle->cb.func(handle, (const io_uart_cb_t *)&cb, handle->cb.usr_data);
    // 重置
    handle->rx.pos = 0;
}

// 接收处理 (读取驱动缓存数据到应用缓存)
// handle: [in] 控制句柄
// return: =true, 执行成功
static bool recv_handler(io_uart_handle_t handle)
{
    // 缓存数据量
    size_t cache_size;
    uart_get_buffered_data_len(handle->hal.port, &cache_size);
    if (cache_size <= 0)
    {
        ESP_LOGE(handle->tag, "recv triggered, but cache_size = %d", (int)cache_size);
        return false;
    }
    // 提取数据
    int remain_size = handle->rx.max_size - handle->rx.pos; // 剩余空间
    int read_len = (cache_size < (size_t)remain_size) ? (int)cache_size : remain_size;
    read_len = uart_read_bytes(handle->hal.port, (handle->rx.p_buff + handle->rx.pos), read_len, portMAX_DELAY);
    if (read_len <= 0)
    {
        ESP_LOGE(handle->tag, "uart_read_bytes = %d", read_len);
        return false;
    }
    // 偏移
    handle->rx.pos += read_len;
    if (handle->rx.pos >= handle->rx.max_size) // 已满 回调
    {
        call_user(handle, IO_UART_CB_RX_BUFF_FULL);
    }
    return true;
}

// 事件异常处理
// handle: [in] 控制句柄
// tips: [in] 提示信息
static void event_exception_handler(io_uart_handle_t handle, const char *tips)
{
    if (tips)
    {
        ESP_LOGE(handle->tag, "%s", tips);
    }
    // 底层
    size_t remain;
    uart_get_tx_buffer_free_size(handle->hal.port, &remain);
    if (remain != handle->hal.tx_size)
    {
        uart_flush_input(handle->hal.port); // 直接丢弃tx fifo
    }
    xQueueReset(handle->event_queue);
    // 重置
    handle->rx.pos = 0;
}

// 事件处理 (用户回调在本任务中执行, 栈大小可通过配置调整)
// pvParameters: [in] 任务传参
static void event_task_process(void *pvParameters)
{
    uart_event_t event;
    io_uart_handle_t handle = (io_uart_handle_t)pvParameters;
    TickType_t wait_ticks = portMAX_DELAY; // 事件队列等待时间

    while (1)
    {
        // 等待串口事件 (缓存中有未完成数据时, 以 wait_ms 作为包间隔超时判定)
        if (xQueueReceive(handle->event_queue, (void *)&event, wait_ticks) != pdPASS)
        {
            // 等待超时: 缓存中仍有数据且间隔超过 wait_ms → 判定一包接收完毕
            if (handle->rx.pos != 0)
            {
                call_user(handle, IO_UART_CB_RX_TIMEOUT);
            }
            wait_ticks = portMAX_DELAY;
            continue;
        }
        switch (event.type)
        {
        case UART_DATA: // 接收到数据
            recv_handler(handle);
            break;
        case UART_FIFO_OVF: // 硬件FIFO溢出
            event_exception_handler(handle, "hw fifo overflow");
            break;
        case UART_BUFFER_FULL: // 缓冲区满了
            event_exception_handler(handle, "ring buffer full");
            break;
        case UART_BREAK: // 接收中断信号
            call_user(handle, IO_UART_CB_RX_BREAK); // 特殊处理
            event_exception_handler(handle, "uart rx break");
            break;
        case UART_PARITY_ERR: // 奇偶校验错误
            event_exception_handler(handle, "uart parity error");
            break;
        case UART_FRAME_ERR: // 数据帧错误
            event_exception_handler(handle, "uart frame error");
            break;
        default:
            ESP_LOGW(handle->tag, "uart event type: %d", event.type);
            break;
        }
        // 缓存中有未完成数据 → 启用包间隔超时检测; 无 → 一直等待事件
        wait_ticks = (handle->rx.pos != 0) ? pdMS_TO_TICKS(handle->rx.wait_ms) : portMAX_DELAY;
    }
}

// 底层初始化
// handle: [in] 控制句柄
// p_user: [in] 配置
// return: =ESP_OK, 成功; 其他, 失败
static esp_err_t hal_init(io_uart_handle_t handle, const io_uart_cfg_t *p_user)
{
    // 配置
    handle->hal.port = p_user->hal.port;                // 串口号
    handle->hal.tx_size = p_user->hal.tx_buff_size * 2; // 发送缓存区大小 (双倍缓冲)
    handle->hal.rx_size = p_user->hal.rx_buff_size * 2; // 接收缓存区大小

    // 日志等级
    snprintf(handle->tag, sizeof(handle->tag), "io_uart_%u", handle->hal.port);
    esp_log_level_set(handle->tag, IO_UART_LOG_LEVEL);

    // 驱动配置
    uart_config_t hal_cfg = {
        .baud_rate = p_user->hal.baud_rate,    // 波特率
        .data_bits = UART_DATA_8_BITS,         // 数据位
        .parity = UART_PARITY_DISABLE,         // 奇偶性
        .stop_bits = UART_STOP_BITS_1,         // 停止位
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, // 硬件流控模式
        .source_clk = UART_SCLK_DEFAULT,       // 时钟源
    };
    esp_err_t ret = uart_param_config(handle->hal.port, &hal_cfg);
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 驱动安装
    ret = uart_driver_install(
        handle->hal.port,       // 串口号
        handle->hal.rx_size,    // 接收缓存区大小
        handle->hal.tx_size,    // 发送缓存区大小
        IO_UART_EVENT_QUEUE_SIZE, // 事件队列大小
        &(handle->event_queue), // 队列句柄
        IO_UART_INTR_ENABLE     // 中断使能
    );
    if (ret != ESP_OK)
    {
        return ret;
    }

    // 引脚
    uart_set_pin(
        handle->hal.port,   // 串口号
        p_user->hal.tx_pin, // tx
        p_user->hal.rx_pin, // rx
        UART_PIN_NO_CHANGE, // rts
        UART_PIN_NO_CHANGE  // cts
    );
    return ESP_OK;
}

// 初始化 (详见 .h)
io_uart_handle_t io_uart_init(const io_uart_cfg_t *p_user)
{
    // 控制句柄
    io_uart_handle_t handle = calloc(1, sizeof(struct io_uart_param_t));
    if (!handle)
    {
        return NULL;
    }

    // 底层
    if (hal_init(handle, p_user) != ESP_OK)
    {
        free(handle);
        return NULL;
    }

    // 回调 (必须提供)
    if (!p_user->cb.func)
    {
        ESP_LOGE(TAG, "cb.func is required");
        uart_driver_delete(handle->hal.port);
        free(handle);
        return NULL;
    }
    handle->cb.func = p_user->cb.func;
    handle->cb.usr_data = p_user->cb.usr_data;

    // 接收缓存
    handle->rx.max_size = p_user->hal.rx_buff_size;
    handle->rx.p_buff = malloc(handle->rx.max_size);
    if (!handle->rx.p_buff)
    {
        uart_driver_delete(handle->hal.port);
        free(handle);
        return NULL;
    }

    // 第2包等待时间 (ms)
    handle->rx.wait_ms = p_user->recv.wait_ms ? p_user->recv.wait_ms : IO_UART_WAIT_DATA_DEFAULT_MS;

    // 事件处理任务
    BaseType_t ret = xTaskCreate(
        event_task_process,      // 执行函数
        handle->tag,             // 名称
        p_user->recv.stack_size, // 堆栈
        (void *)handle,          // 参数
        p_user->recv.priority,   // 优先级
        &(handle->event_task)    // 控制句柄
    );
    if (ret != pdPASS)
    {
        free(handle->rx.p_buff);
        uart_driver_delete(handle->hal.port);
        free(handle);
        return NULL;
    }

    // 返回
    return handle;
}

// 反初始化 (详见 .h)
esp_err_t io_uart_deinit(io_uart_handle_t handle)
{
    if (!handle)
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (handle->event_task)
    {
        vTaskDelete(handle->event_task); // 终止接收任务
        handle->event_task = NULL;
    }
    if (handle->rx.p_buff)
    {
        free(handle->rx.p_buff);
        handle->rx.p_buff = NULL;
    }
    uart_driver_delete(handle->hal.port); // 卸载驱动
    free(handle);
    return ESP_OK;
}

// 发送 (详见 .h)
esp_err_t io_uart_send(io_uart_handle_t handle, const void *src, size_t size, bool wait_done)
{
    esp_err_t err;
    // 等待
    if (wait_done)
    {
        err = uart_wait_tx_done(handle->hal.port, portMAX_DELAY);
        if (err != ESP_OK)
        {
            ESP_LOGE(handle->tag, "get tx free fail (%s)", esp_err_to_name(err));
            return ESP_FAIL;
        }
    }
    else
    {
        // 空闲数量
        size_t remain;
        err = uart_get_tx_buffer_free_size(handle->hal.port, &remain);
        if (err != ESP_OK)
        {
            ESP_LOGE(handle->tag, "get tx free fail (%s)", esp_err_to_name(err));
            return ESP_FAIL;
        }
        // 检查
        if (remain < size)
        {
            ESP_LOGE(handle->tag, "tx not enough (ramain %d need %d)", (int)remain, (int)size);
            return ESP_FAIL;
        }
    }
    // 压入
    int push_len = uart_write_bytes(handle->hal.port, src, size);
    if (push_len != (int)size)
    {
        ESP_LOGE(handle->tag, "write fail (push %d total %d)", push_len, (int)size);
        return ESP_FAIL;
    }
    // 等待
    if (wait_done)
    {
        err = uart_wait_tx_done(handle->hal.port, portMAX_DELAY);
        if (err != ESP_OK)
        {
            ESP_LOGE(handle->tag, "get tx free fail (%s)", esp_err_to_name(err));
            return ESP_FAIL;
        }
    }
    return ESP_OK;
}
