/** @file io_list.h @brief 通用双向链表创建、修改、查找和遍历接口。 */
#ifndef _IO_LIST_H_
#define _IO_LIST_H_

//------------------------------------说明------------------------------------
// 通用双向链表操作 (带头尾指针 + 节点计数), 可独立导入组件
// 提供 增/删/查/遍历/反转/清空 等基础接口, 节点数据为 void* 由调用方管理
//
// 使用方法:
//   1. io_list_t *list = io_list_create();
//   2. io_list_append(list, data) / io_list_insert_head(list, data) 插入数据
//   3. io_list_find / io_list_get / io_list_foreach 查询遍历
//   4. io_list_clear(list, free_data) 清空, io_list_destroy(list, free_data) 销毁
//
// 注意事项:
// - 非线程安全, 多任务访问需自行加锁
// - 节点数据内存由调用方管理; free_data 回调为 NULL 时不释放数据

//------------------------------------引用------------------------------------
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

//------------------------------------结构体------------------------------------
// 链表节点结构（内部使用，不对外暴露）
typedef struct io_list_node_t
{
    void *data;                   // 指向用户数据的指针
    struct io_list_node_t *prev;  // 前驱节点
    struct io_list_node_t *next;  // 后继节点
} io_list_node_t;

// 链表主结构
typedef struct
{
    io_list_node_t *head; // 头节点
    io_list_node_t *tail; // 尾节点
    int size;             // 节点数量
} io_list_t;

// 比较函数
// node_data: [in] 构建的节点数据
// match_data: [in] 要匹配的数据
// return: =0, 相等; =else, 不等
typedef int (*io_list_node_compare_t)(const void *node_data, const void *match_data);

//------------------------------------函数------------------------------------
// 创建一个空链表
// return: 链表指针; =NULL, 失败
extern io_list_t *io_list_create(void);

// 销毁整个链表 (free_data=NULL 时不释放节点数据)
// list: [in] 链表指针
// free_data: [in] 可选回调, 用于释放每个节点数据; 传 NULL 不释放
extern void io_list_destroy(io_list_t *list, void (*free_data)(void *));

// 在链表头部插入数据
// list: [in] 链表指针
// data: [in] 用户数据指针（由调用者管理内存）
// return: =ESP_OK, 成功; =ESP_FAIL, 失败
extern esp_err_t io_list_insert_head(io_list_t *list, void *data);

// 在链表尾部插入数据
// list: [in] 链表指针
// data: [in] 用户数据指针
// return: =ESP_OK, 成功; =ESP_FAIL, 失败
extern esp_err_t io_list_append(io_list_t *list, void *data);

// 在指定位置（0-based）插入数据
// list: [in] 链表指针
// index: [in] 位置索引, 范围 [0, size], index==size 时等同尾插
// data: [in] 用户数据指针
// return: =ESP_OK, 成功; =ESP_FAIL, 失败
extern esp_err_t io_list_insert_at(io_list_t *list, int index, void *data);

// 删除头节点并返回其数据
// list: [in] 链表指针
// return: 被删除节点的数据指针; =NULL, 链表为空
extern void *io_list_remove_head(io_list_t *list);

// 删除尾节点并返回其数据
// list: [in] 链表指针
// return: 被删除节点的数据指针; =NULL, 链表为空
extern void *io_list_remove_tail(io_list_t *list);

// 删除指定位置（0-based）的节点并返回其数据
// list: [in] 链表指针
// index: [in] 位置索引, 范围 [0, size-1]
// return: 被删除节点的数据指针; =NULL, 索引无效
extern void *io_list_remove_at(io_list_t *list, int index);

// 删除当前节点 (已确认当前节点在链表中)
// list: [in] 链表指针
// curr: [in] 链表中要删除的节点
// free_data: [in] 可选回调, 用于释放被删除节点的用户数据; 传 NULL 不释放
// return: =ESP_OK, 成功删除
extern esp_err_t io_list_remove_curr(io_list_t *list, io_list_node_t *curr, void (*free_data)(void *));

// 根据数据内容删除第一个匹配的节点
// list: [in] 链表指针
// target: [in] 要匹配的目标数据指针
// compare: [in] 比较函数, 返回 0 表示相等
// free_data: [in] 可选回调; 传 NULL 不释放数据
// return: =ESP_OK, 成功删除; =ESP_FAIL, 未找到匹配节点
extern esp_err_t io_list_remove_by_data(io_list_t *list, void *target, io_list_node_compare_t compare, void (*free_data)(void *));

// 查找第一个匹配的数据
// list: [in] 链表指针
// target: [in] 要匹配的目标数据指针
// compare: [in] 比较函数, 返回 0 表示相等
// return: =-1, 查找失败; =else, 节点索引
extern int io_list_find(io_list_t *list, const void *target, io_list_node_compare_t compare);

// 获取指定位置（0-based）的数据（不删除节点）
// list: [in] 链表指针
// index: [in] 位置索引, 范围 [0, size-1]
// return: 数据指针; =NULL, 索引无效
extern void *io_list_get(io_list_t *list, int index);

// 获取链表节点个数
// list: [in] 链表指针
// return: 节点个数; =0, 链表为空或无效句柄
extern int io_list_size(io_list_t *list);

// 判断链表是否为空
// list: [in] 链表指针
// return: =true, 为空; =false, 非空
extern bool io_list_is_empty(io_list_t *list);

// 遍历链表并对每个节点数据执行指定函数
// list: [in] 链表指针
// func: [in] 回调函数, 接收数据指针
extern void io_list_foreach(io_list_t *list, void (*func)(void *data));

// 反转链表
// list: [in] 链表指针
extern void io_list_reverse(io_list_t *list);

// 清空链表 (删除所有节点, free_data=NULL 时不释放数据)
// list: [in] 链表指针
// free_data: [in] 可选回调; 传 NULL 不释放数据
extern void io_list_clear(io_list_t *list, void (*free_data)(void *));

#endif //_IO_LIST_H_
