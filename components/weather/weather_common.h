/** @file weather_common.h @brief 天气组件内部公共工具 (不对外)。 */
#ifndef _WEATHER_COMMON_H_
#define _WEATHER_COMMON_H_

//------------------------------------说明------------------------------------
// 各运营商 .c 文件共享的内部工具

//------------------------------------引用------------------------------------
#include <stddef.h>
#include "esp_err.h"
#include "cJSON.h"

//------------------------------------函数------------------------------------
// url 编码 (RFC 3986 未保留字符原样输出, 其余转 %XX)
// dst: [out] 输出缓冲区
// src: [in] 源字符串
// max: [in] 输出缓冲区大小
// return: =ESP_OK, 成功; =ESP_ERR_INVALID_SIZE, 缓冲区不足
extern esp_err_t weather_url_encode(char *dst, const char *src, size_t max);

// 解析字符串字段 (字段缺失时 dst 保持原值)
// dst: [out] 输出缓冲区
// len: [in] 输出缓冲区大小
// parent: [in] 上层节点
// name: [in] 字段名
extern void weather_get_str(char *dst, size_t len, cJSON *parent, const char *name);

// 解析数值字段 (兼容数值/字串两种类型)
// parent: [in] 上层节点
// name: [in] 字段名
// return: 解析到的数值; 解析失败返回 0.0f
extern float weather_get_num(cJSON *parent, const char *name);

#endif //_WEATHER_COMMON_H_
