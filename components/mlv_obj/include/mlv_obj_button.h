/** @file mlv_obj_button.h @brief LVGL 普通按钮和图标按钮创建/访问接口。 */
#ifndef _MLV_OBJ_BUTTON_H_
#define _MLV_OBJ_BUTTON_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义按钮接口

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 图标位置
typedef enum
{
    MLV_BTN_ICON_AT_LEFT = 0, // 图标在左侧
    MLV_BTN_ICON_AT_TOP,      // 图标在上方
} mlv_btn_icon_pos_e;

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------基础------------------------------------
// 检查类型
#define mlv_obj_is_lv_button(obj) lv_obj_check_type(obj, &lv_button_class)
extern bool mlv_obj_is_my_button(lv_obj_t *obj);

// 设置上方图标默认大小
extern void mlv_icon_button_set_top_icon_default_size(int32_t w, int32_t h);

// 应用为图标按钮
// btn: [in] 按钮控件
// pos: [in] 图标位置
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx) (=NULL, 不创建图标)
// text: [in] 文本 (=NULL, 暂不设置)
void mlv_icon_button_apply(lv_obj_t *btn, mlv_btn_icon_pos_e pos, const void *icon, const char *text);

// 创建图标按钮
// parent: [in] 父控件
// pos: [in] 图标位置
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx) (=NULL, 不创建图标)
// text: [in] 文本 (=NULL, 暂不设置)
// return: 控制句柄
extern lv_obj_t *mlv_icon_button_create(lv_obj_t *parent, mlv_btn_icon_pos_e pos, const void *icon, const char *text);

// 创建常规按钮
#define mlv_button_create(parent, text) mlv_icon_button_create(parent, MLV_BTN_ICON_AT_LEFT, NULL, text)

// 设置用户数据 (通过监听 LV_EVENT_DELETE 回调释放)
// obj: [in] 控制句柄
// user_data: [in] 用户数据
// return: 执行结果
extern esp_err_t mlv_button_set_user_data(lv_obj_t *obj, void *user_data);

// 获取用户数据
extern void *mlv_button_get_user_data(lv_obj_t *obj);

// 内部图标的控制句柄
// obj: [in] 控制句柄
extern lv_obj_t *mlv_icon_button_get_icon(lv_obj_t *obj);

// 内部标签的控制句柄
// obj: [in] 控制句柄
extern lv_obj_t *mlv_icon_button_get_label(lv_obj_t *obj);

// 更新图标
extern esp_err_t mlv_icon_button_set_icon(lv_obj_t *obj, const void *icon);

// 更新标签文本
#define mlv_button_set_text(obj, text) lv_label_set_text(mlv_icon_button_get_label(obj), text)
#define mlv_button_set_text_fmt(obj, fmt, ...) lv_label_set_text_fmt(mlv_icon_button_get_label(obj), fmt, ##__VA_ARGS__)

// 获取文本
#define mlv_button_get_text(obj) lv_label_get_text(mlv_icon_button_get_label(obj))

#endif // _MLV_OBJ_BUTTON_H_
