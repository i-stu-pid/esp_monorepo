/** @file mlv_obj_label.h @brief LVGL 文本标签和图标标签创建/更新接口。 */
#ifndef _MLV_OBJ_LABEL_H_
#define _MLV_OBJ_LABEL_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义标签接口

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------基础------------------------------------
// 检查类型
#define mlv_obj_is_lv_label(obj) lv_obj_check_type(obj, &lv_label_class)
extern bool mlv_obj_is_my_label(lv_obj_t *obj);

// 创建常规标签
// parent: [in] 父控件
// text: [in] 文本 (=NULL, 暂不设置)
// return: 控制句柄
extern lv_obj_t *mlv_label_create(lv_obj_t *parent, const char *text);

// 创建带图标的标签 (本质为行容器)
// parent: [in] 父控件
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx) (=NULL, 不创建图标)
// text: [in] 文本 (=NULL, 暂不设置)
// return: 控制句柄
extern lv_obj_t *mlv_icon_label_create(lv_obj_t *parent, const void *icon, const char *text);

// 设置用户数据 (通过监听 LV_EVENT_DELETE 回调释放)
// obj: [in] 控制句柄
// user_data: [in] 用户数据
// return: 执行结果
extern esp_err_t mlv_label_set_user_data(lv_obj_t *obj, void *user_data);

// 获取用户数据
extern void *mlv_label_get_user_data(lv_obj_t *obj);

// 内部图标的控制句柄
// obj: [in] 控制句柄
extern lv_obj_t *mlv_icon_label_get_icon(lv_obj_t *obj);

// 内部标签的控制句柄
// obj: [in] 控制句柄
extern lv_obj_t *mlv_icon_label_get_label(lv_obj_t *obj);

// 更新图标
// obj: [in] 控制句柄
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx)
// return: 执行结果
extern esp_err_t mlv_icon_label_set_icon(lv_obj_t *obj, const void *icon);

// 更新标签文本
#define mlv_label_set_text(obj, text) lv_label_set_text(mlv_icon_label_get_label(obj), text)
#define mlv_label_set_text_fmt(obj, fmt, ...) lv_label_set_text_fmt(mlv_icon_label_get_label(obj), fmt, ##__VA_ARGS__)

// 获取文本
#define mlv_label_get_text(obj) lv_label_get_text(mlv_icon_label_get_label(obj))

// 设置超宽模式
#define mlv_label_set_long_mode(obj, long_mode) lv_label_set_long_mode(mlv_icon_label_get_label(obj), long_mode)

#endif // _MLV_OBJ_LABEL_H_
