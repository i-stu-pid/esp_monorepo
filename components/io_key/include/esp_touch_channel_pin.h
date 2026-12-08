/** @file esp_touch_channel_pin.h @brief ESP32 系列触摸通道与 GPIO 引脚映射宏。 */
#ifndef _ESP_TOUCH_CHANNEL_PIN_H_
#define _ESP_TOUCH_CHANNEL_PIN_H_

//------------------------------------说明------------------------------------
// esp32s3模组

//------------------------------------引用------------------------------------
#include <stdint.h>

//------------------------------------宏定义------------------------------------

//------------------------------------枚举------------------------------------
#ifndef TOUCH_0_PIN

#ifdef CONFIG_IDF_TARGET_ESP32
// 触摸传感器 (v1)
#define TOUCH_0_PIN (4)
#define TOUCH_1_PIN (0)
#define TOUCH_2_PIN (2)
#define TOUCH_3_PIN (15)
#define TOUCH_4_PIN (13)
#define TOUCH_5_PIN (12)
#define TOUCH_6_PIN (14)
#define TOUCH_7_PIN (27)
#define TOUCH_8_PIN (32)
#define TOUCH_9_PIN (33)
#endif // CONFIG_IDF_TARGET_ESP32

#ifdef CONFIG_IDF_TARGET_ESP32S3
// 触摸传感器 (v2)
#define TOUCH_0_PIN (-1) // 内部通道，无对应管脚
#define TOUCH_1_PIN (1)
#define TOUCH_2_PIN (2)
#define TOUCH_3_PIN (3)
#define TOUCH_4_PIN (4)
#define TOUCH_5_PIN (5)
#define TOUCH_6_PIN (6)
#define TOUCH_7_PIN (7)
#define TOUCH_8_PIN (8)
#define TOUCH_9_PIN (9)
#define TOUCH_10_PIN (10)
#define TOUCH_11_PIN (11)
#define TOUCH_12_PIN (12)
#define TOUCH_13_PIN (13)
#define TOUCH_14_PIN (14)
#endif // CONFIG_IDF_TARGET_ESP32S3

#endif // TOUCH_0_PIN

//------------------------------------结构体------------------------------------

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------

#endif // _ESP_TOUCH_CHANNEL_PIN_H_
