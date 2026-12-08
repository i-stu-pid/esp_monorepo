/** @file mlv_obj_screen.c @brief 实现屏幕对象及 header/body/footer 容器布局。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义 屏幕

//------------------------------------引用------------------------------------
#include "mlv_obj_screen.h"
#include "mlv_obj_container.h"

//------------------------------------宏定义------------------------------------
// 标签
#define TAG MY_CLASS_NAME

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 自定义类 参数
typedef struct
{
    const char *name; // 指向 MY_CLASS_NAME
    void *user_data;  // 用户数据
    lv_obj_t *header; // 头部
    lv_obj_t *body;   // 内容
    lv_obj_t *footer; // 尾部
} my_class_t;

//------------------------------------全局变量------------------------------------
// 自定义类 名称
static const char *MY_CLASS_NAME = "mlv_screen";

//------------------------------------声明------------------------------------
#define get_base_handle(obj) ((my_class_t *)lv_obj_get_user_data(obj))
#define is_my_obj(obj) mlv_obj_is_my_screen(obj)

//------------------------------------函数------------------------------------
// 检查
bool mlv_obj_is_my_screen(lv_obj_t *obj)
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

// 创建屏幕 (列容器)
lv_obj_t *mlv_screen_create(lv_event_cb_t event_cb, void *user_data)
{
    // 屏幕
    lv_obj_t *obj = mlv_container_create(NULL, MLV_CONTAINER_LIST, 0);
    lv_obj_set_size(obj, lv_disp_get_hor_res(NULL), lv_disp_get_ver_res(NULL)); // 大小
    if (event_cb)
    {
        lv_obj_add_event_cb(obj, event_cb, LV_EVENT_SCREEN_LOADED, user_data);   // 屏幕已加载 (切入屏幕)
        lv_obj_add_event_cb(obj, event_cb, LV_EVENT_SCREEN_UNLOADED, user_data); // 屏幕已卸载 (切出屏幕)
        lv_obj_add_event_cb(obj, event_cb, LV_EVENT_DELETE, user_data);          // 屏幕已删除
    }

    // 类
    my_class_t *self = (my_class_t *)calloc(1, sizeof(my_class_t));
    self->name = MY_CLASS_NAME;
    self->user_data = user_data;
    lv_obj_set_user_data(obj, self);
    lv_obj_add_event_cb(obj, lv_obj_deleted_cb, LV_EVENT_DELETE, self);

    // 头部
    self->header = mlv_container_create(obj, MLV_CONTAINER_ROW, 0);
    lv_obj_set_scrollable(self->header, false);

    // 内容
    self->body = mlv_container_create(obj, MLV_CONTAINER_LIST, 0);
    lv_obj_set_scrollable(self->body, true);

    // 尾部
    self->footer = mlv_container_create(obj, MLV_CONTAINER_ROW, 0);
    lv_obj_set_scrollable(self->footer, false);

    return obj;
}

// 获取用户数据
void *mlv_screen_get_user_data(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my screen", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->user_data;
}

// 获取控制句柄
lv_obj_t *mlv_screen_get_handle(lv_obj_t *obj, mlv_screen_handle_type_e type)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my screen", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    switch (type)
    {
    case MLV_SCREEN_HANDLE_HEADER:
        return self->header;
    case MLV_SCREEN_HANDLE_BODY:
        return self->body;
    case MLV_SCREEN_HANDLE_FOOTER:
        return self->footer;
    default:
        break;
    }
    ESP_LOGE(TAG, "(L%d) invalid screen handle type", __LINE__);
    return NULL;
}
