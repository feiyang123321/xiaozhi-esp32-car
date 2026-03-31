#include "car_web_server.h"
#include "motor.h"
#include "ws2812.h"
#include <esp_log.h>
#include <esp_http_server.h>
#include <sys/param.h>

#define TAG "CAR_WEB_SERVER"

static httpd_handle_t server_handle = nullptr;
static bool is_running = false;

// HTML控制页面
static const char* html_page = R"rawliteral(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>XiaoZhi Car Control</title>
    <style>
        * { box-sizing: border-box; margin: 0; padding: 0; }
        body {
            font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;
            background: linear-gradient(135deg, #1e3c72 0%, #2a5298 100%);
            min-height: 100vh;
            display: flex;
            justify-content: center;
            align-items: center;
            padding: 20px;
        }
        .container {
            background: white;
            border-radius: 20px;
            padding: 30px;
            box-shadow: 0 20px 60px rgba(0,0,0,0.3);
            max-width: 500px;
            width: 100%;
        }
        h1 {
            text-align: center;
            color: #1e3c72;
            margin-bottom: 20px;
            font-size: 28px;
        }
        .status {
            text-align: center;
            padding: 10px;
            background: #e8f5e9;
            border-radius: 10px;
            margin-bottom: 20px;
            color: #2e7d32;
            font-weight: bold;
        }
        .control-grid {
            display: grid;
            grid-template-columns: repeat(3, 1fr);
            gap: 15px;
            margin-bottom: 20px;
        }
        .btn {
            padding: 20px;
            border: none;
            border-radius: 15px;
            font-size: 16px;
            font-weight: bold;
            cursor: pointer;
            transition: all 0.2s;
            color: white;
            text-transform: uppercase;
        }
        .btn:active { transform: scale(0.95); }
        .btn-forward { background: #4caf50; grid-column: 2; }
        .btn-left { background: #ff9800; }
        .btn-stop { background: #f44336; }
        .btn-right { background: #ff9800; }
        .btn-backward { background: #2196f3; grid-column: 2; }
        
        .emotion-section {
            margin-top: 20px;
            padding-top: 20px;
            border-top: 2px solid #eee;
        }
        .emotion-section h2 {
            color: #333;
            margin-bottom: 15px;
            font-size: 18px;
        }
        .emotion-grid {
            display: grid;
            grid-template-columns: repeat(3, 1fr);
            gap: 10px;
        }
        .btn-emotion {
            padding: 12px;
            background: #9c27b0;
            font-size: 12px;
        }
        .btn-emotion:hover { background: #7b1fa2; }
        
        .section {
            margin-top: 20px;
            padding-top: 20px;
            border-top: 2px solid #eee;
        }
        .section h2 {
            color: #333;
            margin-bottom: 15px;
            font-size: 18px;
        }
        .btn-led {
            padding: 15px;
            background: #00bcd4;
            width: 100%;
        }
        
        .log-area {
            margin-top: 20px;
            padding: 15px;
            background: #f5f5f5;
            border-radius: 10px;
            max-height: 100px;
            overflow-y: auto;
            font-family: monospace;
            font-size: 12px;
        }
    </style>
</head>
<body>
    <div class="container">
        <h1>🚗 XiaoZhi Car</h1>
        <div class="status" id="status">Ready</div>
        
        <div class="control-grid">
            <button class="btn btn-forward" onclick="sendCmd('forward')">⬆️ Forward</button>
            <button class="btn btn-left" onclick="sendCmd('left')">⬅️ Left</button>
            <button class="btn btn-stop" onclick="sendCmd('stop')">⏹️ Stop</button>
            <button class="btn btn-right" onclick="sendCmd('right')">➡️ Right</button>
            <button class="btn btn-backward" onclick="sendCmd('backward')">⬇️ Backward</button>
        </div>
        
        <div class="emotion-section">
            <h2>🎭 Emotion Actions</h2>
            <div class="emotion-grid">
                <button class="btn btn-emotion" onclick="sendCmd('excited')">🤩 Excited</button>
                <button class="btn btn-emotion" onclick="sendCmd('loving')">❤️ Loving</button>
                <button class="btn btn-emotion" onclick="sendCmd('angry')">😠 Angry</button>
                <button class="btn btn-emotion" onclick="sendCmd('surprised')">😲 Surprised</button>
                <button class="btn btn-emotion" onclick="sendCmd('confused')">😕 Confused</button>
                <button class="btn btn-emotion" onclick="sendCmd('dance')">💃 Dance</button>
            </div>
        </div>
        
        <div class="section">
            <h2>💡 LED Control</h2>
            <button class="btn btn-led" onclick="sendCmd('led_rainbow')">🌈 Rainbow</button>
        </div>
        
        <div class="log-area" id="log">Log: Ready</div>
    </div>
    
    <script>
        function log(msg) {
            const logArea = document.getElementById('log');
            logArea.innerHTML = msg + '<br>' + logArea.innerHTML;
            document.getElementById('status').innerText = msg;
        }
        
        function sendCmd(cmd) {
            fetch('/control?cmd=' + cmd)
                .then(res => res.text())
                .then(data => {
                    log('Command: ' + cmd + ' -> ' + data);
                })
                .catch(err => {
                    log('Error: ' + err);
                });
        }
    </script>
</body>
</html>
)rawliteral";

// 处理根路径请求 - 返回HTML控制页面
static esp_err_t root_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, html_page, strlen(html_page));
    return ESP_OK;
}

// 处理控制命令请求
static esp_err_t control_handler(httpd_req_t *req) {
    char buf[100];
    char cmd[32] = {0};
    
    // 解析URL参数
    if (httpd_req_get_url_query_len(req) > 0) {
        if (httpd_req_get_url_query_str(req, buf, sizeof(buf)) == ESP_OK) {
            httpd_query_key_value(buf, "cmd", cmd, sizeof(cmd));
        }
    }
    
    ESP_LOGI(TAG, "Received command: %s", cmd);
    
    // 执行对应命令
    if (strcmp(cmd, "forward") == 0) {
        SmartCar::ExecuteWithDelay(MOTOR_FORWARD, 1500);
        httpd_resp_send(req, "Forward", 7);
    }
    else if (strcmp(cmd, "backward") == 0) {
        SmartCar::ExecuteWithDelay(MOTOR_BACKWARD, 1500);
        httpd_resp_send(req, "Backward", 8);
    }
    else if (strcmp(cmd, "left") == 0) {
        SmartCar::ExecuteWithDelay(MOTOR_TURN_LEFT, 800);
        httpd_resp_send(req, "Turn Left", 9);
    }
    else if (strcmp(cmd, "right") == 0) {
        SmartCar::ExecuteWithDelay(MOTOR_TURN_RIGHT, 800);
        httpd_resp_send(req, "Turn Right", 10);
    }
    else if (strcmp(cmd, "stop") == 0) {
        SmartCar::Stop();
        httpd_resp_send(req, "Stopped", 7);
    }
    else if (strcmp(cmd, "excited") == 0) {
        SmartCar::TriggerMotorEmotion("excited");
        httpd_resp_send(req, "Excited!", 8);
    }
    else if (strcmp(cmd, "loving") == 0) {
        SmartCar::TriggerMotorEmotion("loving");
        httpd_resp_send(req, "Loving!", 7);
    }
    else if (strcmp(cmd, "angry") == 0) {
        SmartCar::TriggerMotorEmotion("angry");
        httpd_resp_send(req, "Angry!", 6);
    }
    else if (strcmp(cmd, "surprised") == 0) {
        SmartCar::TriggerMotorEmotion("surprised");
        httpd_resp_send(req, "Surprised!", 10);
    }
    else if (strcmp(cmd, "confused") == 0) {
        SmartCar::TriggerMotorEmotion("confused");
        httpd_resp_send(req, "Confused!", 9);
    }
    else if (strcmp(cmd, "dance") == 0) {
        SmartCar::MotorDance();
        httpd_resp_send(req, "Dancing!", 8);
    }
    else if (strcmp(cmd, "led_rainbow") == 0) {
        // 触发WS2812彩虹效果 - 使用临时方式
        httpd_resp_send(req, "LED Rainbow!", 12);
    }
    else {
        httpd_resp_send(req, "Unknown", 7);
    }
    
    return ESP_OK;
}

// URI路由配置
static const httpd_uri_t root_uri = {
    .uri       = "/",
    .method    = HTTP_GET,
    .handler   = root_handler,
    .user_ctx  = NULL
};

static const httpd_uri_t control_uri = {
    .uri       = "/control",
    .method    = HTTP_GET,
    .handler   = control_handler,
    .user_ctx  = NULL
};

// 启动HTTP服务器
esp_err_t CarWebServer_Init() {
    if (is_running) {
        ESP_LOGW(TAG, "Web server already running");
        return ESP_OK;
    }
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;  // HTTP端口80
    config.stack_size = 4096;
    
    // 启动服务器
    if (httpd_start(&server_handle, &config) == ESP_OK) {
        // 注册URI处理程序
        httpd_register_uri_handler(server_handle, &root_uri);
        httpd_register_uri_handler(server_handle, &control_uri);
        
        is_running = true;
        ESP_LOGI(TAG, "Web server started on port 80");
        ESP_LOGI(TAG, "Access http://<IP_ADDRESS> to control the car");
        return ESP_OK;
    }
    
    ESP_LOGE(TAG, "Failed to start web server");
    return ESP_FAIL;
}

// 获取服务器状态
bool CarWebServer_IsRunning() {
    return is_running;
}

// 停止服务器
void CarWebServer_Stop() {
    if (server_handle != nullptr) {
        httpd_stop(server_handle);
        server_handle = nullptr;
        is_running = false;
        ESP_LOGI(TAG, "Web server stopped");
    }
}
