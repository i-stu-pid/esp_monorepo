/** @file mlv_obj_screen.h @brief LVGL 屏幕创建及 header/body/footer 容器访问接口。 */
#ifndef _MLV_OBJ_SCREEN_H_
#define _MLV_OBJ_SCREEN_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义 屏幕

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"

//------------------------------------枚举------------------------------------
// 控制句柄类型
typedef enum
{
    MLV_SCREEN_HANDLE_HEADER = 0, // 头部容器
    MLV_SCREEN_HANDLE_BODY,       // 内容容器
    MLV_SCREEN_HANDLE_FOOTER,     // 尾部容器
} mlv_screen_handle_type_e;

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------基础------------------------------------
// 检查是否为自定义屏幕
extern bool mlv_obj_is_my_screen(lv_obj_t *obj);

// 创建屏幕
// event_cb: [in] 事件回调 (LV_EVENT_SCREEN_LOADED | LV_EVENT_SCREEN_UNLOADED | LV_EVENT_DELETE)
// user_data: [in] 用户数据 (通过 LV_EVENT_DELETE 回调释放)
// return: 控制句柄
extern lv_obj_t *mlv_screen_create(lv_event_cb_t event_cb, void *user_data);

// 获取用户数据
extern void *mlv_screen_get_user_data(lv_obj_t *obj);

// 获取控制句柄
extern lv_obj_t *mlv_screen_get_handle(lv_obj_t *obj, mlv_screen_handle_type_e type);

// 头部容器
#define mlv_screen_get_header(obj) mlv_screen_get_handle(obj, MLV_SCREEN_HANDLE_HEADER)

// 内容容器
#define mlv_screen_get_body(obj) mlv_screen_get_handle(obj, MLV_SCREEN_HANDLE_BODY)

// 尾部容器
#define mlv_screen_get_footer(obj) mlv_screen_get_handle(obj, MLV_SCREEN_HANDLE_FOOTER)

#endif // _MLV_OBJ_SCREEN_H_
