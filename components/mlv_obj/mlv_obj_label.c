/** @file mlv_obj_label.c @brief 实现文本标签、图标标签及其更新接口。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义标签接口

//------------------------------------引用------------------------------------
#include "mlv_obj_label.h"
#include "mlv_obj_container.h"
#include "mlv_obj_icon.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------
// 标签
#define TAG MY_CLASS_NAME

// 图标尺寸
#define MLV_ICON_WIDTH mlv_get_line_height() // 宽度
#define MLV_ICON_HEIGHT LV_PCT(100)          // 高度

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 自定义类 参数
typedef struct
{
    const char *name; // 指向 MY_CLASS_NAME
    void *user_data;  // 用户数据
    lv_obj_t *icon;   // 图标
    lv_obj_t *label;  // 标签
} my_class_t;

//------------------------------------全局变量------------------------------------
// 自定义类 名称
static const char *MY_CLASS_NAME = "mlv_label";

//------------------------------------声明------------------------------------
#define get_base_handle(obj) ((my_class_t *)lv_obj_get_user_data(obj))
#define is_my_obj(obj) mlv_obj_is_my_label(obj)

//------------------------------------函数------------------------------------
// 检查
bool mlv_obj_is_my_label(lv_obj_t *obj)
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

// 创建常规标签
lv_obj_t *mlv_label_create(lv_obj_t *parent, const char *text)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, mlv_get_current_font(), LV_PART_MAIN); // 字体
    lv_obj_set_size(label, LV_SIZE_CONTENT, LV_SIZE_CONTENT);                // 大小
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);                  // 超宽显示"."
    if (text)                                                                // 文本
        lv_label_set_text(label, text);
    return label;
}

// 创建带图标的标签
lv_obj_t *mlv_icon_label_create(lv_obj_t *parent, const void *icon, const char *text)
{
    // 常规标签
    if (!icon)
        return mlv_label_create(parent, text);

    // 容器
    lv_obj_t *obj = mlv_container_create(parent, MLV_CONTAINER_ROW | MLV_CONTAINER_AUTO_SIZE, MLV_COL_GAP);
    my_class_t *self = (my_class_t *)calloc(1, sizeof(my_class_t));
    self->name = MY_CLASS_NAME;
    lv_obj_set_user_data(obj, self);
    lv_obj_add_event_cb(obj, lv_obj_deleted_cb, LV_EVENT_DELETE, self);

    // 图标
    self->icon = mlv_icon_create_with_size(obj, icon, MLV_ICON_WIDTH, MLV_ICON_HEIGHT);

    // 标签
    self->label = mlv_label_create(obj, text);

    return obj;
}

// 设置用户数据
esp_err_t mlv_label_set_user_data(lv_obj_t *obj, void *user_data)
{
    if (mlv_obj_is_lv_label(obj))
    {
        lv_obj_set_user_data(obj, user_data);
        return ESP_OK;
    }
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
void *mlv_label_get_user_data(lv_obj_t *obj)
{
    if (mlv_obj_is_lv_label(obj))
    {
        return lv_obj_get_user_data(obj);
    }
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my screen", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->user_data;
}

// 内部图标的控制句柄
lv_obj_t *mlv_icon_label_get_icon(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my label", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->icon;
}

// 内部标签的控制句柄
lv_obj_t *mlv_icon_label_get_label(lv_obj_t *obj)
{
    if (mlv_obj_is_lv_label(obj))
    {
        return obj;
    }
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my label", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->label;
}

// 更新图标
esp_err_t mlv_icon_label_set_icon(lv_obj_t *obj, const void *icon)
{
    lv_obj_t *icon_obj = mlv_icon_label_get_icon(obj);
    if (!icon || !icon_obj)
    {
        ESP_LOGE(TAG, "no icon or my label");
        return ESP_FAIL;
    }
    return mlv_icon_set_with_size(icon_obj, icon, MLV_ICON_WIDTH, MLV_ICON_HEIGHT);
}
