/** @file mlv_obj_base.h @brief LVGL 控件通用样式、字体、主题及方向接口。 */
#ifndef _MLV_OBJ_BASE_H_
#define _MLV_OBJ_BASE_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义接口

//------------------------------------使能------------------------------------
// 在gui guider使用 (默认关闭)
// #define CONFIG_DEBUG_USE_IN_GUI_GUIDER

// 边界测试 (检测显示画面完整性)
// #define MY_LVGL_UI_DEMO_EDGE_TEST_

// 滚动标签 (检测定时刷新功能)
// #define MY_LVGL_UI_DEMO_SCROLL_LABEL_

//------------------------------------引用------------------------------------
#ifdef CONFIG_DEBUG_USE_IN_GUI_GUIDER
// #include "gui_guider.h"
#else
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_check.h"
#include "esp_bit_defs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifndef SECOND_TO_MS
#define SECOND_TO_MS(n) ((uint32_t)(1000UL * (n)))
#endif
#ifndef DELAY_MS
#define DELAY_MS(ms) vTaskDelay(pdMS_TO_TICKS(ms))
#endif
#ifndef is_set_all_bits
#define is_set_all_bits(source, check_bits) (((source) & (check_bits)) == (check_bits))
#endif
#ifndef is_set_any_bits
#define is_set_any_bits(source, check_bits) (((source) & (check_bits)) != 0)
#endif
#ifndef is_set_bit
#define is_set_bit(source, bit) is_set_any_bits(source, bit)
#endif
#include "esp_lv_adapter.h"
#endif // CONFIG_DEBUG_USE_IN_GUI_GUIDER

//------------------------------------修改------------------------------------
#ifdef CONFIG_DEBUG_USE_IN_GUI_GUIDER // 额外
// 结果
#define esp_err_t bool
#define ESP_FAIL (false)
#define ESP_OK (true)
// 时间
#define SECOND_TO_MS(n) (uint32_t)(1000UL * (n))
#define DELAY_MS(ms) lv_delay_ms(ms)
// 位运算
#define BIT(n) (1UL << (n))
#define is_set_all_bits(source, check_bits) (((source) & (check_bits)) == (check_bits))
#define is_set_any_bits(source, check_bits) (((source) & (check_bits)) != 0)
#define is_set_bit(source, bit) is_set_any_bits(source, bit)
// esp
#define mlv_take_mutex_block()
#define mlv_give_mutex()
#define ESP_LOGV(tag, fmt, ...) LV_LOG_USER("V_%d [%s] " fmt, __LINE__, tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) LV_LOG_USER("D_%d [%s] " fmt, __LINE__, tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) LV_LOG_USER("I_%d [%s] " fmt, __LINE__, tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) LV_LOG_USER("W_%d [%s] " fmt, __LINE__, tag, ##__VA_ARGS__)
#define ESP_LOGE(tag, fmt, ...) LV_LOG_USER("E_%d [%s] " fmt, __LINE__, tag, ##__VA_ARGS__)
// lvgl
#define lv_label_set_text_vfmt(obj, fmt, args) lv_label_set_text(obj, lv_text_set_text_vfmt(fmt, args))
#else
#define mlv_take_mutex(ms) esp_lv_adapter_lock(ms)     // 等待互斥锁
#define mlv_take_mutex_block() esp_lv_adapter_lock(-1) // 阻塞等待
#define mlv_give_mutex() esp_lv_adapter_unlock()       // 释放互斥锁
#endif                                                 // CONFIG_DEBUG_USE_IN_GUI_GUIDER

//------------------------------------枚举------------------------------------
// 方向
typedef enum
{
    MLV_DIR_UP = BIT(0),
    MLV_DIR_DOWN = BIT(1),
    MLV_DIR_LEFT = BIT(2),
    MLV_DIR_RIGHT = BIT(3),
    MLV_DIR_MID = BIT(4),
    MLV_DIR_VER = MLV_DIR_UP | MLV_DIR_DOWN,
    MLV_DIR_HOR = MLV_DIR_LEFT | MLV_DIR_RIGHT,
    MLV_DIR_TOP = MLV_DIR_UP,
    MLV_DIR_BOTTOM = MLV_DIR_DOWN,
    MLV_DIR_CENTER = MLV_DIR_MID,
    MLV_DIR_MID_TOP = MLV_DIR_MID | MLV_DIR_TOP,
    MLV_DIR_MID_BOTTOM = MLV_DIR_MID | MLV_DIR_BOTTOM,
    MLV_DIR_LEFT_TOP = MLV_DIR_LEFT | MLV_DIR_TOP,
    MLV_DIR_LEFT_BOTTOM = MLV_DIR_LEFT | MLV_DIR_BOTTOM,
    MLV_DIR_LEFT_MID = MLV_DIR_LEFT | MLV_DIR_MID,
    MLV_DIR_RIGHT_TOP = MLV_DIR_RIGHT | MLV_DIR_TOP,
    MLV_DIR_RIGHT_BOTTOM = MLV_DIR_RIGHT | MLV_DIR_BOTTOM,
    MLV_DIR_RIGHT_MID = MLV_DIR_RIGHT | MLV_DIR_MID,
    MLV_DIR_PREV = MLV_DIR_LEFT_TOP,
    MLV_DIR_NEXT = MLV_DIR_RIGHT_BOTTOM,
    MLV_DIR_ANY = 0xFF,
} mlv_dir_flags_e;

//------------------------------------结构体------------------------------------
// 参数
typedef struct
{
    struct
    {
        const lv_font_t *large;   // 大字
        const lv_font_t *normal;  // 中字
        const lv_font_t *small;   // 小字
        const lv_font_t *current; // 当前
    } font;                       // 字体
    lv_color_t color;             // 颜色
} mlv_obj_base_t;

//------------------------------------全局变量------------------------------------
extern mlv_obj_base_t g_mlv_obj;

//------------------------------------基础------------------------------------
#if defined(MY_LVGL_UI_DEMO_EDGE_TEST_)
// 边界测试 (检测显示画面完整性)
extern void mlv_edge_test(void);
#elif defined(MY_LVGL_UI_DEMO_SCROLL_LABEL_)
// 滚动标签 (检测定时刷新功能)
extern void mlv_scroll_label_test(void);
#endif // MY_LVGL_UI_DEMO

// 默认主题 (配置为NULL，则为默认值)
// primary: [in] 主色
// secondary: [in] 辅助色
// font: [in] 字体
extern lv_theme_t *mlv_set_default_theme(const lv_color_t *primary, const lv_color_t *secondary, const lv_font_t *font);

// 设置默认字体 (只能覆盖到 my_lvgl 组件内)
// large: [in] 大字 (=NULL, 使用 normal 字体)
// normal: [in] 常规 (=NULL, 使用 lvgl 默认字体)
// small: [in] 小字 (=NULL, 使用 normal 字体)
extern void mlv_obj_set_font(const lv_font_t *large, const lv_font_t *normal, const lv_font_t *small);

// 设置当前使用的字体 (只能覆盖到 my_lvgl 组件内)
// font: [in] 字体
extern void mlv_set_font(const lv_font_t *font);
#define mlv_use_large_font() mlv_set_font(g_mlv_obj.font.large)
#define mlv_use_normal_font() mlv_set_font(g_mlv_obj.font.normal)
#define mlv_use_small_font() mlv_set_font(g_mlv_obj.font.small)

// 获取当前使用的字体
extern const lv_font_t *mlv_get_current_font(void);

// 获取默认行高
extern uint32_t mlv_get_line_height(void);

// 设置边框
extern void mlv_obj_set_border(lv_obj_t *obj, lv_color_t c, uint8_t w, lv_border_side_t s, uint8_t r);

// 设置背景颜色
// obj: [in] 控件
// color: [in] 颜色
extern void mlv_obj_set_bg_color(lv_obj_t *obj, lv_color_t color);

#endif // _MLV_OBJ_BASE_H_
