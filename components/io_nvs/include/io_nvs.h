/** @file io_nvs.h @brief NVS 初始化、blob 读写和提交接口。 */
#ifndef _IO_NVS_H_
#define _IO_NVS_H_

//------------------------------------说明------------------------------------
// esp32 内部非易失性存储 (NVS), 掉电不丢失 (可独立导入组件)
// 简单应用, 直接以结构体/blob 形式读写数据
//
// 使用方法:
//   1. io_nvs_init();                                // 初始化 (默认 nvs_flash_init)
//   2. io_nvs_load("comp", &cfg, sizeof(cfg));       // 加载数据
//   3. io_nvs_save("comp", &cfg, sizeof(cfg), true); // 保存并提交
//
// 注意事项:
// - 读写按 blob 进行, 加载时会校验存储长度与传入 size 是否一致
// - commit=true 才会调用 nvs_commit 写入 flash

//------------------------------------引用------------------------------------
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

//------------------------------------函数------------------------------------
// 初始化 (无空闲页或版本更新时自动擦除重建)
// return: =ESP_OK, 执行成功
extern esp_err_t io_nvs_init(void);

// 加载数据 (简单应用, 直接结构体操作)
// target: [in] 命名空间名称
// data: [out] 结构体数据 (加载失败时, 结构体内容不变)
// size: [in] 数据大小
// return: =ESP_OK, 加载成功; 其他, 失败
extern esp_err_t io_nvs_load(const char *target, void *data, size_t size);

// 保存数据 (简单应用, 直接结构体操作)
// target: [in] 命名空间名称
// data: [in] 结构体数据
// size: [in] 数据大小
// commit: [in] =true, 写入到flash
// return: =ESP_OK, 保存成功; 其他, 失败
extern esp_err_t io_nvs_save(const char *target, void *data, size_t size, bool commit);

// 提交更改
// target: [in] 命名空间名称
// return: =ESP_OK, 提交成功; 其他, 失败
extern esp_err_t io_nvs_commit(const char *target);

#endif //_IO_NVS_H_
