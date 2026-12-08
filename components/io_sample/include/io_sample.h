/** @file io_sample.h @brief 多路数据采样、去极值平均及结果查询接口。 */
#ifndef _IO_SAMPLE_H_
#define _IO_SAMPLE_H_

//------------------------------------说明------------------------------------
// 公用采样函数 (均值), 可独立导入组件
// 对一路或多路模拟量/传感器值连续采样, 去掉最大最小值后取平均, 得到更稳定的结果
//
// 使用方法:
//   1. io_sample_cfg_t cfg = { .total=1, .get_data=my_get, ... };
//   2. io_sample_t h = io_sample_init(&cfg);
//   3. uint16_t v = io_sample_run(h, 0, 32);   // 采样第 0 路, 采样 32 次
//   4. io_sample_res_t res = io_sample_result(h); // res[i].ret 为第 i 路均值
//
// 注意事项:
// - 采样次数 times > 2 时才去极值, 否则直接取平均

//------------------------------------引用------------------------------------
#include <stdint.h>
#include "esp_err.h"

//------------------------------------枚举------------------------------------
// 配置
typedef enum
{
    IO_SAMPLE_INVALID_VAL = UINT16_MAX - 1, // 无效值
} io_sample_cfg_e;

//------------------------------------结构体------------------------------------
// 获取单次采样值
// index: [in] 索引
// p_val: [out] 采样值
// usr_data: [in] 用户参数
// return: =ESP_OK, 执行成功; =ESP_FAIL, 执行失败
typedef esp_err_t (*io_sample_get_data_t)(uint8_t index, uint16_t *p_val, void *usr_data);

// 单个
typedef struct
{
    uint16_t min;         // 最小值
    uint16_t max;         // 最大值
    uint32_t sum;         // 合计
    uint16_t ret;         // 结果
    uint8_t times;        // 次数
    uint8_t is_valid : 1; // 有效性
    uint8_t is_skip : 1;  // 跳过
    uint8_t reserved : 6; // 保留
} io_sample_item_t;
// 结果
typedef const io_sample_item_t *io_sample_res_t;

// 配置
typedef struct
{
    uint8_t total;                 // 总数
    uint8_t skip_err;              // 出错跳过, 不再尝试
    uint16_t delay_ms;             // 采样间隔时间
    io_sample_get_data_t get_data; // 获取单次采样值
    void *usr_data;                // 用户参数
} io_sample_cfg_t;

// 控制句柄 (不透明)
typedef struct io_sample_param_t *io_sample_t;

//------------------------------------函数------------------------------------
// 初始化 (分配控制句柄与结果缓存)
// p_cfg: [in] 配置
// return: 控制句柄; =NULL, 失败 (参数无效或内存不足)
extern io_sample_t io_sample_init(const io_sample_cfg_t *p_cfg);

// 反初始化 (释放句柄与结果缓存)
// handle: [in] 控制句柄
// return: =ESP_OK, 成功
extern esp_err_t io_sample_deinit(io_sample_t handle);

// 采样值 (连续采样并计算均值)
// handle: [in] 控制句柄
// target: [in] < total, 指定索引; =else, 全部
// sample_times: [in] 采样次数
// return: 起始项的结果 (target 有效时为该项均值, 否则为第 0 项均值)
extern uint16_t io_sample_run(io_sample_t handle, uint8_t target, uint8_t sample_times);

// 各项的结果
// handle: [in] 控制句柄
// return: 各项结果数组 (只读, 长度 = cfg.total)
extern io_sample_res_t io_sample_result(const io_sample_t handle);

#endif //_IO_SAMPLE_H_
