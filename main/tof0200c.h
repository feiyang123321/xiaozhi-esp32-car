#ifndef _TOF0200C_H_
#define _TOF0200C_H_

#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <stdint.h>

// TOF0200C 默认 I2C 地址 (VL53L0X)
#define TOF0200C_I2C_ADDR 0x29

// 测量模式
typedef enum {
    TOF_MODE_HIGH_SPEED = 0,    // 高速模式
    TOF_MODE_HIGH_ACCURACY,    // 高精度模式
    TOF_MODE_LONG_RANGE,       // 长距离模式
} tof_mode_t;

// 测距状态
typedef enum {
    TOF_STATUS_OK = 0,
    TOF_STATUS_FAIL = 1,
    TOF_STATUS_OUT_OF_RANGE = 2,
} tof_status_t;

// TOF0200C 传感器类
class TOF0200C {
private:
    i2c_master_bus_handle_t bus_handle_;
    i2c_master_dev_handle_t dev_handle_;
    bool initialized_;
    tof_mode_t mode_;
    
    // 传感器配置
    gpio_num_t shutdown_pin_;
    
public:
    TOF0200C();
    ~TOF0200C();
    
    // 初始化传感器
    // i2c_port: I2C 端口号
    // sda: SDA 引脚
    // scl: SCL 引脚
    // shutdown_pin: 关机引脚 (可选, -1 表示不使用)
    bool Init(i2c_port_t i2c_port = I2C_NUM_0, gpio_num_t sda = GPIO_NUM_NC, 
              gpio_num_t scl = GPIO_NUM_NC, gpio_num_t shutdown_pin = GPIO_NUM_NC);
    
    // 设置测量模式
    bool SetMode(tof_mode_t mode);
    
    // 读取距离 (毫米)
    // 返回值: 实际距离 (mm), -1 表示错误
    int16_t ReadDistance();
    
    // 获取传感器状态
    tof_status_t GetStatus();
    
    // 检查传感器是否正常
    bool IsHealthy();
};

#endif // _TOF0200C_H_
