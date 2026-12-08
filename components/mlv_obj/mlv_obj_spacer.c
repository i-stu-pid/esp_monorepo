/** @file mlv_obj_spacer.c @brief 实现固定尺寸和弹性占位控件。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义 占位弹簧
// 无实际作用, 仅用于占位

//------------------------------------引用------------------------------------
#include "mlv_obj_spacer.h"
#include "mlv_obj_container.h"

//------------------------------------宏定义------------------------------------
#define TAG "mlv_spacer"

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------

//------------------------------------函数------------------------------------
// 创建占位弹簧
lv_obj_t *mlv_spacer_create(lv_obj_t *parent, mlv_dir_flags_e dir, int size)
{
    int32_t w, h;
    if (dir == MLV_DIR_HOR)
    {
        w = size > 0 ? size : 5;
        h = LV_PCT(100);
    }
    else if (dir == MLV_DIR_VER)
    {
        w = LV_PCT(100);
        h = size > 0 ? size : 5;
    }
    else
    {
        ESP_LOGE(TAG, "spacer create fail: dir is no vaild (%d)", dir);
        return NULL;
    }

    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style(obj, NULL, LV_STATE_DEFAULT); // 移除样式
    lv_obj_set_size(obj, w, h);                       // 大小
    if (size <= 0)
        lv_obj_set_flex_grow(obj, 10); // 伸展

    return obj;
}

// 创建占位
lv_obj_t *mlv_spacer_create_size(lv_obj_t *parent, int32_t w, int32_t h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style(obj, NULL, LV_STATE_DEFAULT); // 移除样式
    lv_obj_set_size(obj, w, h);                       // 大小
    return obj;
}
