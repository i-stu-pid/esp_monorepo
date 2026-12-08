/** @file http_get_time.h @brief 通过 HTTP 获取网络时间。 */
#ifndef _HTTP_GET_TIME_H_
#define _HTTP_GET_TIME_H_

//------------------------------------说明------------------------------------
// 通过 HTTP 获取网络时间 (多接口自动切换, 单个接口失败自动尝试下一个)
//
// 使用方法:
//   struct tm t;
//   esp_err_t err = http_get_time(&t);
//   if (err == ESP_OK) printf("%04d-%02d-%02d %02d:%02d:%02d\n",
//                             t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
//                             t.tm_hour, t.tm_min, t.tm_sec);
//
// 注意事项:
// - 需在调用前确保网络已连接 (WiFi / 以太网)
// - 默认时区为中国标准时间 (CST-8), 可通过 http_get_time_set_tz() 修改
// - 各接口为免费公共接口, 可能失效, 组件会自动切换

//------------------------------------引用------------------------------------
#include <time.h>
#include "esp_err.h"

//------------------------------------宏定义------------------------------------
// 默认时区 (中国标准时间)
#define HTTP_GET_TIME_DEFAULT_TZ "CST-8"

//------------------------------------枚举------------------------------------

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 获取网络时间 (本地时间, 按配置时区转换)
// time: [out] 时间信息 (struct tm, 各字段为本地时间)
// return: =ESP_OK, 成功; 其他, 失败
extern esp_err_t http_get_time(struct tm *time);

// 设置时区 (影响 http_get_time 返回的本地时间)
// tz: [in] 时区字符串 (POSIX 格式, 如 "CST-8" / "UTC" / "UTC-5")
// return: =ESP_OK, 成功; =ESP_ERR_INVALID_ARG, 参数无效
extern esp_err_t http_get_time_set_tz(const char *tz);

#endif //_HTTP_GET_TIME_H_
