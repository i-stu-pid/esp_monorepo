# io_list

## 功能
通用双向链表 (带头尾指针 + 节点计数) 工具组件，可独立导入。
提供节点增删 (头/尾/指定位置)、按数据查找删除、遍历、反转、清空等基础接口。
节点数据以 `void *` 存储，由调用方管理内存。

## 如何使用
```c
#include "io_list.h"

int my_cmp(const void *node_data, const void *match_data)
{
    return *(const int *)node_data - *(const int *)match_data;
}

io_list_t *list = io_list_create();
int a = 1, b = 2;
io_list_append(list, &a);
io_list_insert_head(list, &b);

void *data = io_list_get(list, 0);
int idx = io_list_find(list, &a, my_cmp);

io_list_clear(list, NULL);   // 清空 (数据由调用方管理, 不释放)
io_list_destroy(list, NULL); // 销毁链表
```

## 注意事项
- 非线程安全，多任务并发访问需自行加锁。
- 节点数据内存由调用方管理；`free_data` 回调为 NULL 时**不释放**数据，传入回调时才用它释放。
- `io_list_insert_at` 索引越界或内存不足时返回 `ESP_FAIL`。
- 比较函数以返回 0 表示相等；`io_list_remove_head/tail/at()` 返回被移除的数据指针且不会调用释放回调，调用方需自行决定是否释放数据。
- 链表只管理节点，不复制用户数据；节点指针不应在删除对应节点或销毁链表后继续使用。

## 依赖
- 无 (仅依赖标准库与 ESP-IDF `esp_err.h`)。

## 导入 (idf_component.yml)
```yaml
dependencies:
  io_list:
    git: https://github.com/i-stu-pid/esp_monorepo.git
    path: components/io_list
```

## 移植
- 纯 C 实现，不依赖特定芯片外设，移植到其他 RTOS/裸机平台无需修改。
