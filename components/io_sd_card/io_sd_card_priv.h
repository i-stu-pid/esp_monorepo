/** @file io_sd_card_priv.h @brief SD 卡组件内部使用的 RTOS 与通用辅助定义。 */
#ifndef _IO_SD_CARD_PRIV_H_
#define _IO_SD_CARD_PRIV_H_

//------------------------------------说明------------------------------------
// io_sd_card 内部私有头 (替代 sys_base / comm_func 依赖), 不对外暴露

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_check.h"     // ESP_ERROR_CHECK
#include "esp_bit_defs.h"  // BIT(n)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"

//------------------------------------宏------------------------------------
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

#ifndef SECOND_TO_MS
#define SECOND_TO_MS(n) ((uint32_t)(1000UL * (n)))
#endif
#ifndef MINUTE_TO_MS
#define MINUTE_TO_MS(n) ((uint32_t)(60000UL * (n)))
#endif
#ifndef DELAY_MS
#define DELAY_MS(n_ms) vTaskDelay(pdMS_TO_TICKS(n_ms))
#endif

#ifndef GET_ARR_ITEM_CNT
#define GET_ARR_ITEM_CNT(p_arr) (sizeof(p_arr) / sizeof((p_arr)[0]))
#endif

#ifndef BYTE_TO_KB
#define BYTE_TO_KB(bytes) ((double)(bytes) / 1024.0)
#endif
#ifndef BYTE_TO_MB
#define BYTE_TO_MB(bytes) ((double)(bytes) / 1024.0 / 1024.0)
#endif
#ifndef BYTE_TO_GB
#define BYTE_TO_GB(bytes) ((double)(bytes) / 1024.0 / 1024.0 / 1024.0)
#endif

#ifndef is_set_all_bits
#define is_set_all_bits(source, check) (((source) & (check)) == (check))
#endif
#ifndef is_set_any_bits
#define is_set_any_bits(source, check) (((source) & (check)) != 0)
#endif
#ifndef is_set_bit
#define is_set_bit(source, bit) is_set_any_bits(source, bit)
#endif

//------------------------------------rtos 通知 (原始 FreeRTOS)------------------------------------
static inline esp_err_t rtos_notice(TaskHandle_t task, bool from_isr, uint32_t notice)
{
    if (from_isr)
    {
        BaseType_t higher = pdFALSE;
        BaseType_t r = xTaskNotifyFromISR(task, notice, eSetValueWithOverwrite, &higher);
        if (r != pdFAIL)
        {
            portYIELD_FROM_ISR(higher);
        }
        return (r == pdPASS) ? ESP_OK : ESP_FAIL;
    }
    return (xTaskNotify(task, notice, eSetValueWithOverwrite) == pdPASS) ? ESP_OK : ESP_FAIL;
}

static inline bool rtos_wait_notice_pass(uint32_t *p_notice, int wait_ms)
{
    TickType_t ticks = (wait_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
    return xTaskNotifyWait(0, 0xFFFFFFFFUL, p_notice, ticks) == pdPASS;
}

//------------------------------------rtos 事件组 (原始 FreeRTOS)------------------------------------
static inline void rtos_set_event(EventGroupHandle_t eg, uint32_t bits, bool en)
{
    if (en)
    {
        xEventGroupSetBits(eg, bits);
    }
    else
    {
        xEventGroupClearBits(eg, bits);
    }
}

static inline bool rtos_is_all_event_set(EventGroupHandle_t eg, uint32_t bits)
{
    return (xEventGroupGetBits(eg) & bits) == bits;
}

static inline bool rtos_is_any_event_set(EventGroupHandle_t eg, uint32_t bits)
{
    return (xEventGroupGetBits(eg) & bits) != 0;
}

static inline bool rtos_wait_event_pass(EventGroupHandle_t eg, uint32_t bits, bool wait_all, int wait_ms)
{
    TickType_t ticks = (wait_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
    EventBits_t got = xEventGroupWaitBits(eg, bits, pdFALSE, wait_all ? pdTRUE : pdFALSE, ticks);
    return wait_all ? ((got & bits) == bits) : ((got & bits) != 0);
}
#define rtos_wait_any_event_pass(eg, bits, wait_ms) rtos_wait_event_pass(eg, bits, false, wait_ms)
#define rtos_wait_all_event_pass(eg, bits, wait_ms) rtos_wait_event_pass(eg, bits, true, wait_ms)

#endif //_IO_SD_CARD_PRIV_H_
