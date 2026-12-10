/** @file io_ip_geo.h @brief 通过公网 IP 获取地理位置 (城市/经纬度/时区等) 的组件接口。 */
#ifndef _IO_IP_GEO_H_
#define _IO_IP_GEO_H_

//------------------------------------说明------------------------------------
// 基于 ipwho.is (ipwhois.io 免费无 key 层) 实现的 IP 定位组件
//
// 服务说明:
//   - 免费额度 1000 次/天, 无需 API key, 无需注册
//   - 免费层明确允许商用 (Commercial use allowed)
//   - 支持 HTTP/HTTPS, 返回 JSON 含国家/省/市/经纬度/时区/ISP 等
//
// 使用方法:
//   1. io_ip_geo_query(NULL, &info);  // 查询本机公网 IP 定位
//   2. 或 io_ip_geo_query("8.8.8.8", &info);  // 指定 IP 查询
//   3. 使用完直接读 info 各字段即可 (内部静态缓冲, 无需释放)

//------------------------------------引用------------------------------------
#include "esp_err.h"

//------------------------------------宏定义------------------------------------

//------------------------------------结构体------------------------------------
// 定位结果
typedef struct
{
    char ip[48];           // 查询的 IP 地址 (支持 IPv4/IPv6)
    char country[32];      // 国家名
    char country_code[8];  // 国家代码 (如 CN)
    char region[32];       // 省/州名
    char city[32];         // 城市名
    float latitude;        // 纬度
    float longitude;       // 经度
    char timezone[32];     // 时区 ID (如 Asia/Shanghai)
    int timezone_offset;   // 时区偏移 (秒, 如 +28800 = +8h)
    char isp[64];          // ISP 运营商名
} io_ip_geo_info_t;

//------------------------------------全局变量------------------------------------

//------------------------------------函数------------------------------------
// 查询 IP 定位
// ip: [in] 要查询的 IP 地址 (=NULL, 查询本机公网出口 IP)
// info: [out] 定位结果输出
// return: =ESP_OK, 成功; =ESP_FAIL, 失败 (网络错误/JSON 解析失败/服务返回错误)
extern esp_err_t io_ip_geo_query(const char *ip, io_ip_geo_info_t *info);

#endif //_IO_IP_GEO_H_
