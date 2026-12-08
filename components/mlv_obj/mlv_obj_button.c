/** @file mlv_obj_button.c @brief 实现普通按钮、图标按钮及其用户数据接口。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义按钮接口

//------------------------------------引用------------------------------------
#include "mlv_obj_button.h"
#include "mlv_obj_base.h"
#include "mlv_obj_label.h"
#include "mlv_obj_icon.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------
// 标签
#define TAG MY_CLASS_NAME

// 内边距
#define MLV_BUTTON_PAD (2)

// 左侧图标默认尺寸
#define MLV_LEFT_ICON_WIDTH mlv_get_line_height()
#define MLV_LEFT_ICON_HEIGHT LV_PCT(100)

// 上方图标默认尺寸
#define MLV_TOP_ICON_WIDTH 16
#define MLV_TOP_ICON_HEIGHT 16

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 自定义类 参数
typedef struct
{
    const char *name; // 指向 MY_CLASS_NAME
    void *user_data;  // 用户数据
    lv_obj_t *icon;   // 图标
    lv_obj_t *label;  // 标签
    int32_t icon_w;   // 图标 宽度
    int32_t icon_h;   // 图标 高度
} my_class_t;

//------------------------------------全局变量------------------------------------
// 自定义类 名称
static const char *MY_CLASS_NAME = "mlv_btn";

// 图标在上方时的配置
static struct
{
    int32_t w;
    int32_t h;
} s_icon_cfg = {
    .w = MLV_TOP_ICON_WIDTH,
    .h = MLV_TOP_ICON_HEIGHT,
};

//------------------------------------声明------------------------------------
#define get_base_handle(obj) ((my_class_t *)lv_obj_get_user_data(obj))
#define is_my_obj(obj) mlv_obj_is_my_button(obj)

//------------------------------------函数------------------------------------
// 检查
bool mlv_obj_is_my_button(lv_obj_t *obj)
{
    my_class_t *self = get_base_handle(obj);
    return self && (self->name == MY_CLASS_NAME);
}

// 控件被删除
static void lv_obj_deleted_cb(lv_event_t *e)
{
    my_class_t *self = (my_class_t *)lv_event_get_user_data(e);
    if (self)
    {
        free(self);
        self = NULL;
    }
}

// 设置上方图标默认大小
void mlv_icon_button_set_top_icon_default_size(int32_t w, int32_t h)
{
    s_icon_cfg.w = w;
    s_icon_cfg.h = h;
}

// 应用为图标按钮
void mlv_icon_button_apply(lv_obj_t *btn, mlv_btn_icon_pos_e pos, const void *icon, const char *text)
{
    if (!btn)
        return;

    // 初始化
    my_class_t *self = (my_class_t *)calloc(1, sizeof(my_class_t));
    self->name = MY_CLASS_NAME;
    lv_obj_set_user_data(btn, self);
    lv_obj_add_event_cb(btn, lv_obj_deleted_cb, LV_EVENT_DELETE, self);

    // 图标
    if (icon)
    {
        if (pos == MLV_BTN_ICON_AT_LEFT) // 左侧
        {
            self->icon_w = MLV_LEFT_ICON_WIDTH;
            self->icon_h = MLV_LEFT_ICON_HEIGHT;
        }
        else // 上方
        {
            self->icon_w = s_icon_cfg.w;
            self->icon_h = s_icon_cfg.h;
        }
        self->icon = mlv_icon_create_with_size(btn, icon, self->icon_w, self->icon_h);
    }

    // 标签
    self->label = mlv_label_create(btn, text);
}

// 创建图标按钮
lv_obj_t *mlv_icon_button_create(lv_obj_t *parent, mlv_btn_icon_pos_e pos, const void *icon, const char *text)
{
    if (!parent)
    {
        ESP_LOGE(TAG, "parent is null");
        return NULL;
    }

    // 按钮
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, LV_SIZE_CONTENT, LV_SIZE_CONTENT);          // 大小
    lv_obj_set_style_pad_all(btn, MLV_BUTTON_PAD, LV_STATE_DEFAULT); // 内边距

    // 布局
    lv_obj_set_flex_flow(btn, (pos == MLV_BTN_ICON_AT_LEFT) ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN); // 布局
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);       // 对齐 (居中)

    // 应用
    mlv_icon_button_apply(btn, pos, icon, text);

    return btn;
}

// 设置用户数据
esp_err_t mlv_button_set_user_data(lv_obj_t *obj, void *user_data)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my screen", __LINE__);
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);
    self->user_data = user_data;
    return ESP_OK;
}

// 获取用户数据
void *mlv_button_get_user_data(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my btn", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->user_data;
}

// 内部图标的控制句柄
lv_obj_t *mlv_icon_button_get_icon(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my btn", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->icon;
}

// 内部标签的控制句柄
lv_obj_t *mlv_icon_button_get_label(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my btn", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->label;
}

// 更新图标
esp_err_t mlv_icon_button_set_icon(lv_obj_t *obj, const void *icon)
{
    if (!icon || !is_my_obj(obj))
    {
        ESP_LOGE(TAG, "no icon or my btn");
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);
    if (!self->icon)
    {
        ESP_LOGE(TAG, "disable");
        return ESP_FAIL;
    }
    return mlv_icon_set_with_size(self->icon, icon, self->icon_w, self->icon_h);
}
