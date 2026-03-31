#include "motor.h"
#include <driver/gpio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "boards/bread-compact-wifi/config.h"
#include "tof0200c.h"

#define TAG "SMART_CAR"

// 全局 ToF 传感器实例
static TOF0200C tof_sensor;

bool SmartCar::initialized = false;
car_mode_t SmartCar::current_mode = CAR_MODE_MANUAL;
TaskHandle_t SmartCar::control_task_handle = nullptr;
QueueHandle_t SmartCar::command_queue = nullptr;

// 模拟 ToF 传感器读数 (实际需要接真实传感器)
static int16_t simulated_tof_distance = 1000;

// 设置模拟距离 (用于测试)
void SmartCar_SetTestDistance(int16_t mm) {
    simulated_tof_distance = mm;
}

// 获取 ToF 距离 (mm)
static int16_t get_tof_distance() {
    // 使用真实 ToF 传感器读取
    return tof_sensor.ReadDistance();
}

// 初始化GPIO
bool SmartCar::Init() {
    if (initialized) {
        return true;
    }
    
    gpio_config_t io_conf = {};
    
    // 配置左电机引脚
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << MOTOR_LEFT_IN1) | (1ULL << MOTOR_LEFT_IN2);
    gpio_config(&io_conf);
    
    // 配置右电机引脚
    io_conf.pin_bit_mask = (1ULL << MOTOR_RIGHT_IN3) | (1ULL << MOTOR_RIGHT_IN4);
    gpio_config(&io_conf);
    
    // 创建命令队列
    command_queue = xQueueCreate(10, sizeof(motor_action_t));
    if (command_queue == nullptr) {
        ESP_LOGE(TAG, "Failed to create command queue");
        return false;
    }
    
    // 初始化 ToF 传感器
    if (tof_sensor.Init()) {
        ESP_LOGI(TAG, "ToF sensor initialized successfully");
    } else {
        ESP_LOGW(TAG, "ToF sensor init failed, using manual mode only");
    }
    
    // 初始停止
    Stop();
    
    initialized = true;
    ESP_LOGI(TAG, "Smart Car initialized");
    ESP_LOGI(TAG, "Motor pins: L(%d,%d) R(%d,%d)", MOTOR_LEFT_IN1, MOTOR_LEFT_IN2, MOTOR_RIGHT_IN3, MOTOR_RIGHT_IN4);
    
    return true;
}

// 停止
void SmartCar::Stop() {
    gpio_set_level(MOTOR_LEFT_IN1, 0);
    gpio_set_level(MOTOR_LEFT_IN2, 0);
    gpio_set_level(MOTOR_RIGHT_IN3, 0);
    gpio_set_level(MOTOR_RIGHT_IN4, 0);
    ESP_LOGD(TAG, "Stop");
}

// 前进
void SmartCar::Forward() {
    // 左电机正转
    gpio_set_level(MOTOR_LEFT_IN1, 1);
    gpio_set_level(MOTOR_LEFT_IN2, 0);
    // 右电机正转
    gpio_set_level(MOTOR_RIGHT_IN3, 1);
    gpio_set_level(MOTOR_RIGHT_IN4, 0);
    ESP_LOGI(TAG, "Forward");
}

// 后退
void SmartCar::Backward() {
    // 左电机反转
    gpio_set_level(MOTOR_LEFT_IN1, 0);
    gpio_set_level(MOTOR_LEFT_IN2, 1);
    // 右电机反转
    gpio_set_level(MOTOR_RIGHT_IN3, 0);
    gpio_set_level(MOTOR_RIGHT_IN4, 1);
    ESP_LOGI(TAG, "Backward");
}

// 左转
void SmartCar::TurnLeft() {
    // 左电机停止，右电机正转
    gpio_set_level(MOTOR_LEFT_IN1, 0);
    gpio_set_level(MOTOR_LEFT_IN2, 0);
    gpio_set_level(MOTOR_RIGHT_IN3, 1);
    gpio_set_level(MOTOR_RIGHT_IN4, 0);
    ESP_LOGI(TAG, "Turn Left");
}

// 右转
void SmartCar::TurnRight() {
    // 左电机正转，右电机停止
    gpio_set_level(MOTOR_LEFT_IN1, 1);
    gpio_set_level(MOTOR_LEFT_IN2, 0);
    gpio_set_level(MOTOR_RIGHT_IN3, 0);
    gpio_set_level(MOTOR_RIGHT_IN4, 0);
    ESP_LOGI(TAG, "Turn Right");
}

// 执行指定动作
void SmartCar::Execute(motor_action_t action) {
    switch (action) {
        case MOTOR_STOP:
            Stop();
            break;
        case MOTOR_FORWARD:
            Forward();
            break;
        case MOTOR_BACKWARD:
            Backward();
            break;
        case MOTOR_TURN_LEFT:
            TurnLeft();
            break;
        case MOTOR_TURN_RIGHT:
            TurnRight();
            break;
    }
}

// 执行动作并延时
void SmartCar::ExecuteWithDelay(motor_action_t action, uint32_t ms) {
    Execute(action);
    if (ms > 0) {
        vTaskDelay(pdMS_TO_TICKS(ms));
        Stop();
    }
}

// 设置智能车模式
void SmartCar::SetMode(car_mode_t mode) {
    current_mode = mode;
    ESP_LOGI(TAG, "Mode changed to: %d", mode);
    
    // 根据模式启动/停止控制任务
    if (mode == CAR_MODE_MANUAL) {
        StopControlTask();
    } else {
        StartControlTask();
    }
}

// 获取当前模式
car_mode_t SmartCar::GetMode() {
    return current_mode;
}

// 智能控制任务
static void car_control_task(void* param) {
    ESP_LOGI(TAG, "Car control task started");
    
    while (true) {
        car_mode_t mode = SmartCar::GetMode();
        int16_t distance = get_tof_distance();
        
        switch (mode) {
            case CAR_MODE_OBSTACLE_AVOID: {
                // 避障模式
                if (distance > 0 && distance < TOF_OBSTACLE_THRESHOLD_MM) {
                    // 检测到障碍物，后退并转向
                    ESP_LOGI(TAG, "Obstacle detected at %dmm, avoiding...", distance);
                    SmartCar::Backward();
                    vTaskDelay(pdMS_TO_TICKS(500));
                    SmartCar::TurnRight();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    SmartCar::Stop();
                } else {
                    // 前进
                    SmartCar::Forward();
                }
                vTaskDelay(pdMS_TO_TICKS(100));
                break;
            }
            
            case CAR_MODE_FOLLOW: {
                // 跟随模式
                if (distance > 0 && distance < TOF_OBSTACLE_THRESHOLD_MM) {
                    // 太近，后退
                    SmartCar::Backward();
                    ESP_LOGI(TAG, "Following: too close (%dmm)", distance);
                } else if (distance > TOF_OBSTACLE_THRESHOLD_MM && distance < 500) {
                    // 距离合适，前进
                    SmartCar::Forward();
                    ESP_LOGI(TAG, "Following: moving forward (%dmm)", distance);
                } else {
                    // 太远，停止
                    SmartCar::Stop();
                    ESP_LOGI(TAG, "Following: target out of range (%dmm)", distance);
                }
                vTaskDelay(pdMS_TO_TICKS(100));
                break;
            }
            
            case CAR_MODE_EDGE_DETECT: {
                // 边缘检测模式
                if (distance > 0 && distance < 80) {
                    // 边缘/悬空，停止并后退
                    ESP_LOGI(TAG, "Edge detected at %dmm, retreating!", distance);
                    SmartCar::Stop();
                    vTaskDelay(pdMS_TO_TICKS(100));
                    SmartCar::Backward();
                    vTaskDelay(pdMS_TO_TICKS(300));
                    SmartCar::TurnRight();
                    vTaskDelay(pdMS_TO_TICKS(200));
                    SmartCar::Stop();
                } else {
                    SmartCar::Forward();
                }
                vTaskDelay(pdMS_TO_TICKS(100));
                break;
            }
            
            default:
                // 手动模式，等待命令
                vTaskDelay(pdMS_TO_TICKS(500));
                break;
        }
    }
}

// 开始智能控制任务
void SmartCar::StartControlTask() {
    if (control_task_handle != nullptr) {
        return;  // 任务已在运行
    }
    
    xTaskCreate(car_control_task, "car_ctrl", 4096, nullptr, 5, &control_task_handle);
    ESP_LOGI(TAG, "Control task started");
}

// 停止智能控制任务
void SmartCar::StopControlTask() {
    if (control_task_handle != nullptr) {
        vTaskDelete(control_task_handle);
        control_task_handle = nullptr;
        ESP_LOGI(TAG, "Control task stopped");
    }
    Stop();
}

// ============ 表情动作映射实现 ============

// 根据 motor_cmd 执行对应动作
void SmartCar::TriggerMotorEmotion(motor_cmd_t cmd) {
    switch (cmd) {
        case MOTOR_CMD_STOP:
            Stop();
            ESP_LOGI(TAG, "Emotion action: STOP");
            break;
        case MOTOR_CMD_FORWARD:
            ExecuteWithDelay(MOTOR_FORWARD, 1500);
            ESP_LOGI(TAG, "Emotion action: FORWARD");
            break;
        case MOTOR_CMD_BACKWARD:
            ExecuteWithDelay(MOTOR_BACKWARD, 1500);
            ESP_LOGI(TAG, "Emotion action: BACKWARD");
            break;
        case MOTOR_CMD_LEFT:
            ExecuteWithDelay(MOTOR_TURN_LEFT, 800);
            ESP_LOGI(TAG, "Emotion action: LEFT");
            break;
        case MOTOR_CMD_RIGHT:
            ExecuteWithDelay(MOTOR_TURN_RIGHT, 800);
            ESP_LOGI(TAG, "Emotion action: RIGHT");
            break;
        case MOTOR_CMD_DANCE:
            MotorDance();
            ESP_LOGI(TAG, "Emotion action: DANCE");
            break;
        case MOTOR_CMD_EXCITED:
            // 快速三连动：前进→左转→右转
            ESP_LOGI(TAG, "Emotion action: EXCITED");
            ExecuteWithDelay(MOTOR_FORWARD, 400);
            ExecuteWithDelay(MOTOR_TURN_LEFT, 300);
            ExecuteWithDelay(MOTOR_TURN_RIGHT, 300);
            Stop();
            break;
    }
}

// 根据表情名称触发动作
void SmartCar::TriggerMotorEmotion(const char* emotion) {
    if (emotion == nullptr) {
        return;
    }
    
    ESP_LOGI(TAG, "Trigger emotion: %s", emotion);
    
    // 表情动作映射表
    if (strcmp(emotion, "happy") == 0 || strcmp(emotion, "smile") == 0 || 
        strcmp(emotion, "laugh") == 0 || strcmp(emotion, "grin") == 0) {
        // Happy: 前进一下
        TriggerMotorEmotion(MOTOR_CMD_FORWARD);
    }
    else if (strcmp(emotion, "sad") == 0 || strcmp(emotion, "cry") == 0 || 
             strcmp(emotion, "frown") == 0 || strcmp(emotion, "tear") == 0) {
        // Sad: 后退一下
        TriggerMotorEmotion(MOTOR_CMD_BACKWARD);
    }
    else if (strcmp(emotion, "angry") == 0 || strcmp(emotion, "rage") == 0) {
        // Angry: 强烈冲突动 - 后退→前冲
        ESP_LOGI(TAG, "Emotion action: ANGRY (backward→forward)");
        ExecuteWithDelay(MOTOR_BACKWARD, 300);
        ExecuteWithDelay(MOTOR_FORWARD, 400);
        Stop();
    }
    else if (strcmp(emotion, "surprised") == 0 || strcmp(emotion, "shock") == 0 ||
             strcmp(emotion, "astonished") == 0) {
        // Surprised: 突然反应动 - 快速后退→前进
        ESP_LOGI(TAG, "Emotion action: SURPRISED (backward→forward quick)");
        ExecuteWithDelay(MOTOR_BACKWARD, 200);
        ExecuteWithDelay(MOTOR_FORWARD, 300);
        Stop();
    }
    else if (strcmp(emotion, "excited") == 0 || strcmp(emotion, "happy2") == 0) {
        // Excited: 快速三连动（前进→左转→右转）
        TriggerMotorEmotion(MOTOR_CMD_EXCITED);
    }
    else if (strcmp(emotion, "loving") == 0 || strcmp(emotion, "love") == 0 ||
             strcmp(emotion, "heart") == 0 || strcmp(emotion, "affection") == 0) {
        // Loving: 温柔双连动（前进→轻柔左转）
        ESP_LOGI(TAG, "Emotion action: LOVING (forward→gentle left)");
        ExecuteWithDelay(MOTOR_FORWARD, 600);
        ExecuteWithDelay(MOTOR_TURN_LEFT, 500);
        Stop();
    }
    else if (strcmp(emotion, "confused") == 0 || strcmp(emotion, "confusion") == 0 ||
             strcmp(emotion, "puzzled") == 0) {
        // Confused: 犹豫多段动（反复左右转）
        ESP_LOGI(TAG, "Emotion action: CONFUSED (left↔right repeatedly)");
        ExecuteWithDelay(MOTOR_TURN_LEFT, 300);
        ExecuteWithDelay(MOTOR_TURN_RIGHT, 300);
        ExecuteWithDelay(MOTOR_TURN_LEFT, 300);
        ExecuteWithDelay(MOTOR_TURN_RIGHT, 300);
        Stop();
    }
    else if (strcmp(emotion, "neutral") == 0 || strcmp(emotion, "idle") == 0 ||
             strcmp(emotion, "sleepy") == 0) {
        // Neutral: 停止
        TriggerMotorEmotion(MOTOR_CMD_STOP);
    }
    else if (strcmp(emotion, "dancing") == 0 || strcmp(emotion, "dance") == 0 ||
             strcmp(emotion, "party") == 0) {
        // Dancing: 执行完整舞蹈
        TriggerMotorEmotion(MOTOR_CMD_DANCE);
    }
    else {
        // 默认：停止
        ESP_LOGI(TAG, "Unknown emotion '%s', stopping", emotion);
        Stop();
    }
}

// 执行完整8步舞蹈序列
void SmartCar::MotorDance() {
    ESP_LOGI(TAG, "Starting 8-step dance sequence...");
    
    // 8步舞蹈：前进→左转→右转→后退→前进→左转→右转→结束
    
    // Step 1: 前进
    ESP_LOGI(TAG, "Dance Step 1: Forward");
    ExecuteWithDelay(MOTOR_FORWARD, 500);
    
    // Step 2: 左转
    ESP_LOGI(TAG, "Dance Step 2: Turn Left");
    ExecuteWithDelay(MOTOR_TURN_LEFT, 400);
    
    // Step 3: 右转
    ESP_LOGI(TAG, "Dance Step 3: Turn Right");
    ExecuteWithDelay(MOTOR_TURN_RIGHT, 400);
    
    // Step 4: 后退
    ESP_LOGI(TAG, "Dance Step 4: Backward");
    ExecuteWithDelay(MOTOR_BACKWARD, 500);
    
    // Step 5: 前进
    ESP_LOGI(TAG, "Dance Step 5: Forward");
    ExecuteWithDelay(MOTOR_FORWARD, 500);
    
    // Step 6: 左转
    ESP_LOGI(TAG, "Dance Step 6: Turn Left");
    ExecuteWithDelay(MOTOR_TURN_LEFT, 400);
    
    // Step 7: 右转
    ESP_LOGI(TAG, "Dance Step 7: Turn Right");
    ExecuteWithDelay(MOTOR_TURN_RIGHT, 400);
    
    // Step 8: 停止（结束）
    ESP_LOGI(TAG, "Dance Step 8: Stop (END)");
    Stop();
    
    ESP_LOGI(TAG, "Dance sequence completed!");
}
