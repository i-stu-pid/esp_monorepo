/** @file io_mqtt.c @brief 实现 MQTT 客户端生命周期、主题构造及事件分发。 */
//------------------------------------说明------------------------------------
// esp32 mqtt 客户端封装 (可独立导入组件)
// 通过 io_mqtt_cfg_t 配置代理/身份凭证/遗嘱消息 (不再使用 Kconfig)
//
// 主题格式: 设备类型 / 设备id / 消息类型

//------------------------------------引用------------------------------------
#include "io_mqtt.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

#include "io_list.h"

//------------------------------------宏定义------------------------------------
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

// 设备id长度
#define CLIENT_ID_STR_LEN_MAX (32)

//------------------------------------枚举------------------------------------
// 事件组标记
typedef enum
{
    IO_MQTT_EG_START = (1UL << 0),
    IO_MQTT_EG_CONNECT = (1UL << 1),
    IO_MQTT_EG_DISCONNECT = (1UL << 2),
} io_mqtt_event_group_bits_e;

//------------------------------------全局变量------------------------------------
// 组件标记
static const char *TAG = "io_mqtt";
// 运行参数
static struct
{
    char topic[IO_MQTT_TOPIC_LEN_MAX];     // 临时主题缓冲 (build_topic)
    char client_id[CLIENT_ID_STR_LEN_MAX]; // 设备id (持久存储, 避免栈悬垂)
    char lwt_topic[IO_MQTT_TOPIC_LEN_MAX]; // 遗嘱消息主题 (独立缓冲)
    esp_mqtt_client_handle_t handle;       // 句柄
    esp_mqtt_client_config_t config;       // 配置
    EventGroupHandle_t eg;                 // 事件组
    io_list_t *p_sub_list;                 // 订阅链表 (io_mqtt_sub_node_t)
    io_mqtt_cb_cfg_t cb[IO_MQTT_CB_TOTAL]; // 事件回调
    io_mqtt_cfg_t cfg;                     // 运行时配置
} self = {0};

//------------------------------------声明------------------------------------
static int compare_subscribe_list_node(const void *node_data, const void *match_data);
static void event_handler(void *user_args, esp_event_base_t base, int32_t event_id, void *event_data);
static void receive_handler(esp_mqtt_event_handle_t event);
static bool recover_subscribe(void);

//------------------------------------事件组封装------------------------------------
static inline void eg_set(EventGroupHandle_t eg, uint32_t bits, bool en)
{
    if (en)
    {
        xEventGroupSetBits(eg, bits);
    }
    else
    {
        xEventGroupClearBits(eg, bits);
    }
}

static inline bool eg_all_set(EventGroupHandle_t eg, uint32_t bits)
{
    return (xEventGroupGetBits(eg) & bits) == bits;
}

static inline bool eg_wait_all(EventGroupHandle_t eg, uint32_t bits, int wait_ms)
{
    TickType_t ticks = (wait_ms < 0) ? portMAX_DELAY : pdMS_TO_TICKS(wait_ms);
    EventBits_t got = xEventGroupWaitBits(eg, bits, pdFALSE, pdTRUE, ticks);
    return (got & bits) == bits;
}

//------------------------------------函数------------------------------------
// 创建芯片id (取 mac 地址后 3 byte)
static void create_id_by_mac(char *id_string)
{
    memset(id_string, 0, CLIENT_ID_STR_LEN_MAX);
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(id_string, CLIENT_ID_STR_LEN_MAX, "ESP32_%02x%02X%02X", mac[3], mac[4], mac[5]);
}

// 标记连接 / 断连
static void eg_set_connect(bool connect)
{
    eg_set(self.eg, IO_MQTT_EG_CONNECT, connect);
    eg_set(self.eg, IO_MQTT_EG_DISCONNECT, !connect);
}

// 设备id
const char *io_mqtt_client_id(void)
{
    return self.config.credentials.client_id;
}

// 构造消息主题 (设备类型 + 设备id + 消息类型)
static const char *build_topic(const char *msg_type)
{
    snprintf(self.topic, sizeof(self.topic), "%s/%s/%s", self.cfg.device_type, io_mqtt_client_id(), msg_type);
    return self.topic;
}

// 初始化 (详见 .h)
esp_err_t io_mqtt_init(const io_mqtt_cfg_t *cfg)
{
    static const io_mqtt_cfg_t default_cfg = IO_MQTT_CFG_DEFAULT();
    self.cfg = cfg ? *cfg : default_cfg;

    // 事件组
    self.eg = xEventGroupCreate();
    if (!self.eg)
    {
        return ESP_ERR_NO_MEM;
    }
    eg_set_connect(false);

    // 订阅链表
    self.p_sub_list = io_list_create();
    if (!self.p_sub_list)
    {
        return ESP_ERR_NO_MEM;
    }

    // 设备id (持久存储)
    create_id_by_mac(self.client_id);

    // 代理 / 身份凭证 (指向持久缓冲)
    self.config.broker.address.uri = self.cfg.broker_uri;
    self.config.credentials.username = self.cfg.username;
    self.config.credentials.authentication.password = self.cfg.password;
    self.config.credentials.client_id = self.client_id;

    // 会话
    self.config.session.protocol_ver = MQTT_PROTOCOL_V_5;
    self.config.session.disable_clean_session = false;
    self.config.session.disable_keepalive = false;
    self.config.session.keepalive = 120;

    // 遗嘱消息 (独立缓冲, 避免与 build_topic 共享 self.topic)
    snprintf(self.lwt_topic, sizeof(self.lwt_topic), "%s/%s/%s", self.cfg.device_type, self.client_id, self.cfg.lwt_msg_type);
    self.config.session.last_will.topic = self.lwt_topic;
    self.config.session.last_will.msg = self.cfg.lwt_msg;
    self.config.session.last_will.msg_len = strlen(self.cfg.lwt_msg);
    self.config.session.last_will.qos = IO_MQTT_QOS_1_ALLOW_REPEAT;
    self.config.session.last_will.retain = true;
    ESP_LOGI(TAG, "set lwt topic: %s", self.config.session.last_will.topic);

    // 网络 (自动重连)
    self.config.network.disable_auto_reconnect = false;

    // 缓存
    self.config.buffer.size = IO_MQTT_BUFFER_SIZE;

    // 初始化
    self.handle = esp_mqtt_client_init(&(self.config));
    if (!self.handle)
    {
        return ESP_FAIL;
    }

    // 事件注册
    esp_mqtt_client_register_event(self.handle, ESP_EVENT_ANY_ID, event_handler, NULL);
    return ESP_OK;
}

// 是否已连接
bool io_mqtt_is_connected(void)
{
    return eg_all_set(self.eg, IO_MQTT_EG_CONNECT);
}

// 启动
esp_err_t io_mqtt_start(bool wait_done)
{
    ESP_LOGI(TAG, "start");
    if (eg_all_set(self.eg, IO_MQTT_EG_START))
    {
        ESP_LOGW(TAG, "already started");
        return ESP_OK;
    }
    esp_err_t ret = esp_mqtt_client_start(self.handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "mqtt start: %s", esp_err_to_name(ret));
        return ret;
    }
    eg_set(self.eg, IO_MQTT_EG_START, true);
    if (wait_done)
    {
        eg_wait_all(self.eg, IO_MQTT_EG_CONNECT, IO_MQTT_WAIT_TIME_MS_MAX);
    }
    return ESP_OK;
}

// 关闭
esp_err_t io_mqtt_stop(void)
{
    ESP_LOGI(TAG, "stop");
    if (!eg_all_set(self.eg, IO_MQTT_EG_START))
    {
        ESP_LOGW(TAG, "already stopped");
        return ESP_OK;
    }
    if (eg_all_set(self.eg, IO_MQTT_EG_CONNECT))
    {
        io_mqtt_disconnect(true);
    }
    esp_err_t ret = esp_mqtt_client_stop(self.handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "mqtt stop: %s", esp_err_to_name(ret));
        return ret;
    }
    eg_set(self.eg, IO_MQTT_EG_START, false);
    return ESP_OK;
}

// 重连
esp_err_t io_mqtt_reconnect(bool wait_done)
{
    eg_set_connect(false);
    esp_err_t ret;
    if (!eg_all_set(self.eg, IO_MQTT_EG_START))
    {
        ret = esp_mqtt_client_start(self.handle);
    }
    else
    {
        ret = esp_mqtt_client_reconnect(self.handle);
    }
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "mqtt reconnect: %s", esp_err_to_name(ret));
        return ret;
    }
    if (wait_done)
    {
        eg_wait_all(self.eg, IO_MQTT_EG_CONNECT, IO_MQTT_WAIT_TIME_MS_MAX);
    }
    return ESP_OK;
}

// 断连
esp_err_t io_mqtt_disconnect(bool wait_done)
{
    if (!eg_all_set(self.eg, IO_MQTT_EG_CONNECT))
    {
        return ESP_OK;
    }
    esp_err_t ret = esp_mqtt_client_disconnect(self.handle);
    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "mqtt disconnect: %s", esp_err_to_name(ret));
        return ret;
    }
    if (wait_done)
    {
        eg_wait_all(self.eg, IO_MQTT_EG_DISCONNECT, IO_MQTT_WAIT_TIME_MS_MAX);
    }
    return ESP_OK;
}

// 注册回调函数
void io_mqtt_register_handler(io_mqtt_cb_event_e event, io_mqtt_event_cb_t cb_func, void *usr_data)
{
    io_mqtt_cb_cfg_t *p_cb = &(self.cb[event]);
    p_cb->func = cb_func;
    p_cb->usr_data = usr_data;
}

// 取消注册回调函数
void io_mqtt_unregister_handler(io_mqtt_cb_event_e event)
{
    io_mqtt_cb_cfg_t *p_cb = &(self.cb[event]);
    p_cb->func = NULL;
    p_cb->usr_data = NULL;
}

// 事件回调
static void call_user(io_mqtt_cb_event_e event)
{
    io_mqtt_cb_cfg_t *p_cb = &(self.cb[event]);
    if (p_cb->func)
    {
        p_cb->func(event, p_cb->usr_data);
    }
}

// 发布消息 (完整主题)
esp_err_t io_mqtt_complete_publish(const char *topic, const char *msg, io_mqtt_qos_e qos, bool retain)
{
    if (!io_mqtt_is_connected())
    {
        ESP_LOGE(TAG, "publish fail: disconnected");
        return ESP_FAIL;
    }
    int len = strlen(msg);
    int msg_id = esp_mqtt_client_publish(self.handle, topic, msg, len, qos, retain);
    if (msg_id < 0)
    {
        ESP_LOGE(TAG, "topic %s publish fail", topic);
        return ESP_FAIL;
    }
    ESP_LOGD(TAG, "[publish] topic: %s", topic);
    return ESP_OK;
}

// 发布 (简化)
esp_err_t io_mqtt_publish(const char *msg_type, const char *msg, io_mqtt_qos_e qos, bool retain)
{
    return io_mqtt_complete_publish(build_topic(msg_type), msg, qos, retain);
}

// 调试发布
void io_mqtt_publish_debug(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);

    va_list temp;
    va_copy(temp, args);
    int len = vsnprintf(NULL, 0, fmt, temp);
    va_end(temp);

    if (len > 0)
    {
        char *buffer = malloc((size_t)len + 1);
        if (buffer)
        {
            vsnprintf(buffer, (size_t)len + 1, fmt, args);
            io_mqtt_publish("debug", buffer, IO_MQTT_QOS_0_ALLOW_LOST, false);
            free(buffer);
        }
        else
        {
            ESP_LOGE(TAG, "debug malloc fail");
        }
    }
    va_end(args);
}

// 订阅链表节点比较
static int compare_subscribe_list_node(const void *node_data, const void *match_data)
{
    const io_mqtt_sub_node_t *cfg = (const io_mqtt_sub_node_t *)node_data;
    const char *topic = (const char *)match_data;
    return strcmp(cfg->topic, topic);
}

// 释放订阅节点
static void sub_node_free(void *data)
{
    free(data);
}

// 订阅主题 (完整主题)
esp_err_t io_mqtt_complete_subscribe(const char *topic, io_mqtt_qos_e qos, io_mqtt_sub_cb_t cb_func, void *usr_data)
{
    io_mqtt_sub_node_t *cfg;
    int index = io_list_find(self.p_sub_list, topic, compare_subscribe_list_node);
    if (index < 0) // 添加
    {
        cfg = malloc(sizeof(io_mqtt_sub_node_t));
        if (!cfg)
        {
            ESP_LOGE(TAG, "malloc fail when subscribe topic %s", topic);
            return ESP_FAIL;
        }
        strncpy(cfg->topic, topic, IO_MQTT_TOPIC_LEN_MAX - 1);
        cfg->topic[IO_MQTT_TOPIC_LEN_MAX - 1] = '\0';
        io_list_append(self.p_sub_list, cfg);
    }
    else // 提取
    {
        cfg = (io_mqtt_sub_node_t *)io_list_get(self.p_sub_list, index);
    }
    cfg->qos = qos;
    cfg->func = cb_func;
    cfg->usr_data = usr_data;

    int msg_id = esp_mqtt_client_subscribe_single(self.handle, topic, qos);
    if (msg_id < 0)
    {
        ESP_LOGE(TAG, "subscribe %s fail", topic);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// 订阅 (简化)
esp_err_t io_mqtt_subscribe(const char *msg_type, io_mqtt_qos_e qos, io_mqtt_sub_cb_t cb_func, void *usr_data)
{
    return io_mqtt_complete_subscribe(build_topic(msg_type), qos, cb_func, usr_data);
}

// 退订主题 (完整主题)
esp_err_t io_mqtt_complete_unsubscribe(const char *topic)
{
    int msg_id = esp_mqtt_client_unsubscribe(self.handle, topic);
    if (msg_id < 0)
    {
        ESP_LOGE(TAG, "unsub '%s' fail", topic);
        return ESP_FAIL;
    }
    io_list_remove_by_data(self.p_sub_list, (void *)topic, compare_subscribe_list_node, sub_node_free);
    return ESP_OK;
}

// 退订 (简化)
esp_err_t io_mqtt_unsubscribe(const char *msg_type)
{
    return io_mqtt_complete_unsubscribe(build_topic(msg_type));
}

// 恢复订阅
static bool recover_subscribe(void)
{
    ESP_LOGI(TAG, "subscribe recover");
    io_list_t *list = self.p_sub_list;
    io_list_node_t *curr = list->head;
    while (curr)
    {
        io_mqtt_sub_node_t *p_cfg = (io_mqtt_sub_node_t *)curr->data;
        int msg_id = esp_mqtt_client_subscribe_single(self.handle, p_cfg->topic, p_cfg->qos);
        ESP_LOGI(TAG, "recover topic: %s, qos %d", p_cfg->topic, p_cfg->qos);
        if (msg_id >= 0)
        {
            curr = curr->next;
            continue;
        }
        // 订阅失败 -> 删除节点
        ESP_LOGE(TAG, "subscribe %s fail", p_cfg->topic);
        io_list_node_t *next = curr->next;
        io_list_remove_curr(list, curr, sub_node_free);
        curr = next;
    }
    return true;
}

// 事件处理
static void event_handler(void *user_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    switch ((esp_mqtt_event_id_t)event_id)
    {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED (session_present=%d)", event->session_present);
        eg_set_connect(true);
        recover_subscribe();
        call_user(IO_MQTT_CB_CONNECT);
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");
        eg_set_connect(false);
        call_user(IO_MQTT_CB_DISCONNECT);
        break;
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_UNSUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_PUBLISHED:
        ESP_LOGI(TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_DATA:
        ESP_LOGD(TAG, "MQTT_EVENT_DATA topic=%.*s", event->topic_len, event->topic);
        receive_handler(event);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGI(TAG, "MQTT_EVENT_ERROR");
        break;
    default:
        ESP_LOGI(TAG, "Other event id:%d", event->event_id);
        break;
    }
}

// 接收处理
static void receive_handler(esp_mqtt_event_handle_t event)
{
    // 个别 broker 会多出垃圾字节, 需把数据搬到干净的区域
    char *temp = malloc(MAX(event->topic_len, event->data_len) + 1);
    if (!temp)
    {
        ESP_LOGE(TAG, "malloc for receive_handler fail");
        return;
    }
    memcpy(temp, event->topic, event->topic_len);
    temp[event->topic_len] = '\0';

    int index = io_list_find(self.p_sub_list, temp, compare_subscribe_list_node);
    if (index < 0)
    {
        ESP_LOGE(TAG, "search topic %s fail when receive data", temp);
        free(temp);
        return;
    }

    memcpy(temp, event->data, event->data_len);
    temp[event->data_len] = '\0';

    io_mqtt_sub_node_t *cfg = (io_mqtt_sub_node_t *)io_list_get(self.p_sub_list, index);
    io_mqtt_sub_cb_edata_t edata = {
        .data = temp,
        .data_len = event->data_len,
    };
    if (cfg && cfg->func)
    {
        cfg->func(&edata, cfg->usr_data);
    }
    free(temp);
}
