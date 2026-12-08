/** @file io_mqtt.h @brief MQTT 客户端配置、连接、发布、订阅及回调接口。 */
#ifndef _IO_MQTT_H_
#define _IO_MQTT_H_

//------------------------------------说明------------------------------------
// esp32 mqtt 客户端封装 (可独立导入组件)
// 通过 io_mqtt_cfg_t 配置代理/身份凭证/遗嘱消息 (不再使用 Kconfig)
//
// 使用方法:
//   1. io_mqtt_cfg_t cfg = IO_MQTT_CFG_DEFAULT();
//   2. io_mqtt_init(&cfg) 初始化 (只初始化, 未启动连接)
//   3. io_mqtt_subscribe(...) 注册订阅 (允许未连接前调用, 连接成功后自动订阅)
//   4. io_mqtt_start(true) 启动并等待连接完成
//   5. io_mqtt_publish(...) 发布消息
//   6. io_mqtt_stop() 关闭 (自动发送下线通知)
//
// 主题格式: 设备类型 / 设备id / 消息类型

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "mqtt_client.h"

//------------------------------------枚举------------------------------------
// 消息质量
typedef enum
{
    IO_MQTT_QOS_0_ALLOW_LOST = 0,  // 最多传送一次 (可能丢失)
    IO_MQTT_QOS_1_ALLOW_REPEAT,    // 至少传送一次 (可能重复)
    IO_MQTT_QOS_2_MUST_RECV_ONCE,  // 只传送一次 (最可靠, 开销高)
} io_mqtt_qos_e;

// 配置
typedef enum
{
    IO_MQTT_TOPIC_LEN_MAX = 128, // 主题最大长度
    IO_MQTT_BUFFER_SIZE = 1024,  // 发送/接收缓存区大小
    IO_MQTT_WAIT_TIME_MS_MAX = 5000, // 等待连接/断连完成时间
} io_mqtt_settings_e;

// 回调事件
typedef enum
{
    IO_MQTT_CB_CONNECT = 0, // 连接
    IO_MQTT_CB_DISCONNECT,  // 断连
    IO_MQTT_CB_TOTAL,
} io_mqtt_cb_event_e;

//------------------------------------结构体------------------------------------
// 配置 (运行时, 替代原 Kconfig)
typedef struct
{
    char broker_uri[128];     // 代理地址 (mqtt://ip:port)
    char device_type[32];     // 设备类型 (= 主题第一级, 也是默认用户名)
    char username[32];        // 用户名
    char password[64];        // 密码
    char lwt_msg_type[32];    // 遗嘱消息的消息类型
    char lwt_msg[128];        // 遗嘱消息内容
} io_mqtt_cfg_t;

// 默认配置
#define IO_MQTT_CFG_DEFAULT()                       \
    {                                               \
        .broker_uri = "mqtt://127.0.0.1:8888",      \
        .device_type = "esp32",                     \
        .username = "esp32",                        \
        .password = "esp32_pswd",                   \
        .lwt_msg_type = "status",                   \
        .lwt_msg = "{\"online\":false}",            \
    }

// 订阅回调数据
typedef struct
{
    const char *data; // 数据
    int data_len;     // 数据长度
} io_mqtt_sub_cb_edata_t;

// 订阅回调函数
// edata: [in] 回调数据
// usr_data: [in] 回传用户参数
typedef void (*io_mqtt_sub_cb_t)(io_mqtt_sub_cb_edata_t *edata, void *usr_data);

// 订阅链表节点
typedef struct
{
    io_mqtt_qos_e qos;                // 消息质量
    io_mqtt_sub_cb_t func;            // 回调函数
    void *usr_data;                   // 用户数据
    char topic[IO_MQTT_TOPIC_LEN_MAX]; // 主题
} io_mqtt_sub_node_t;

// 事件回调函数
// event: [in] 事件
// usr_data: [in] 回传用户参数
typedef void (*io_mqtt_event_cb_t)(io_mqtt_cb_event_e event, void *usr_data);

// 事件回调
typedef struct
{
    io_mqtt_event_cb_t func; // 回调函数
    void *usr_data;          // 用户数据
} io_mqtt_cb_cfg_t;

//------------------------------------函数------------------------------------
// 获取设备id (由 mac 地址后 3 byte 生成)
// return: 设备id字串
extern const char *io_mqtt_client_id(void);

// 初始化 (配置代理/身份凭证/会话/遗嘱消息, 并注册事件; 只初始化, 未启动连接)
// cfg: [in] 配置 (=NULL, 使用默认配置)
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_init(const io_mqtt_cfg_t *cfg);

// 启动 (自动连接、发送上线通知、恢复订阅)
// wait_done: [in] =true, 等待连接完成
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_start(bool wait_done);

// 关闭 (自动发送下线通知)
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_stop(void);

// 重连
// wait_done: [in] =true, 等待连接完成
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_reconnect(bool wait_done);

// 断连
// wait_done: [in] =true, 等待断连完成
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_disconnect(bool wait_done);

// 是否已连接
// return: =true, 已连接
extern bool io_mqtt_is_connected(void);

// 发布消息 (完整主题)
// topic: [in] 消息主题
// msg: [in] 消息
// qos: [in] 消息质量 (0-2)
// retain: [in] =true, 保留
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_complete_publish(const char *topic, const char *msg, io_mqtt_qos_e qos, bool retain);

// 发布消息 (简化: 消息类型, 自动构造完整主题)
// msg_type: [in] 消息类型
// msg: [in] 消息
// qos: [in] 消息质量 (0-2)
// retain: [in] =true, 保留
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_publish(const char *msg_type, const char *msg, io_mqtt_qos_e qos, bool retain);

// 调试 (格式化后发布到 "debug" 消息类型)
// fmt: [in] 格式化字符串
// ...: [in] 可变参数
extern void io_mqtt_publish_debug(const char *fmt, ...);

// 订阅主题 (完整主题) (允许未连接到代理前调用)
// topic: [in] 主题 (最大 IO_MQTT_TOPIC_LEN_MAX)
// qos: [in] 消息质量 (0-2)
// cb_func: [in] 回调函数
// usr_data: [in] 用户数据
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_complete_subscribe(const char *topic, io_mqtt_qos_e qos, io_mqtt_sub_cb_t cb_func, void *usr_data);

// 订阅主题 (简化: 消息类型, 自动构造完整主题)
// msg_type: [in] 消息类型
// qos: [in] 消息质量 (0-2)
// cb_func: [in] 回调函数
// usr_data: [in] 用户数据
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_subscribe(const char *msg_type, io_mqtt_qos_e qos, io_mqtt_sub_cb_t cb_func, void *usr_data);

// 退订主题 (完整主题)
// topic: [in] 主题
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_complete_unsubscribe(const char *topic);

// 退订主题 (简化: 消息类型, 自动构造完整主题)
// msg_type: [in] 消息类型
// return: =ESP_OK, 执行成功
extern esp_err_t io_mqtt_unsubscribe(const char *msg_type);

// 注册回调函数
// event: [in] 事件
// cb_func: [in] 回调函数
// usr_data: [in] 回传用户参数
extern void io_mqtt_register_handler(io_mqtt_cb_event_e event, io_mqtt_event_cb_t cb_func, void *usr_data);

// 取消注册回调函数
// event: [in] 事件
extern void io_mqtt_unregister_handler(io_mqtt_cb_event_e event);

#endif //_IO_MQTT_H_
