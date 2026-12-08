/** @file mlv_obj_container.c @brief 实现 LVGL Flex 容器创建和对齐配置。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义 容器

//------------------------------------引用------------------------------------
#include "mlv_obj_container.h"

//------------------------------------宏定义------------------------------------
#define TAG "mlv_container"

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------

//------------------------------------函数------------------------------------
// 创建容器
lv_obj_t *mlv_container_create(lv_obj_t *parent, uint8_t type, uint8_t space)
{
    lv_obj_t *obj = lv_obj_create(parent);

    if (!(type & MLV_CONTAINER_BORDER))
        lv_obj_remove_style(obj, NULL, LV_STATE_DEFAULT); // 移除样式

    // 大小
    if (parent)
        lv_obj_set_size(obj, (type & MLV_CONTAINER_AUTO_SIZE) ? LV_SIZE_CONTENT : LV_PCT(100), LV_SIZE_CONTENT);
    else
        lv_obj_set_size(obj, lv_disp_get_hor_res(NULL), lv_disp_get_ver_res(NULL));

    // 布局
    lv_obj_set_flex_flow(obj, (type & MLV_CONTAINER_ROW) ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN); // 布局
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);      // 对齐

    // 边距
    lv_obj_set_style_margin_all(obj, (type & MLV_CONTAINER_BORDER) ? MLV_BOX_MARGIN : 0, LV_STATE_DEFAULT); // 外边距
    lv_obj_set_style_pad_all(obj, (type & MLV_CONTAINER_BORDER) ? MLV_BOX_PAD : 0, LV_STATE_DEFAULT);       // 内边距

    // 间距
    if (type & MLV_CONTAINER_ROW)
        lv_obj_set_style_pad_column(obj, space, LV_STATE_DEFAULT); // 列间距
    else
        lv_obj_set_style_pad_row(obj, space, LV_STATE_DEFAULT); // 行间距

#if 0
    // 边框
    lv_obj_set_style_border_width(obj, 1, LV_STATE_DEFAULT);                  // 宽度
    lv_obj_set_style_border_side(obj, LV_BORDER_SIDE_FULL, LV_STATE_DEFAULT); // 边线
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, LV_STATE_DEFAULT);         // 透明度
#endif
    return obj;
}

// 设置对齐方式
void mlv_container_set_flex_align(lv_obj_t *obj, mlv_dir_flags_e hor)
{
    // 布局
    lv_flex_flow_t flow = lv_obj_get_style_flex_flow(obj, LV_STATE_DEFAULT);

    // 对齐
    if (hor & MLV_DIR_LEFT)
    {
        if (flow & LV_FLEX_FLOW_COLUMN)
            lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        else
            lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    else if (hor & MLV_DIR_RIGHT)
    {
        if (flow & LV_FLEX_FLOW_COLUMN)
            lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        else
            lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    }
    else
    {
        lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    }
}
