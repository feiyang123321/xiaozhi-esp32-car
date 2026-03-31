#include "ws2812.h"
#include "boards/bread-compact-wifi/config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include <string.h>

// 使用 RMT 驱动 WS2812
#include "driver/rmt.h"

#define TAG "WS2812"

// RMT 配置
#define RMT_TX_CHANNEL RMT_CHANNEL_0

bool WS2812::initialized = false;
int WS2812::led_count = 0;

// LED 颜色缓冲区
static led_color_t* led_buffer = nullptr;

// HSV 转 RGB
static void hsv_to_rgb(uint16_t h, uint8_t s, uint8_t v, uint8_t* r, uint8_t* g, uint8_t* b) {
    uint8_t region = h / 43;
    uint8_t remainder = (h % 43) * 6;
    uint8_t p = (v * (255 - s)) / 255;
    uint8_t q = (v * (255 - (s * remainder) / 255)) / 255;
    uint8_t t = (v * (255 - (s * (255 - remainder)) / 255)) / 255;
    
    switch (region) {
        case 0: *r = v; *g = t; *b = p; break;
        case 1: *r = q; *g = v; *b = p; break;
        case 2: *r = p; *g = v; *b = t; break;
        case 3: *r = p; *g = q; *b = v; break;
        case 4: *r = t; *g = p; *b = v; break;
        default: *r = v; *g = p; *b = q; break;
    }
}

// 初始化 WS2812 LED
bool WS2812::Init(gpio_num_t pin, int count) {
    if (initialized) {
        return true;
    }
    
    led_count = count;
    
    // 分配 LED 缓冲区
    led_buffer = (led_color_t*)malloc(sizeof(led_color_t) * count);
    if (led_buffer == nullptr) {
        ESP_LOGE(TAG, "Failed to allocate LED buffer");
        return false;
    }
    memset(led_buffer, 0, sizeof(led_color_t) * count);
    
    // 配置 RMT
    rmt_config_t config = RMT_DEFAULT_CONFIG_TX(pin, RMT_TX_CHANNEL);
    config.clk_div = 2;  // 80MHz / 2 = 40MHz
    
    // WS2812 时序: T0H=0.35us, T1H=0.9us, T0L=0.9us, T1L=0.35us
    // 在 40MHz 时: T0H=14 ticks, T1H=36 ticks, T0L=36 ticks, T1L=14 ticks
    config.tx_config.carrier_en = false;
    config.tx_config.loop_en = false;
    config.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;
    
    if (rmt_config(&config) != ESP_OK) {
        ESP_LOGE(TAG, "RMT config failed");
        free(led_buffer);
        return false;
    }
    
    if (rmt_driver_install(config.channel, 0, 0) != ESP_OK) {
        ESP_LOGE(TAG, "RMT driver install failed");
        free(led_buffer);
        return false;
    }
    
    initialized = true;
    ESP_LOGI(TAG, "WS2812 initialized on GPIO %d, %d LEDs", pin, count);
    
    // 清除所有 LED
    Clear();
    Show();
    
    return true;
}

// 设置单个 LED 颜色
void WS2812::SetPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (!initialized || index >= (uint16_t)led_count || led_buffer == nullptr) {
        return;
    }
    // WS2812 使用 GRB 顺序
    led_buffer[index].r = g;
    led_buffer[index].g = r;
    led_buffer[index].b = b;
}

// 设置单个 LED 颜色 (led_color_t)
void WS2812::SetPixel(uint16_t index, led_color_t color) {
    SetPixel(index, color.r, color.g, color.b);
}

// 填充所有 LED
void WS2812::Fill(uint8_t r, uint8_t g, uint8_t b) {
    if (!initialized || led_buffer == nullptr) return;
    for (int i = 0; i < led_count; i++) {
        led_buffer[i].r = g;
        led_buffer[i].g = r;
        led_buffer[i].b = b;
    }
}

// 填充所有 LED (led_color_t)
void WS2812::Fill(led_color_t color) {
    Fill(color.r, color.g, color.b);
}

// 清除所有 LED
void WS2812::Clear() {
    Fill(0, 0, 0);
}

// 发送数据到 LED
static void send_data(led_color_t* data, int count) {
    if (!WS2812::initialized || data == nullptr || count == 0) return;
    
    // 构建 RMT 符号
    rmt_item32_t* rmt_data = (rmt_item32_t*)malloc(sizeof(rmt_item32_t) * count * 8);
    if (rmt_data == nullptr) return;
    
    int idx = 0;
    for (int i = 0; i < count; i++) {
        for (int j = 7; j >= 0; j--) {
            uint8_t bit = (data[i].r >> j) & 0x01;
            // T0H=14, T0L=36; T1H=36, T1L=14
            rmt_data[idx].duration0 = bit ? 36 : 14;
            rmt_data[idx].level0 = 1;
            rmt_data[idx].duration1 = bit ? 14 : 36;
            rmt_data[idx].level1 = 0;
            idx++;
            
            bit = (data[i].g >> j) & 0x01;
            rmt_data[idx].duration0 = bit ? 36 : 14;
            rmt_data[idx].level0 = 1;
            rmt_data[idx].duration1 = bit ? 14 : 36;
            rmt_data[idx].level1 = 0;
            idx++;
            
            bit = (data[i].b >> j) & 0x01;
            rmt_data[idx].duration0 = bit ? 36 : 14;
            rmt_data[idx].level0 = 1;
            rmt_data[idx].duration1 = bit ? 14 : 36;
            rmt_data[idx].level1 = 0;
            idx++;
        }
    }
    
    // 发送
    rmt_write_items(RMT_TX_CHANNEL, rmt_data, idx, true);
    free(rmt_data);
}

// 显示/刷新
void WS2812::Show() {
    if (!initialized || led_buffer == nullptr) return;
    send_data(led_buffer, led_count);
}

// 彩虹效果
void WS2812::Rainbow(uint16_t delay_ms) {
    if (!initialized) return;
    
    for (int j = 0; j < 256; j++) {
        for (int i = 0; i < led_count; i++) {
            uint16_t hue = (i * 256 / led_count + j) % 256;
            uint8_t r, g, b;
            hsv_to_rgb(hue, 255, 255, &r, &g, &b);
            SetPixel(i, r, g, b);
        }
        Show();
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

// 跑马灯效果
void WS2812::KnightRider(uint16_t delay_ms) {
    if (!initialized) return;
    
    led_color_t red = LED_COLOR_RED;
    int position = 0;
    int direction = 1;
    
    for (int cycle = 0; cycle < 10; cycle++) {
        Clear();
        SetPixel(position, red);
        Show();
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
        
        position += direction;
        if (position >= led_count - 1 || position <= 0) {
            direction *= -1;
        }
    }
    Clear();
    Show();
}

// 呼吸灯效果
void WS2812::Breathing(uint16_t delay_ms) {
    if (!initialized) return;
    
    led_color_t color = LED_COLOR_BLUE;
    
    for (int cycle = 0; cycle < 2; cycle++) {
        // 渐亮
        for (int brightness = 0; brightness <= 255; brightness += 5) {
            Fill((color.r * brightness) / 255,
                 (color.g * brightness) / 255,
                 (color.b * brightness) / 255);
            Show();
            vTaskDelay(pdMS_TO_TICKS(delay_ms));
        }
        // 渐暗
        for (int brightness = 255; brightness >= 0; brightness -= 5) {
            Fill((color.r * brightness) / 255,
                 (color.g * brightness) / 255,
                 (color.b * brightness) / 255);
            Show();
            vTaskDelay(pdMS_TO_TICKS(delay_ms));
        }
    }
}
