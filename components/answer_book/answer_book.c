/** @file answer_book.c @brief 答案之书组件实现 (从文本文件加载, 缓存到 PSRAM)。 */
//------------------------------------引用------------------------------------
#include "answer_book.h"

#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_random.h"

//------------------------------------宏定义------------------------------------
#define TAG "answer_book"

//------------------------------------全局变量------------------------------------
// PSRAM 中的指针数组 (指向缓存中的字符串)
static char **s_ptrs = NULL;
// 总条数
static size_t s_count = 0;
// 是否已初始化
static bool s_inited = false;

//------------------------------------函数------------------------------------
// 初始化: 从指定路径加载语句到 PSRAM (详见 .h)
int answer_book_init(const char *path)
{
    if (s_inited)
    {
        ESP_LOGW(TAG, "already inited");
        return 0;
    }
    if (!path || !path[0])
    {
        ESP_LOGE(TAG, "invalid path");
        return -1;
    }

    // 打开文件
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        ESP_LOGE(TAG, "open %s fail", path);
        return -1;
    }

    // 一次性读取整个文件到 PSRAM
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);

    char *buffer = (char *)heap_caps_malloc(file_size + 1, MALLOC_CAP_SPIRAM);
    if (!buffer)
    {
        ESP_LOGE(TAG, "alloc buffer fail (%d bytes)", (int)file_size);
        fclose(f);
        return -1;
    }
    fread(buffer, 1, file_size, f);
    buffer[file_size] = '\0';
    fclose(f);

    // 按换行符拆分语句, 统计条数
    size_t count = 0;
    for (long i = 0; i < file_size; i++)
    {
        if (buffer[i] == '\n')
        {
            count++;
        }
    }
    if (count == 0)
    {
        ESP_LOGE(TAG, "no data in %s", path);
        free(buffer);
        return -1;
    }

    // PSRAM 中分配指针数组
    s_ptrs = (char **)heap_caps_malloc(count * sizeof(char *), MALLOC_CAP_SPIRAM);
    if (!s_ptrs)
    {
        ESP_LOGE(TAG, "alloc ptr array fail");
        free(buffer);
        return -1;
    }

    // 拆分: 按 \n 分割, 去掉行尾 \r, 跳过空行
    size_t idx = 0;
    char *line = buffer;
    for (long i = 0; i <= file_size; i++)
    {
        if (buffer[i] == '\n' || buffer[i] == '\0')
        {
            size_t len = &buffer[i] - line;
            if (len > 0 && line[len - 1] == '\r')
            {
                len--;
            }
            if (len > 0)
            {
                line[len] = '\0';
                s_ptrs[idx++] = line;
            }
            line = &buffer[i] + 1;
        }
    }
    s_count = idx;
    s_inited = true;

    ESP_LOGI(TAG, "inited: %d answers from %s (PSRAM %d bytes)",
             (int)s_count, path, (int)(file_size + 1 + s_count * sizeof(char *)));
    return 0;
}

// 获取总条数 (详见 .h)
size_t answer_book_count(void)
{
    return s_count;
}

// 按索引获取语句 (详见 .h)
const char *answer_book_get(size_t index)
{
    if (!s_inited || index >= s_count)
    {
        return NULL;
    }
    return s_ptrs[index];
}

// 随机获取一条语句 (详见 .h)
const char *answer_book_random(void)
{
    if (!s_inited || s_count == 0)
    {
        return NULL;
    }
    size_t idx = esp_random() % s_count;
    return s_ptrs[idx];
}
