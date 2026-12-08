/** @file mlv_obj_scroll_view.c @brief 实现控件可见性检测、聚焦和滚动辅助。 */
//------------------------------------说明------------------------------------
// lvgl库 自定义滚动接口

//------------------------------------引用------------------------------------
#include "mlv_obj_scroll_view.h"
#include "mlv_obj_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------声明------------------------------------

//------------------------------------函数------------------------------------
// 判断 obj 是否在 parent 的可视内容区中完全显示（绝对坐标判断）
static bool mlv_obj_is_fully_visible_in_parent(lv_obj_t *obj, lv_obj_t *parent)
{
    lv_area_t obj_area, content_area;

    lv_obj_get_coords(obj, &obj_area);
    lv_obj_get_content_coords(parent, &content_area);

    return (obj_area.x1 >= content_area.x1) &&
           (obj_area.y1 >= content_area.y1) &&
           (obj_area.x2 <= content_area.x2) &&
           (obj_area.y2 <= content_area.y2);
}

// 检查 obj 是否在所有可滚动父级中完全显示
bool mlv_obj_is_fully_visible_all(lv_obj_t *obj)
{
    if (!lv_obj_is_visible(obj))
        return false;

    lv_obj_t *parent = lv_obj_get_parent(obj);
    while (parent)
    {
        if (lv_obj_get_scroll_dir(parent) != LV_DIR_NONE)
        {
            if (!mlv_obj_is_fully_visible_in_parent(obj, parent))
                return false;
        }
        parent = lv_obj_get_parent(parent);
    }
    return true;
}

// 滚动 parent，使 child 在 parent 内容区中完全显示
static void mlv_scroll_parent_to_show_child_fully(lv_obj_t *parent, lv_obj_t *child, lv_anim_enable_t anim_en)
{
    lv_area_t child_area, content_area;
    lv_obj_get_coords(child, &child_area);
    lv_obj_get_content_coords(parent, &content_area);

    lv_coord_t scroll_x = lv_obj_get_scroll_x(parent);
    lv_coord_t scroll_y = lv_obj_get_scroll_y(parent);

    // child 在 parent 内容坐标系中的位置（未滚动）
    lv_coord_t child_x = child_area.x1 - content_area.x1 + scroll_x;
    lv_coord_t child_y = child_area.y1 - content_area.y1 + scroll_y;

    lv_coord_t child_w = lv_area_get_width(&child_area);
    lv_coord_t child_h = lv_area_get_height(&child_area);
    lv_coord_t content_w = lv_area_get_width(&content_area);
    lv_coord_t content_h = lv_area_get_height(&content_area);

    lv_coord_t new_x = scroll_x;
    lv_coord_t new_y = scroll_y;

    // X 方向
    if (child_w <= content_w)
    {
        lv_coord_t min_x = child_x + child_w - content_w; // 右边界刚好可见
        lv_coord_t max_x = child_x;                       // 左边界刚好可见
        if (scroll_x < min_x)
            new_x = min_x;
        else if (scroll_x > max_x)
            new_x = max_x;
    }
    else
    {
        new_x = child_x; // 对象比可视区大，至少对齐左边
    }

    // Y 方向
    if (child_h <= content_h)
    {
        lv_coord_t min_y = child_y + child_h - content_h; // 下边界刚好可见
        lv_coord_t max_y = child_y;                       // 上边界刚好可见
        if (scroll_y < min_y)
            new_y = min_y;
        else if (scroll_y > max_y)
            new_y = max_y;
    }
    else
    {
        new_y = child_y;
    }

    // 仅钳制到非负，上限交给 lv_obj_scroll_to 内部处理
    if (new_x < 0)
        new_x = 0;
    if (new_y < 0)
        new_y = 0;

    lv_obj_scroll_to(parent, new_x, new_y, anim_en);
}

// 递归精确滚动：使 obj 在所有可滚动父级中完全显示
void mlv_obj_scroll_to_view_fully(lv_obj_t *obj, lv_anim_enable_t anim_en)
{
    if (!obj)
        return;

    lv_obj_t *parent = lv_obj_get_parent(obj);

    while (parent)
    {
        if (lv_obj_get_scroll_dir(parent) != LV_DIR_NONE)
        {
            if (!mlv_obj_is_fully_visible_in_parent(obj, parent))
            {
                mlv_scroll_parent_to_show_child_fully(parent, obj, anim_en);
            }
        }
        parent = lv_obj_get_parent(parent);
    }
}

// 滚动显示
void mlv_scroll_view(bool go_next)
{
    // 控制组
    lv_group_t *group = lv_group_get_default();
    lv_group_set_editing(group, false); // 导航模式

    // 当前焦点 (可能为 NULL, 即界面刚加载完尚未聚焦任何对象)
    lv_obj_t *start = lv_group_get_focused(group);

    // 遍历: 首次(start==NULL)时也要至少推进一次, 否则循环条件 curr!=start 直接为假导致不聚焦
    lv_obj_t *curr = start;
    uint32_t guard = 0;
    const uint32_t max_loop = lv_group_get_obj_count(group) + 1; // 最多遍历一轮
    do
    {
        // 聚焦控件
        if (go_next)
            lv_group_focus_next(group);
        else
            lv_group_focus_prev(group);
        curr = lv_group_get_focused(group);

        // 组已空, 无对象可聚焦
        if (!curr)
            return;

        // 可操作控件 (按钮等)
        if (lv_obj_is_group_def(curr)) //(lv_obj_has_flag(curr, LV_OBJ_FLAG_SCROLL_ON_FOCUS))
        {
            // 按键导航未经过 LVGL indev, 不会自动加 FOCUS_KEY, 这里手动补上以触发聚焦样式
            lv_obj_add_state(curr, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
            return;
        }
        // 未显示控件 (标签等)
        else if (!mlv_obj_is_fully_visible_all(curr))
        {
            mlv_obj_scroll_to_view_fully(curr, LV_ANIM_ON);
            return;
        }
    } while (curr != start && ++guard < max_loop);

    // 遍历一轮 (curr == start)
    // 待处理
}

// 添加控件, 使得可滚动显示
inline void mlv_scroll_view_add_obj(lv_obj_t *obj)
{
    lv_group_add_obj(lv_group_get_default(), obj);
}

// 聚焦到指定控件
inline void mlv_scroll_view_set_focus(lv_obj_t *obj)
{
    lv_group_focus_obj(obj);
}

// 当前聚焦控件
lv_obj_t *mlv_scroll_view_get_focused(void)
{
    return lv_group_get_focused(lv_group_get_default());
}
