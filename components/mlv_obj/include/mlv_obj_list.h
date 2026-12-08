/** @file mlv_obj_list.h @brief LVGL 列表控件、列表项和等待状态接口。 */
#ifndef _MLV_UI_LIST_H_
#define _MLV_UI_LIST_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义 列表

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"
#include "mlv_obj_icon.h"
#include "mlv_obj_label.h"
#include "mlv_obj_button.h"
#include <stdarg.h>

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 标记
typedef enum
{
    MLV_LIST_ONLY_MSG = 0,                    // 消息列表
    MLV_LIST_FLAG_REMAIN_ICON_SPACE = BIT(0), // 保留图标空间
    MLV_LIST_FLAG_CLICKABLE = BIT(1),         // 可点击 (选中会有聚焦样式)
    MLV_LIST_LONG_MODE_WRAP = BIT(2),         // 超宽自动换行
} mlv_list_flag_e;

// 等待结果
typedef enum
{
    MLV_LIST_WAIT_PASS,  // 成功
    MLV_LIST_WAIT_FAIL,  // 失败
    MLV_LIST_WAIT_CLEAR, // 清空
    MLV_LIST_WAIT_RET_TOTAL,
    MLV_LIST_WAIT_DEFAULT = MLV_LIST_WAIT_PASS,
} mlv_list_wait_result_e;

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 检查
extern bool mlv_obj_is_my_list(lv_obj_t *obj);

// 创建列表 (本质为列容器)
// parent: [in] 父窗口
// flag: [in] 标记 (mlv_list_flag_e)
extern lv_obj_t *mlv_list_create(lv_obj_t *parent, uint8_t flag);

// 设置用户数据 (通过监听 LV_EVENT_DELETE 回调释放)
// obj: [in] 控制句柄
// user_data: [in] 用户数据
// return: 执行结果
extern esp_err_t mlv_list_set_user_data(lv_obj_t *obj, void *user_data);

// 获取用户数据
extern void *mlv_list_get_user_data(lv_obj_t *obj);

// 清空
#define mlv_list_clean(obj) lv_obj_clean(obj)

// 获取列表项数
// obj: [in] 控制句柄
// inner_type: [in] =true, 只针对 mlv_list_append 创建的项
// return: 列表项数 (>=0, 执行成功; <0, 执行失败)
extern int mlv_list_get_size(lv_obj_t *obj, bool inner_type);

// 获取列表项
// obj: [in] 控制句柄
// inner_type: [in] =true, 只针对 mlv_list_append 创建的项
extern lv_obj_t *mlv_list_get_item(lv_obj_t *obj, uint32_t idx, bool inner_type);

// 追加信息
// obj: [in] 控制句柄
// icon: [in] 图标
// text: [in] 文本 (=NULL, 暂不设置)
// return: 行控件 (=NULL, 执行失败)
extern lv_obj_t *mlv_list_append(lv_obj_t *obj, const void *icon, const char *text, void *user_data);

// 更新信息 (设置 MLV_LIST_FLAG_CLICKABLE 使用)
#define mlv_list_item_set_text(obj, text) mlv_button_set_text(obj, text)
#define mlv_list_item_set_text_fmt(obj, fmt, ...) mlv_button_set_text_fmt(obj, fmt, ##__VA_ARGS__)

// 获取文本
#define mlv_list_item_get_text(obj) mlv_button_get_text(obj)

// 设置列表项的用户数据 (通过监听 LV_EVENT_DELETE 回调释放)
// obj: [in] 控制句柄
// user_data: [in] 用户数据
// return: 执行结果
extern esp_err_t mlv_list_item_set_user_data(lv_obj_t *item, void *usr_data);

// 获取列表项的用户数据
extern void *mlv_list_item_get_user_data(lv_obj_t *item);

// 追加等待信息
// obj: [in] 控制句柄
// text: [in] 文本 (=NULL, 暂不设置)
// return: 行控件 (=NULL, 执行失败)
#define mlv_list_append_wait(obj, text) mlv_list_append(obj, MLV_SYMBOL_SPINNER, text)

// 设置等待结果
// ret: [in] 结果
// return: 执行结果
extern esp_err_t mlv_list_set_wait_result(lv_obj_t *obj, mlv_list_wait_result_e ret);

#endif //_MLV_UI_LIST_H_
