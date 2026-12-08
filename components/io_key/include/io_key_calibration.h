/** @file io_key_calibration.h @brief ADC/触摸按键采样校准流程与结果接口。 */
#ifndef _IO_KEY_CAL_H_
#define _IO_KEY_CAL_H_

//------------------------------------说明------------------------------------
// 按键校准
// 建议在上电初始化时调用, 确保无任意按键按下
// 适用于 adc按键 以及 触摸按键
// 使用方法:
//   1. io_key_cal_install() 安装
//   2. io_key_cal_start() 开始校准
//   3. io_key_cal_wait_done() 等待校准结束
//
// 注意事项:
// - 校准结果通过 io_key_cal_cfg_t.result_cb 回调返回 (p_static/p_trigger)

//------------------------------------引用------------------------------------
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "io_key_base.h"

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_KEY_CAL_INVALID_VAL = (1UL << 16) - 2, // 无效值
} io_key_cal_settings_e;

// 阶段
typedef enum
{
    IO_KEY_CAL_RECORD_NONE,       // 记录无按键按下时的值
    IO_KEY_CAL_RECORD_NONE_AGAIN, // 再次记录无按键按下时的值
    IO_KEY_CAL_WAIT_PRESS,        // 等待按下
    IO_KEY_CAL_WAIT_PRESS_AGAIN,  // 等待重按
    IO_KEY_CAL_WAIT_READY,        // 等待就绪
    IO_KEY_CAL_WAIT_RELEASE,      // 等待释放
    IO_KEY_CAL_UPDATE_FAIL,       // 更新失败
    IO_KEY_CAL_DONE,              // 校准完毕
    IO_KEY_CAL_FAIL_DONE,         // 出错过多退出
} io_key_cal_step_e;

//------------------------------------结构体------------------------------------
// 采样值获取接口
// idx: [in] 按键索引
// out: [out] 采样值 (=IO_KEY_CAL_INVALID_VAL, 表示无效)
// usr_data: [in] 接口回传的用户数据
// return: 执行结果 (=ESP_OK, 采样成功)
typedef esp_err_t (*io_key_get_raw_t)(uint8_t idx, uint16_t *out, void *usr_data);

// 回调函数
// handle: [in] 控制句柄 (io_key_t)
// step: [in] 阶段
// tips: [in] 调试信息
// udata: [in] 用户数据
typedef void (*io_key_cal_cb_func_t)(io_key_cal_step_e step, const char *tips, void *udata);

// 配置
typedef struct
{
    io_key_get_raw_t get_raw; // 采样值获取接口
    void *usr_data;           // 接口回传的用户数据
    uint8_t total;            // 总数
    uint8_t priority;         // 任务优先级
    uint8_t allow_dev;        // 允许偏差
    uint8_t val_only;         // 每个按键的值都不相同 (adc按键)
} io_key_cal_cfg_t;

// 拓展配置
typedef struct
{
    uint8_t err_cnt_max;    // 最大出错次数
    uint8_t task_loop_ms;   // 切片时间 (ms) (一个滴答)
    uint16_t wait_ready_ms; // 保持按下, 等待稳定的时间 (ms)
} io_key_cal_ext_cfg_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 初始化
// handle: [in] 控制句柄 (要单独使用 io_key_calibration 时, 构造一个空的句柄传入即可)
// cfg: [in] 配置
// ext: [in] 扩展配置 (=NULL, 取默认配置)
// return: 执行结果 (=ESP_OK, 成功)
extern esp_err_t io_key_cal_init(io_key_t handle, io_key_cal_cfg_t *cfg, io_key_cal_ext_cfg_t *ext);

// 注销
extern void io_key_cal_deinit(io_key_t handle);

// 启动 (调用前先把 io_key_listen 停掉)
// cb: [in] 回调函数
// udata: [in] 回传用户参数
extern esp_err_t io_key_cal_start(io_key_t handle, io_key_cal_cb_func_t cb, void *udata);

// 停止
extern esp_err_t io_key_cal_stop(io_key_t handle);

// 等待完成
extern esp_err_t io_key_cal_wait_done(io_key_t handle);

// 获取静态值数组
extern const uint16_t *io_key_cal_get_static_result(io_key_t handle);

// 获取触发值数组
extern const uint16_t *io_key_cal_get_trigger_result(io_key_t handle);

// 是否在偏差范围内
// curr: [in] 当前值
// record: [in] 记录值
// allow_dev: [in] 偏差允许
// return: =true, 范围内
extern bool io_key_val_is_in_dev(uint16_t curr, uint16_t record, uint8_t allow_dev);

#endif //_IO_KEY_CAL_H_
