# mlv_obj

基于 LVGL 9 的轻量控件与布局辅助组件。组件不负责显示屏、触摸输入或 LVGL 任务初始化；这些由应用和 `esp_lvgl_adapter` 提供。

## 功能

- 统一主题、字体、颜色、边框及 LVGL 互斥锁辅助函数。
- 提供屏幕头部/内容/尾部容器、弹性/固定占位控件和 Flex 容器。
- 封装普通/图标标签、普通/图标按钮、图标和可附加等待状态的列表。
- 提供聚焦控件的滚动辅助函数；通过 `mlv_obj.h` 可一次包含所有公共控件头文件。

## 使用

```c
#include "mlv_obj.h"

mlv_set_default_theme(NULL, NULL, NULL);
mlv_obj_set_font(&lv_font_montserrat_24,
                 &lv_font_montserrat_16,
                 &lv_font_montserrat_12);

lv_obj_t *screen = mlv_screen_create(NULL, NULL);
lv_obj_t *body = mlv_screen_get_body(screen);
lv_obj_t *label = mlv_icon_label_create(body, NULL, "Ready");
mlv_label_set_text(label, "Connected");
```

需先完成 LVGL、显示设备和 `esp_lvgl_adapter` 的初始化，再创建控件。应用应遵守适配器的 LVGL 锁约定；在非 LVGL 线程访问对象前使用 `mlv_take_mutex()`/`mlv_give_mutex()`，并确保所有成功加锁路径都释放锁。

## 头文件与接口分组

| 头文件 | 内容 |
|---|---|
| `mlv_obj.h` | 汇总公共接口 |
| `mlv_obj_base.h` | 主题、字体、方向标志、基础样式与互斥锁 |
| `mlv_obj_screen.h` | 页面及 header/body/footer 容器 |
| `mlv_obj_container.h` | Flex 容器 |
| `mlv_obj_spacer.h` | 弹性或固定尺寸占位 |
| `mlv_obj_icon.h` | 图标控件和用户数据 |
| `mlv_obj_label.h` | 文本/图标标签 |
| `mlv_obj_button.h` | 按钮、图标按钮和按钮用户数据 |
| `mlv_obj_list.h` | 列表项、可点击项及等待状态 |
| `mlv_obj_scroll_view.h` | 控件聚焦、可见性检查和滚动 |

## 移植与依赖

- 通过 ESP-IDF Component Manager 引入 `mlv_obj` 时，需同时解析其 manifest 声明的 `lvgl/lvgl` 和 `espressif/esp_lvgl_adapter` 依赖；本组件面向 LVGL 9。
- 移植到其他显示栈或 RTOS 时，替换 `esp_lvgl_adapter` 的锁接入，并确认 LVGL API 版本兼容。
- 字体需要由应用编译进 LVGL 并传入；`mlv_obj_set_font()` 只影响本组件控件，不会修改 LVGL 全局默认字体。

## 注意事项

- LVGL 对象的生命周期归 LVGL 父子对象树管理；删除父屏幕/容器会删除其子对象。
- 部分控件的 `set_user_data` 接口约定会在对象删除事件中释放传入数据；传入前应确认具体函数的所有权语义，避免重复释放或传入静态内存。
- `mlv_obj_scroll_view_add_obj()` 的控件应加入 LVGL group；输入设备和 group 的创建仍由应用负责。
- `mlv_obj.h` 是便捷聚合头，应用也可按需仅包含具体控件头文件。
