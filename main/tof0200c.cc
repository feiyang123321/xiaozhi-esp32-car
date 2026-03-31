#include "tof0200c.h"
#include <esp_log.h>
#include <esp_err.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "TOF0200C"

// VL53L0X 寄存器定义
#define VL53L0X_REG_IDENTIFICATION_MODEL      0x00C0
#define VL53L0X_REG_IDENTIFICATION_REVISION_ID 0x00C2
#define VL53L0X_REG_IDENTIFICATION_ID          0x00C4
#define VL53L0X_REG_SYSTEM_RANGE_START         0x0086
#define VL53L0X_REG_RESULT_RANGE_STATUS         0x0089
#define VL53L0X_REG_RESULT_RANGE_VAL            0x0060

TOF0200C::TOF0200C() : initialized_(false), mode_(TOF_MODE_HIGH_SPEED), shutdown_pin_(GPIO_NUM_NC) {
}

TOF0200C::~TOF0200C() {
}

bool TOF0200C::Init(i2c_port_t i2c_port, gpio_num_t sda, gpio_num_t scl, gpio_num_t shutdown_pin) {
    if (initialized_) {
        return true;
    }
    
    shutdown_pin_ = shutdown_pin;
    
    // 如果有 shutdown 引脚，先拉低再拉高复位
    if (shutdown_pin != GPIO_NUM_NC) {
        gpio_reset_pin(shutdown_pin);
        gpio_set_direction(shutdown_pin, GPIO_MODE_OUTPUT);
        gpio_set_level(shutdown_pin, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level(shutdown_pin, 1);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    
    // 初始化 I2C 总线
    i2c_master_bus_config_t bus_config = {
        .i2c_port = i2c_port,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = 1,
        },
    };

    esp_err_t ret = i2c_new_master_bus(&bus_config, &bus_handle_);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to create I2C bus: %s", esp_err_to_name(ret));
        return false;
    }

    // 添加设备
    i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = TOF0200C_I2C_ADDR,
        .scl_speed_hz = 100000,
    };

    ret = i2c_master_bus_add_device(bus_handle_, &dev_config, &dev_handle_);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add device: %s", esp_err_to_name(ret));
        return false;
    }
    
    // 等待传感器就绪
    vTaskDelay(pdMS_TO_TICKS(50));
    
    initialized_ = true;
    ESP_LOGI(TAG, "TOF0200C initialized successfully");
    
    return true;
}

bool TOF0200C::SetMode(tof_mode_t mode) {
    if (!initialized_) {
        return false;
    }
    
    mode_ = mode;
    
    // 配置不同模式的寄存器
    uint8_t reg_data[4] = {0};
    
    switch (mode) {
        case TOF_MODE_HIGH_SPEED:
            // 高速模式
            reg_data[0] = 0xFF;
            reg_data[1] = 0x01;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0x00;
            reg_data[1] = 0x14;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0xFF;
            reg_data[1] = 0x00;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            break;
            
        case TOF_MODE_HIGH_ACCURACY:
            // 高精度模式
            reg_data[0] = 0xFF;
            reg_data[1] = 0x01;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0x00;
            reg_data[1] = 0x14;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0xFF;
            reg_data[1] = 0x00;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            break;
            
        case TOF_MODE_LONG_RANGE:
            // 长距离模式
            reg_data[0] = 0xFF;
            reg_data[1] = 0x01;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0x00;
            reg_data[1] = 0x14;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0xFF;
            reg_data[1] = 0x01;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0x09;
            reg_data[1] = 0x00;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            reg_data[0] = 0xFF;
            reg_data[1] = 0x00;
            i2c_master_transmit(dev_handle_, reg_data, 2, pdMS_TO_TICKS(10));
            break;
    }
    
    return true;
}

int16_t TOF0200C::ReadDistance() {
    if (!initialized_) {
        return -1;
    }
    
    // 启动测距
    uint8_t start_cmd = VL53L0X_REG_SYSTEM_RANGE_START;
    esp_err_t ret = i2c_master_transmit(dev_handle_, &start_cmd, 1, pdMS_TO_TICKS(10));
    if (ret != ESP_OK) {
        return -1;
    }
    
    // 等待测距完成
    vTaskDelay(pdMS_TO_TICKS(20));
    
    // 读取测距结果
    uint8_t reg_addr = VL53L0X_REG_RESULT_RANGE_VAL;
    uint8_t data[2] = {0};
    ret = i2c_master_transmit_receive(dev_handle_, &reg_addr, 1, data, 2, pdMS_TO_TICKS(10));
    if (ret != ESP_OK) {
        return -1;
    }
    
    // 计算距离
    int16_t distance = (data[0] << 8) | data[1];
    
    // 检查状态
    uint8_t status_addr = VL53L0X_REG_RESULT_RANGE_STATUS;
    uint8_t status = 0;
    ret = i2c_master_transmit_receive(dev_handle_, &status_addr, 1, &status, 1, pdMS_TO_TICKS(10));
    if (ret != ESP_OK || (status & 0x01) == 0) {
        return -1;
    }
    
    return distance;
}

tof_status_t TOF0200C::GetStatus() {
    if (!initialized_) {
        return TOF_STATUS_FAIL;
    }
    
    uint8_t reg_addr = VL53L0X_REG_RESULT_RANGE_STATUS;
    uint8_t status = 0;
    esp_err_t ret = i2c_master_transmit_receive(dev_handle_, &reg_addr, 1, &status, 1, pdMS_TO_TICKS(10));
    
    if (ret != ESP_OK) {
        return TOF_STATUS_FAIL;
    }
    
    if ((status & 0x01) == 0) {
        return TOF_STATUS_OUT_OF_RANGE;
    }
    
    return TOF_STATUS_OK;
}

bool TOF0200C::IsHealthy() {
    if (!initialized_) {
        return false;
    }
    
    // 读取传感器 ID
    uint8_t reg_addr = VL53L0X_REG_IDENTIFICATION_MODEL;
    uint8_t id = 0;
    esp_err_t ret = i2c_master_transmit_receive(dev_handle_, &reg_addr, 1, &id, 1, pdMS_TO_TICKS(10));
    
    return (ret == ESP_OK && id == 0xEE);
}
