/** @file mlv_obj_list.c @brief 实现列表项创建、数据存取和等待状态显示。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义 列表

//------------------------------------引用------------------------------------
#include "mlv_obj_list.h"
#include "mlv_obj_container.h"
#include "mlv_obj_spacer.h"
#include "mlv_obj_icon.h"
#include "mlv_obj_label.h"
#include "mlv_obj_button.h"
#include "mlv_obj_scroll_view.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------
// 标签
#define TAG MY_CLASS_NAME

// 类
#define LV_LIST_CLASS_BUTTON (&lv_list_button_class) // 列表按钮

// 图标尺寸
#define MLV_ICON_WIDTH mlv_get_line_height() // 宽度
#define MLV_ICON_HEIGHT LV_PCT(100)          // 高度

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------
// 自定义类 参数
typedef struct
{
    const char *name;              // 指向 MY_CLASS_NAME
    void *user_data;               // 用户数据
    lv_obj_t *spinner_line;        // 被设置环形加载器的行
    lv_event_dsc_t *del_event_dsc; // 事件描述符
    uint8_t flag;                  // 标记
    uint8_t reserved[3];           // 保留
} my_class_t;

//------------------------------------全局变量------------------------------------
// 自定义类 名称
static const char *MY_CLASS_NAME = "mlv_list";

//------------------------------------声明------------------------------------
#define item_need_remain_icon_space(self) is_set_bit((self)->flag, MLV_LIST_FLAG_REMAIN_ICON_SPACE)
#define item_is_clickable(self) is_set_bit((self)->flag, MLV_LIST_FLAG_CLICKABLE)
#define item_is_long_wrap(self) is_set_bit((self)->flag, MLV_LIST_LONG_MODE_WRAP)
#define get_base_handle(obj) ((my_class_t *)lv_obj_get_user_data(obj))
#define is_my_obj(obj) mlv_obj_is_my_list(obj)

//------------------------------------函数------------------------------------
// 检查
bool mlv_obj_is_my_list(lv_obj_t *obj)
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

// 创建列表 (本质为列容器)
lv_obj_t *mlv_list_create(lv_obj_t *parent, uint8_t flag)
{
    // 容器
    lv_obj_t *obj = mlv_container_create(parent, MLV_CONTAINER_LIST, MLV_ROW_GAP);

    // 初始化
    my_class_t *self = (my_class_t *)calloc(1, sizeof(my_class_t));
    self->name = MY_CLASS_NAME;
    self->flag = flag;
    lv_obj_set_user_data(obj, self);
    lv_obj_add_event_cb(obj, lv_obj_deleted_cb, LV_EVENT_DELETE, self);

    return obj;
}

// 设置用户数据
esp_err_t mlv_list_set_user_data(lv_obj_t *obj, void *user_data)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my list", __LINE__);
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);
    self->user_data = user_data;
    return ESP_OK;
}

// 获取用户数据
void *mlv_list_get_user_data(lv_obj_t *obj)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my list", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);
    return self->user_data;
}

// 获取列表项数
int mlv_list_get_size(lv_obj_t *obj, bool inner_type)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my list", __LINE__);
        return -1;
    }
    if (inner_type)
        return lv_obj_get_child_count_by_type(obj, LV_LIST_CLASS_BUTTON);
    else
        return lv_obj_get_child_count(obj);
}

// 获取列表项
lv_obj_t *mlv_list_get_item(lv_obj_t *obj, uint32_t idx, bool inner_type)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no my list", __LINE__);
        return NULL;
    }
    if (inner_type)
        return lv_obj_get_child_by_type(obj, idx, LV_LIST_CLASS_BUTTON);
    else
        return lv_obj_get_child(obj, idx);
}

// spinner_line 被外部删除
static void spinner_line_deleted_cb(lv_event_t *e)
{
    my_class_t *self = (my_class_t *)lv_event_get_user_data(e);
    self->spinner_line = NULL;
    self->del_event_dsc = NULL;
}

// 可点击的列表项 (按钮控件)
// obj: [in] 列表控件 (父控件)
// icon: [in] 图标
// text: [in] 文本 (=NULL, 暂不设置)
// user_data: [in] 用户数据
// return: 按钮控件 (=NULL, 执行失败)
static lv_obj_t *item_create(lv_obj_t *obj, const void *icon, const char *text, void *user_data)
{
    if (!obj)
    {
        ESP_LOGE(TAG, "parent is null");
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);

    // 创建
    lv_obj_t *btn = lv_obj_class_create_obj(LV_LIST_CLASS_BUTTON, obj);
    lv_obj_class_init_obj(btn);
    lv_obj_set_size(btn, LV_PCT(100), LV_SIZE_CONTENT);           // 大小
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);                  // 布局
    lv_obj_set_style_pad_all(btn, MLV_BOX_PAD, LV_STATE_DEFAULT); // 内边距
    lv_obj_set_style_margin_all(btn, 0, LV_STATE_DEFAULT);        // 外边距

    // 应用为图标按钮
    mlv_icon_button_apply(btn, MLV_BTN_ICON_AT_LEFT, icon, text);

    // 不可点击
    if (!item_is_clickable(self))
    {
        lv_obj_set_style_border_side(btn, LV_BORDER_SIDE_NONE, LV_STATE_DEFAULT); // 无边框
        lv_obj_set_clickable(btn, false);
        lv_obj_set_click_focusable(btn, false);
    }

    // 超宽自动换行
    if (item_is_long_wrap(self))
    {
        lv_obj_t *label = mlv_icon_button_get_label(btn);
        lv_obj_set_size(label, LV_PCT(100), LV_SIZE_CONTENT);
        mlv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    }

    // 用户数据
    mlv_list_item_set_user_data(btn, user_data);
    return btn;
}

// 追加信息
lv_obj_t *mlv_list_append(lv_obj_t *obj, const void *icon, const char *text, void *user_data)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no msg list", __LINE__);
        return NULL;
    }
    my_class_t *self = get_base_handle(obj);

    // 清上一次
    if (!self->spinner_line)
        mlv_list_set_wait_result(obj, MLV_LIST_WAIT_DEFAULT);

    // 保留图标空间
    const void *use_icon = (item_need_remain_icon_space(self) && !icon) ? MLV_SYMBOL_SPACER : icon;

    // 创建
    lv_obj_t *item = item_create(obj, use_icon, text, user_data);

    // 记录
    if (use_icon == MLV_SYMBOL_SPINNER)
    {
        self->spinner_line = item;
        self->del_event_dsc = lv_obj_add_event_cb(item, spinner_line_deleted_cb, LV_EVENT_DELETE, self); // 监听 spinner_line 被外部删除
    }
    return item;
}

// 设置列表项的用户数据
inline esp_err_t mlv_list_item_set_user_data(lv_obj_t *item, void *usr_data)
{
    return mlv_button_set_user_data(item, usr_data);
}

// 获取列表项的用户数据
inline void *mlv_list_item_get_user_data(lv_obj_t *item)
{
    return mlv_button_get_user_data(item);
}

// 设置等待结果
esp_err_t mlv_list_set_wait_result(lv_obj_t *obj, mlv_list_wait_result_e ret)
{
    if (!is_my_obj(obj))
    {
        ESP_LOGE(TAG, "(L%d) no msg list", __LINE__);
        return ESP_FAIL;
    }
    my_class_t *self = get_base_handle(obj);
    if (!self->spinner_line)
        return ESP_FAIL;

    // 更新图标
    const void *icon_list[MLV_LIST_WAIT_RET_TOTAL] = {
        LV_SYMBOL_OK,
        LV_SYMBOL_CLOSE,
        LV_SYMBOL_RIGHT,
    };
    mlv_icon_button_set_icon(self->spinner_line, icon_list[ret]);

    // 追加结果
    const char ret_list[MLV_LIST_WAIT_RET_TOTAL][8] = {
        " - pass",
        " - fail",
        " - done",
    };
    mlv_label_create(self->spinner_line, ret_list[ret]);

    // 移除监听
    lv_obj_remove_event_dsc(self->spinner_line, self->del_event_dsc);
    self->spinner_line = NULL;
    self->del_event_dsc = NULL;
    return ESP_OK;
}
