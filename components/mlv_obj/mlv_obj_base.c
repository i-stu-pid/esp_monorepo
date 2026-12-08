/** @file mlv_obj_base.c @brief 实现 LVGL 主题、字体和基础对象样式辅助函数。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义接口

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"
#include "mlv_obj_label.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------
// 标签
static const char *TAG = "mlv_base";

// 参数
mlv_obj_base_t g_mlv_obj = {0};

//------------------------------------声明------------------------------------

//------------------------------------函数------------------------------------
// 默认主题 (配置为NULL，则为默认值)
lv_theme_t *mlv_set_default_theme(const lv_color_t *primary, const lv_color_t *secondary, const lv_font_t *font)
{
    if (!primary && !secondary && !font)
    {
        ESP_LOGE(TAG, "arg is all null");
        return NULL;
    }

    // 设置
    lv_theme_t *th = lv_theme_default_init(
        NULL,                                                        // 使用该显示器的DPI、大小等
        primary ? *primary : lv_theme_get_color_primary(NULL),       // 主色
        secondary ? *secondary : lv_theme_get_color_secondary(NULL), // 辅助色
        false,                                                       // =true, 暗模式; =false, 亮模式
        font ? font : lv_font_get_default()                          // 字体
    );
    if (!th)
    {
        ESP_LOGE(TAG, "set default theme fail");
        return NULL;
    }

    // 将主题分配给所有显示器
    for (lv_display_t *disp = lv_display_get_next(NULL); disp != NULL; disp = lv_display_get_next(disp))
    {
        lv_display_set_theme(disp, th);
    }
    return th;
}

// 设置默认字体 (只能覆盖到 my_lvgl 组件内)
void mlv_obj_set_font(const lv_font_t *large, const lv_font_t *normal, const lv_font_t *small)
{
    g_mlv_obj.font.normal = normal ? normal : lv_font_get_default();
    g_mlv_obj.font.large = large ? large : g_mlv_obj.font.normal;
    g_mlv_obj.font.small = small ? small : g_mlv_obj.font.normal;
    g_mlv_obj.font.current = g_mlv_obj.font.normal;
}

// 设置当前使用的字体 (只能覆盖到 my_lvgl 组件内)
inline void mlv_set_font(const lv_font_t *font)
{
    g_mlv_obj.font.current = font;
}

// 获取当前使用的字体
const lv_font_t *mlv_get_current_font(void)
{
    if (!g_mlv_obj.font.current)
        mlv_obj_set_font(NULL, NULL, NULL);
    return g_mlv_obj.font.current;
}

// 获取默认行高
uint32_t mlv_get_line_height(void)
{
    const lv_font_t *font = mlv_get_current_font();
    return lv_font_get_line_height(font);
}

// 设置边框
void mlv_obj_set_border(lv_obj_t *obj, lv_color_t c, uint8_t w, lv_border_side_t s, uint8_t r)
{
    lv_obj_set_style_border_color(obj, c, LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(obj, w, LV_STATE_DEFAULT);
    lv_obj_set_style_border_side(obj, s, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, LV_STATE_DEFAULT);
    lv_obj_set_style_radius(obj, r, LV_STATE_DEFAULT);
}

// 设置背景颜色
void mlv_obj_set_bg_color(lv_obj_t *obj, lv_color_t color)
{
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_DEFAULT);          // 透明度 (完全覆盖)
    lv_obj_set_style_bg_color(obj, color, LV_STATE_DEFAULT);               // 背景色
    lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_NONE, LV_STATE_DEFAULT); // 渐变方向
    lv_obj_invalidate(obj);                                                // 强制重绘
}

#if defined(MY_LVGL_UI_DEMO_EDGE_TEST_)
// 边界测试 (检测显示画面完整性)
void mlv_edge_test(void)
{
    mlv_take_mutex_block();
    // 获取当前活动屏幕
    lv_obj_t *scr = lv_screen_active();
    ESP_ERROR_CHECK(scr ? ESP_OK : ESP_FAIL);
    // 间隙
    int gap = 0; // 10;
    // 左上角标签
    lv_obj_t *label_tl = lv_label_create(scr);
    ESP_ERROR_CHECK(label_tl ? ESP_OK : ESP_FAIL);
    lv_label_set_text(label_tl, "TL");
    lv_obj_align(label_tl, LV_ALIGN_TOP_LEFT, gap, gap); // 距离左上角边距10px
    // 右上角标签
    lv_obj_t *label_tr = lv_label_create(scr);
    ESP_ERROR_CHECK(label_tr ? ESP_OK : ESP_FAIL);
    lv_label_set_text(label_tr, "TR");
    lv_obj_align(label_tr, LV_ALIGN_TOP_RIGHT, -gap, gap); // 距离右上角右侧10px，顶部10px
    // 左下角标签
    lv_obj_t *label_bl = lv_label_create(scr);
    ESP_ERROR_CHECK(label_bl ? ESP_OK : ESP_FAIL);
    lv_label_set_text(label_bl, "BL");
    lv_obj_align(label_bl, LV_ALIGN_BOTTOM_LEFT, gap, -gap); // 距离左下角左侧10px，底部10px
    // 右下角标签
    lv_obj_t *label_br = lv_label_create(scr);
    ESP_ERROR_CHECK(label_br ? ESP_OK : ESP_FAIL);
    lv_label_set_text(label_br, "BR");
    lv_obj_align(label_br, LV_ALIGN_BOTTOM_RIGHT, -gap, -gap); // 距离右下角右侧10px，底部10px
    // 释放
    mlv_give_mutex();
}
#elif defined(MY_LVGL_UI_DEMO_SCROLL_LABEL_)
// 滚动标签 (检测定时刷新功能)
void mlv_scroll_label_test(void)
{
    mlv_take_mutex_block();
    // 获取当前活动屏幕
    lv_obj_t *scr = lv_screen_active();
    ESP_ERROR_CHECK(scr ? ESP_OK : ESP_FAIL);
    // 创建一个标签对象
    lv_obj_t *label = lv_label_create(scr);
    // 设置要显示的文本（长文本以触发滚动）
    lv_label_set_text(label, "this is a long text for test label scroll");
    // 设置标签的宽度 (像素) (当文本宽度大于标签宽度时，滚动效果才会生效)，这是触发滚动的关键
    lv_obj_set_width(label, 150);
    // 设置长文本模式 (循环滚动)
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    // 调整滚动速度 (ms) (数值越小，滚动越快)
    lv_obj_set_style_anim_duration(label, SECOND_TO_MS(8), 0);
    // 居中显示
    lv_obj_center(label);
    // 隐藏滚动条，可以移除其样式
    // lv_obj_remove_style(label, NULL, LV_PART_SCROLLBAR);
    // 释放
    mlv_give_mutex();
}
#endif // MY_LVGL_UI_DEMO
