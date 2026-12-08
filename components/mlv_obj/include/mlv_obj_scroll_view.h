/** @file mlv_obj_scroll_view.h @brief LVGL 控件聚焦、可见性检查及滚动辅助接口。 */
#ifndef _MLV_OBJ_SCROLL_VIEW_H_
#define _MLV_OBJ_SCROLL_VIEW_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义滚动接口

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 滚动标记
typedef enum
{
    MLV_VER_SCROLL_TO_PREV = 0,
    MLV_VER_SCROLL_TO_NEXT,
    MLV_VER_SCROLL_TO_TOP,
    MLV_VER_SCROLL_TO_BOTTOM,
    MLV_VER_SCROLL_DIR_MARK = 0x03, // 方向
    MLV_VER_SCROLL_INC = BIT(0),    // =1, 向下; =0, 向上
    MLV_VER_SCROLL_FULL = BIT(4),   // =1, 全屏滚动; =0, 子项选择
    MLV_VER_SCROLL_LOOP = BIT(5),   // =1, 循环; =0, 限制边界
} mlv_ver_scroll_flags_e;

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------基础------------------------------------
// 检查 obj 是否在所有可滚动父级中完全显示
extern bool mlv_obj_is_fully_visible_all(lv_obj_t *obj);

// 递归精确滚动：使 obj 在所有可滚动父级中完全显示
extern void mlv_obj_scroll_to_view_fully(lv_obj_t *obj, lv_anim_enable_t anim_en);

// 滚动显示
// go_next: [in] =true, 下一个; =false, 上一个
// 注意: 使用前，需手动调用 lv_group_add_obj() 将控件添加到组中
extern void mlv_scroll_view(bool go_next);

// 滚动聚焦到下一个
#define mlv_scroll_view_focus_next() mlv_scroll_view(true)

// 滚动聚焦到上一个
#define mlv_scroll_view_focus_prev() mlv_scroll_view(false)

// 添加控件, 使得可滚动显示 (本质为添加到 lv_group)
extern void mlv_scroll_view_add_obj(lv_obj_t *obj);

// 聚焦到指定控件
extern void mlv_scroll_view_set_focus(lv_obj_t *obj);

// 当前聚焦控件
extern lv_obj_t *mlv_scroll_view_get_focused(void);

#endif // _MLV_OBJ_SCROLL_VIEW_H_
