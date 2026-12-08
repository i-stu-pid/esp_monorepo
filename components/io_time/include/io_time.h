/** @file io_time.h @brief SNTP 时间同步、有效性检查及本地时间查询接口。 */
#ifndef _IO_TIME_H_
#define _IO_TIME_H_

//------------------------------------说明------------------------------------
// SNTP 时间同步 (可独立导入组件)
// 启动 SNTP 客户端并设置时区 (CST-8), 提供 时间是否有效 / 当前时间 接口
//
// 使用方法:
//   1. io_time_sntp(NULL, 0);              // 启动 SNTP 校时 (通常在联网后调用)
//   2. while (!io_time_is_valid()) ...;     // 等待校时完成
//   3. io_time_now(&timeinfo);              // 获取当前时间
//
// 注意事项:
// - 需先联网 (wifi/以太网), SNTP 才能从 NTP 服务器获取时间

//------------------------------------引用------------------------------------
#include <stdbool.h>
#include <time.h>
#include <stdint.h>
#include "esp_err.h"

//------------------------------------函数------------------------------------
// 启动 SNTP 校时 + 设置时区 (阻塞等待同步结果)
// tz: [in] 时区字串 (=NULL, "CST-8")
// retry_max: [in] 最大重试次数 (=0, 使用默认 10 次)
// return: =ESP_OK, 校时成功; 其他, 失败
extern esp_err_t io_time_sntp(const char *tz, uint8_t retry_max);

// 时间是否已同步
// return: =true, 已同步
extern bool io_time_is_valid(void);

// 当前时间 (本地时间)
// timeinfo: [out] 当前时间
extern void io_time_now(struct tm *timeinfo);

// 打印当前时间
extern void io_time_now_print(void);

#endif //_IO_TIME_H_
