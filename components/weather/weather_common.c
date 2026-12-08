/** @file weather_common.c @brief 天气组件内部公共工具实现。 */
//------------------------------------引用------------------------------------
#include "weather_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//------------------------------------函数------------------------------------
// url 编码 (详见 .h)
esp_err_t weather_url_encode(char *dst, const char *src, size_t max)
{
    if ((dst == NULL) || (src == NULL) || (max == 0))
    {
        return ESP_ERR_INVALID_ARG;
    }

    size_t i = 0, j = 0;
    while ((src[i] != '\0') && (j < max - 1))
    {
        unsigned char c = (unsigned char)src[i];
        // 未保留字符 (RFC 3986): 字母/数字/-/_/./~
        if (isalnum(c) || (c == '-') || (c == '_') || (c == '.') || (c == '~'))
        {
            dst[j++] = src[i++];
        }
        else
        {
            if (j + 3 >= max) // 空间不足
            {
                dst[j] = '\0';
                return ESP_ERR_INVALID_SIZE;
            }
            snprintf(&dst[j], max - j, "%%%02X", c);
            j += 3;
            i++;
        }
    }
    dst[j] = '\0';
    return ESP_OK;
}

// 解析字符串字段 (详见 .h)
void weather_get_str(char *dst, size_t len, cJSON *parent, const char *name)
{
    cJSON *item = cJSON_GetObjectItem(parent, name);
    if ((item != NULL) && cJSON_IsString(item))
    {
        strlcpy(dst, item->valuestring, len);
    }
}

// 解析数值字段 (详见 .h)
float weather_get_num(cJSON *parent, const char *name)
{
    cJSON *item = cJSON_GetObjectItem(parent, name);
    if (item == NULL)
    {
        return 0.0f;
    }
    if (cJSON_IsNumber(item))
    {
        return (float)item->valuedouble;
    }
    if (cJSON_IsString(item))
    {
        return (float)atof(item->valuestring);
    }
    return 0.0f;
}
