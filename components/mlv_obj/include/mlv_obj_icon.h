/** @file mlv_obj_icon.h @brief LVGL 图标控件创建、样式更新及用户数据接口。 */
#ifndef _MLV_OBJ_ICON_H_
#define _MLV_OBJ_ICON_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义图标接口

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------
// 自定义图标
extern const char *MLV_SYMBOL_SPINNER; // 环形加载器
extern const char *MLV_SYMBOL_SPACER;  // 空白占位

//------------------------------------基础------------------------------------
// 检查类型
extern bool mlv_obj_is_my_icon(lv_obj_t *obj);

// 创建图标
// parent: [in] 父控件
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx)
// w: [in] 宽度 (=0, 默认值)
// h: [in] 高度 (=0, 默认值)
// return: 控制句柄
extern lv_obj_t *mlv_icon_create_with_size(lv_obj_t *parent, const void *icon, int32_t w, int32_t h);
#define mlv_icon_create(parent, icon) mlv_icon_create_with_size(parent, icon, 0, 0)

// 设置用户数据 (通过监听 LV_EVENT_DELETE 回调释放)
// obj: [in] 控制句柄
// user_data: [in] 用户数据
// return: 执行结果
extern esp_err_t mlv_icon_set_user_data(lv_obj_t *obj, void *user_data);

// 获取用户数据
extern void *mlv_icon_get_user_data(lv_obj_t *obj);

// 设置图标
// obj: [in] 控制句柄
// icon: [in] 图标 (MLV_SYMBOL_xx 或 LV_SYMBOL_xx)
// w: [in] 宽度 (=0, 默认值)
// h: [in] 高度 (=0, 默认值)
// return: 执行结果
extern esp_err_t mlv_icon_set_with_size(lv_obj_t *m_icon_obj, const void *icon, int32_t w, int32_t h);
#define mlv_icon_set(obj, icon) mlv_icon_set_with_size(obj, icon, 0, 0)

#endif // _MLV_OBJ_ICON_H_
