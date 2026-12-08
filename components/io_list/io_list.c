/** @file io_list.c @brief 实现双向链表节点管理、遍历、查找和反转。 */
//------------------------------------说明------------------------------------
// 通用双向链表操作 (带头尾指针 + 节点计数), 可独立导入组件
// 提供 增/删/查/遍历/反转/清空 等基础接口, 节点数据为 void* 由调用方管理
//
// 注意事项:
// - 非线程安全, 多任务访问需自行加锁
// - free_data 回调为 NULL 时不释放节点数据

//------------------------------------引用------------------------------------
#include "io_list.h"

#include <stdlib.h>

//------------------------------------声明------------------------------------
// 创建新节点
static io_list_node_t *create_node(void *data);

//------------------------------------函数------------------------------------
// 创建新节点
// data: [in] 用户数据指针
// return: 新节点指针; =NULL, 内存分配失败
static io_list_node_t *create_node(void *data)
{
    io_list_node_t *node = (io_list_node_t *)malloc(sizeof(io_list_node_t));
    if (!node)
    {
        return NULL;
    }
    node->data = data;
    node->prev = NULL;
    node->next = NULL;
    return node;
}

// 创建一个空链表
io_list_t *io_list_create(void)
{
    io_list_t *list = (io_list_t *)malloc(sizeof(io_list_t));
    if (!list)
    {
        return NULL;
    }
    list->head = NULL;
    list->tail = NULL;
    list->size = 0;
    return list;
}

// 销毁整个链表
void io_list_destroy(io_list_t *list, void (*free_data)(void *))
{
    if (!list)
    {
        return;
    }
    io_list_clear(list, free_data);
    free(list);
}

// 在链表头部插入数据
esp_err_t io_list_insert_head(io_list_t *list, void *data)
{
    if (!list)
    {
        return ESP_FAIL;
    }
    io_list_node_t *node = create_node(data);
    if (!node)
    {
        return ESP_FAIL;
    }

    if (list->head)
    {
        node->next = list->head;
        list->head->prev = node;
        list->head = node;
    }
    else
    {
        list->head = node;
        list->tail = node;
    }
    list->size++;
    return ESP_OK;
}

// 在链表尾部插入数据
esp_err_t io_list_append(io_list_t *list, void *data)
{
    if (!list)
    {
        return ESP_FAIL;
    }
    io_list_node_t *node = create_node(data);
    if (!node)
    {
        return ESP_FAIL;
    }

    if (list->tail)
    {
        node->prev = list->tail;
        list->tail->next = node;
        list->tail = node;
    }
    else
    {
        list->head = node;
        list->tail = node;
    }
    list->size++;
    return ESP_OK;
}

// 在指定位置（0-based）插入数据
esp_err_t io_list_insert_at(io_list_t *list, int index, void *data)
{
    if (!list || index < 0 || index > list->size)
    {
        return ESP_FAIL;
    }

    if (index == 0)
    {
        return io_list_insert_head(list, data);
    }
    if (index == list->size)
    {
        return io_list_append(list, data);
    }

    // 在中间插入：找到当前索引处的节点（将在此节点之前插入）
    io_list_node_t *curr = list->head;
    for (int i = 0; i < index; i++)
    {
        curr = curr->next;
    }
    io_list_node_t *prev = curr->prev;

    io_list_node_t *node = create_node(data);
    if (!node)
    {
        return ESP_FAIL;
    }

    node->prev = prev;
    node->next = curr;
    prev->next = node;
    curr->prev = node;
    list->size++;
    return ESP_OK;
}

// 删除头节点并返回其数据
void *io_list_remove_head(io_list_t *list)
{
    if (!list || !list->head)
    {
        return NULL;
    }

    io_list_node_t *old_head = list->head;
    void *data = old_head->data;

    if (list->head == list->tail)
    {
        list->head = NULL;
        list->tail = NULL;
    }
    else
    {
        list->head = old_head->next;
        list->head->prev = NULL;
    }
    free(old_head);
    list->size--;
    return data;
}

// 删除尾节点并返回其数据
void *io_list_remove_tail(io_list_t *list)
{
    if (!list || !list->tail)
    {
        return NULL;
    }

    io_list_node_t *old_tail = list->tail;
    void *data = old_tail->data;

    if (list->head == list->tail)
    {
        list->head = NULL;
        list->tail = NULL;
    }
    else
    {
        list->tail = old_tail->prev;
        list->tail->next = NULL;
    }
    free(old_tail);
    list->size--;
    return data;
}

// 删除指定位置（0-based）的节点并返回其数据
void *io_list_remove_at(io_list_t *list, int index)
{
    if (!list || index < 0 || index >= list->size)
    {
        return NULL;
    }

    if (index == 0)
    {
        return io_list_remove_head(list);
    }
    if (index == list->size - 1)
    {
        return io_list_remove_tail(list);
    }

    io_list_node_t *curr = list->head;
    for (int i = 0; i < index; i++)
    {
        curr = curr->next;
    }
    io_list_node_t *prev = curr->prev;
    io_list_node_t *next = curr->next;

    prev->next = next;
    next->prev = prev;
    void *data = curr->data;
    free(curr);
    list->size--;
    return data;
}

// 删除当前节点 (已确认当前节点在链表中)
esp_err_t io_list_remove_curr(io_list_t *list, io_list_node_t *curr, void (*free_data)(void *))
{
    // 从链表中摘除 curr
    if (!curr->prev)
    {
        list->head = curr->next;
    }
    else
    {
        curr->prev->next = curr->next;
    }
    if (!curr->next)
    {
        list->tail = curr->prev;
    }
    else
    {
        curr->next->prev = curr->prev;
    }

    void *data = curr->data;
    if (free_data)
    {
        free_data(data);
    }
    free(curr);
    list->size--;
    return ESP_OK;
}

// 根据数据内容删除第一个匹配的节点
esp_err_t io_list_remove_by_data(io_list_t *list, void *target, io_list_node_compare_t compare, void (*free_data)(void *))
{
    if (!list || !compare)
    {
        return ESP_FAIL;
    }

    io_list_node_t *curr = list->head;
    while (curr)
    {
        if (compare(curr->data, target) == 0)
        {
            return io_list_remove_curr(list, curr, free_data);
        }
        curr = curr->next;
    }
    return ESP_FAIL;
}

// 查找第一个匹配的数据
int io_list_find(io_list_t *list, const void *target, io_list_node_compare_t compare)
{
    if (!list || !compare)
    {
        return -1;
    }

    int index = 0;
    io_list_node_t *curr = list->head;
    while (curr)
    {
        if (compare(curr->data, target) == 0)
        {
            return index;
        }
        curr = curr->next;
        index += 1;
    }
    return -1;
}

// 获取指定位置（0-based）的数据（不删除节点）
void *io_list_get(io_list_t *list, int index)
{
    if (!list || index < 0 || index >= list->size)
    {
        return NULL;
    }

    io_list_node_t *curr = list->head;
    for (int i = 0; i < index; i++)
    {
        curr = curr->next;
    }
    return curr->data;
}

// 获取链表节点个数
int io_list_size(io_list_t *list)
{
    return list ? list->size : 0;
}

// 判断链表是否为空
bool io_list_is_empty(io_list_t *list)
{
    return (!list || list->size == 0);
}

// 遍历链表并对每个节点数据执行指定函数
void io_list_foreach(io_list_t *list, void (*func)(void *data))
{
    if (!list || !func)
    {
        return;
    }
    io_list_node_t *curr = list->head;
    while (curr)
    {
        func(curr->data);
        curr = curr->next;
    }
}

// 反转链表
void io_list_reverse(io_list_t *list)
{
    if (!list || list->size < 2)
    {
        return;
    }

    io_list_node_t *curr = list->head;
    io_list_node_t *temp = NULL;
    while (curr)
    {
        temp = curr->prev;
        curr->prev = curr->next;
        curr->next = temp;
        curr = curr->prev; // 移动到下一个节点（原next）
    }
    // 交换 head 和 tail
    temp = list->head;
    list->head = list->tail;
    list->tail = temp;
}

// 清空链表 (删除所有节点, free_data=NULL 时不释放数据)
void io_list_clear(io_list_t *list, void (*free_data)(void *))
{
    if (!list)
    {
        return;
    }
    io_list_node_t *curr = list->head;
    while (curr)
    {
        io_list_node_t *next = curr->next;
        void *data = curr->data;
        if (free_data)
        {
            free_data(data);
        }
        free(curr);
        curr = next;
    }
    list->head = NULL;
    list->tail = NULL;
    list->size = 0;
}
