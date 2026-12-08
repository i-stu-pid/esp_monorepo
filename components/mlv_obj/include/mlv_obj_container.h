/** @file mlv_obj_container.h @brief LVGL Flex 容器创建及对齐配置接口。 */
#ifndef _MLV_OBJ_CONTAINER_H_
#define _MLV_OBJ_CONTAINER_H_

//------------------------------------说明------------------------------------
// lvgl库 自定义 容器

//------------------------------------使能------------------------------------

//------------------------------------引用------------------------------------
#include "mlv_obj_base.h"

//------------------------------------修改------------------------------------

//------------------------------------控件------------------------------------

//------------------------------------分组框------------------------------------
// 外边距
#define MLV_BOX_MARGIN (2)
// 内边距
#define MLV_BOX_PAD (2)
// 行间距
#define MLV_ROW_GAP (2)
// 列间距
#define MLV_COL_GAP (1)

//------------------------------------枚举------------------------------------
// 容器类型
typedef enum
{
    MLV_CONTAINER_LIST = 0,           // 列表 (多行)
    MLV_CONTAINER_ROW = BIT(0),       // 单行
    MLV_CONTAINER_BORDER = BIT(1),    // 边框
    MLV_CONTAINER_AUTO_SIZE = BIT(2), // 自动大小 (否则满宽)
} mlv_container_type_e;

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------基础------------------------------------
// 创建容器
// parent: [in] 父控件
// type: [in] 类型 (mlv_container_type_e)
// space: [in] 行间距 / 列间距
extern lv_obj_t *mlv_container_create(lv_obj_t *parent, uint8_t type, uint8_t space);

// 设置对齐方式
// obj: [in] 容器
// hor: [in] 水平方向对齐方式
extern void mlv_container_set_flex_align(lv_obj_t *obj, mlv_dir_flags_e hor);

#endif // _MLV_OBJ_CONTAINER_H_
