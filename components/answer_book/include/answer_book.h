/** @file answer_book.h @brief 答案之书组件接口 (可独立导入)。 */
#ifndef _ANSWER_BOOK_H_
#define _ANSWER_BOOK_H_

//------------------------------------说明------------------------------------
// 《答案之书》组件: 从文本文件加载语句, 缓存到 PSRAM, 支持索引/随机获取
//
// 设计目标 (解耦):
//   - 不依赖任何特定文件系统挂载路径, 调用方传入文件路径即可
//   - 不依赖特定 littlefs 分区, 只要文件可读即可
//   - 数据文件为纯文本 (每行一条), 可放在任意文件系统 (littlefs/spiffs/fatfs)
//   - 本项目由 app_fs 组件打包 answers.txt 到 /img/answers.txt, 调用方传入路径即可
//
// 使用方法:
//   1. answer_book_init("/img/answers.txt");  // 指定文件路径加载
//   2. answer_book_random();                 // 随机获取一条
//   3. answer_book_get(0);                   // 指定索引获取
//   4. answer_book_count();                  // 获取总条数

//------------------------------------引用------------------------------------
#include <stddef.h>

//------------------------------------宏定义------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 初始化: 从指定路径的文本文件加载语句到 PSRAM
// path: [in] 语句文件路径 (每行一条, UTF-8 编码)
// return: =0, 成功; =<0, 失败 (文件不存在/分配内存失败)
int answer_book_init(const char *path);

// 获取总条数
// return: 语句总数
size_t answer_book_count(void);

// 按索引获取语句
// index: [in] 索引 (0 ~ count-1)
// return: 语句字符串 (=NULL, 索引越界或未初始化)
const char *answer_book_get(size_t index);

// 随机获取一条语句
// return: 语句字符串 (=NULL, 数据为空或未初始化)
const char *answer_book_random(void);

#endif //_ANSWER_BOOK_H_
