#ifndef _CAR_WEB_SERVER_H_
#define _CAR_WEB_SERVER_H_

#include <esp_http_server.h>

// 初始化Web服务器
esp_err_t CarWebServer_Init();

// 获取Web服务器状态
bool CarWebServer_IsRunning();

// 停止Web服务器
void CarWebServer_Stop();

#endif // _CAR_WEB_SERVER_H_
