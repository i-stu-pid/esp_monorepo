/** @file mlv_obj_icon.c @brief 实现图标控件、图标更新和用户数据管理。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义图标接口

//------------------------------------引用------------------------------------
#include "mlv_obj_icon.h"
#include "mlv_obj_base.h"
#include "mlv_obj_spacer.h"

//------------------------------------宏定义------------------------------------
// 标签
#define TAG MY_CLASS_NAME

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    MLV_SPINNER_CYCLE_TIME_MS = SECOND_TO_MS(1), // 环形加载器 旋转一圈所需时间
    MLV_SPINNER_ANGLE = 200,                     // 环形加载器 角度
} private_cfg_t;

//------------------------------------结构体------------------------------------
// 自定义类 参数
typedef struct
{
    const char *name; // 指向 MY_CLASS_NAME
    void *user_data;  // 用户数据
    const void *icon; // 图标
} my_class_t;

//------------------------------------全局变量------------------------------------
// 自定义类 名称
static const char *MY_CLASS_NAME = "mlv_icon";

// 自定义图标
const char *MLV_SYMBOL_SPINNER = "spinner"; // 环形加载器
const char *MLV_SYMBOL_SPACER = "spacer";   // 空白占位

//------------------------------------声明------------------------------------
#define get_base_handle(obj) ((my_class_t *)lv_obj_get_user_data(obj))
#define is_my_obj(obj) mlv_obj_is_my_icon(obj)

//------------------------------------函数------------------------------------
// 图标类
bool mlv_obj_is_my_icon(lv_obj_t *obj)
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

// 自定义图标
inline bool mlv_icon_is_custom_type(const void *icon)
{
    return (icon == MLV_SYMBOL_SPINNER) || (icon == MLV_SYMBOL_SPACER);
}

// 创建图标
lv_obj_t *mlv_icon_create_with_size(lv_obj_t *parent, const void *icon, int32_t w, int32_t h)
{
    lv_obj_t *obj = NULL;

    // 环形加载器
    if (icon == MLV_SYMBOL_SPINNER)
    {
        obj = lv_spinner_create(parent);
        lv_spinner_set_anim_params(obj, MLV_SPINNER_CYCLE_TIME_MS, MLV_SPINNER_ANGLE);
    }
    // 空白占位
    else if (icon == MLV_SYMBOL_SPACER)
    {
        obj = mlv_spacer_create_size(parent, w, h);
    }
    // 常规图标
    else
    {
        obj = lv_image_create(parent);
        if (icon)
            lv_image_set_src(obj, icon);
    }

    // 初始化
    my_class_t *self = (my_class_t *)calloc(1, sizeof(my_class_t));
    self->name = MY_CLASS_NAME;
    self->icon = icon;
    lv_obj_set_user_data(obj, self);
    lv_obj_add_event_cb(obj, lv_obj_deleted_cb, LV_EVENT_DELETE, self);

    // 大小
    if (w && h)
    {
        lv_obj_set_size(obj, w, h);
    }

    return obj;
}

// 设置用户数据
esp_err_t mlv_icon_set_user_data(lv_obj_t *obj, void *user_data)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my icon", __LINE__);
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);
    self->user_data = user_data;
    return ESP_OK;
}

// 获取用户数据
void *mlv_icon_get_user_data(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my icon", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->user_data;
}

// 设置图标
esp_err_t mlv_icon_set_with_size(lv_obj_t *obj, const void *icon, int32_t w, int32_t h)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "no my icon");
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);

    // 完全相同的图标
    if (self->icon == icon)
    {
        // 只需调整大小
    }
    // 都是常规图标
    else if (!mlv_icon_is_custom_type(self->icon) && !mlv_icon_is_custom_type(icon))
    {
        lv_image_set_src(obj, icon); // 修改源
    }
    // 删除旧的, 创建新的
    else
    {
        // 父窗口
        lv_obj_t *parent = lv_obj_get_parent(obj);
        if (!parent)
        {
            ESP_LOGE(TAG, "parent null");
            return ESP_FAIL;
        }

        // 图标位置
        int32_t index = lv_obj_get_index(obj);
        if (index < 0)
        {
            ESP_LOGE(TAG, "orig idx err");
            return ESP_FAIL;
        }

        // 创建新图标
        lv_obj_t *new_obj = mlv_icon_create_with_size(parent, icon, w, h);

        // 位置处理
        lv_obj_move_to_index(new_obj, index);
        lv_obj_delete(obj); // 删除
        obj = new_obj;
    }

    // 调整大小
    if (w && h)
    {
        lv_obj_set_size(obj, w, h);
    }

    return ESP_OK;
}
