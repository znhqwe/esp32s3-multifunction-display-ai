// 包含WifiBoard类头文件，提供基础板级功能
#include "wifi_board.h"
// 包含ES8388音频编解码器头文件
#include "es8388_audio_codec.h"
// 包含LCD显示类头文件
#include "display/lcd_display.h"
// 包含应用程序类头文件
#include "application.h"
// 包含按钮类头文件
#include "button.h"
// 包含配置类头文件
#include "config.h"
// 包含I2C设备基类头文件
#include "i2c_device.h"
// 包含物联网设备管理器头文件
#include "iot/thing_manager.h"
// 包含单LED控制类头文件
#include "led/single_led.h"

// 包含ESP32日志功能头文件
#include <esp_log.h>
// 包含ESP32 LCD面板厂商扩展头文件
#include <esp_lcd_panel_vendor.h>
// 包含I2C主机驱动头文件
#include <driver/i2c_master.h>
// 包含SPI通用驱动头文件
#include <driver/spi_common.h>
// 包含WiFi Station模式头文件
#include <wifi_station.h>
// 复用原工程(teamwork03)已创建的I2C总线句柄(GPIO41/42, bus 0, 挂载xl9555+音频codec)
#include "myiic.h"
// 定义当前文件的日志标签
#define TAG "atk_dnesp32s3"

// 声明普慧字体(20号,4字节对齐)
LV_FONT_DECLARE(font_puhui_20_4);
// 声明Font Awesome图标字体(20号,4字节对齐)
LV_FONT_DECLARE(font_awesome_20_4);

// 定义XL9555芯片控制类，继承自I2cDevice
class XL9555 : public I2cDevice {
// 公共成员函数
public:
    // 构造函数：初始化XL9555设备
    // 参数i2c_bus：I2C总线句柄，addr：I2C设备地址
    XL9555(i2c_master_bus_handle_t i2c_bus, uint8_t addr) : I2cDevice(i2c_bus, addr) {
        // 写入配置寄存器0x06，值0x03
        WriteReg(0x06, 0x03);
        // 写入配置寄存器0x07，值0xF0
        WriteReg(0x07, 0xF0);
    }

    // 设置指定输出引脚的电平状态
    // 参数bit：引脚编号(0-15)，level：电平状态(0低电平/1高电平)
    void SetOutputState(uint8_t bit, uint8_t level) {
        // 存储读取到的寄存器数据
        uint16_t data;
        // 判断引脚是否属于低8位(0-7)
        if (bit < 8) {
            // 读取输出端口0寄存器(0x02)
            data = ReadReg(0x02);
        } else {
            // 读取输出端口1寄存器(0x03)
            data = ReadReg(0x03);
            // 计算高8位引脚在寄存器内的偏移(8-15 -> 0-7)
            bit -= 8;
        }

        // 清除目标位并设置新电平
        data = (data & ~(1 << bit)) | (level << bit);

        // 判断引脚是否属于低8位(0-7)
        if (bit < 8) {
            // 写入输出端口0寄存器(0x02)
            WriteReg(0x02, data);
        } else {
            // 写入输出端口1寄存器(0x03)
            WriteReg(0x03, data);
        }
    }
};


// 定义atk_dnesp32s3开发板类，继承自WifiBoard
class atk_dnesp32s3 : public WifiBoard {
// 私有成员变量
private:
    // I2C主机总线句柄
    i2c_master_bus_handle_t i2c_bus_;
    // 启动按钮对象(BOOT按键)
    Button boot_button_;
    // LCD显示对象指针
    LcdDisplay* display_;
    // XL9555芯片控制对象指针
    XL9555* xl9555_;
    // ST7789面板IO/面板句柄(供Stop释放SPI2/LCD)
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    
    // 初始化I2C总线及外设
    void InitializeI2c() {
        // 复用原工程(teamwork03)已创建的I2C总线句柄(I2C bus 0, GPIO41/42),
        // 同一总线上已挂载xl9555按键, 此处不再重复创建, 避免"bus already acquired"崩溃
        i2c_bus_ = bus_handle;

        // 初始化XL9555芯片(I2C地址0x20, 用于LCD背光/电源控制)
        xl9555_ = new XL9555(i2c_bus_, 0x20);
    }

    // 初始化SPI总线
    void InitializeSpi() {
        // 定义SPI总线配置结构体
        spi_bus_config_t buscfg = {};
        // 设置MOSI引脚为LCD_MOSI_PIN
        buscfg.mosi_io_num = LCD_MOSI_PIN;
        // MISO引脚未使用(GPIO_NUM_NC表示无效引脚)
        buscfg.miso_io_num = GPIO_NUM_NC;
        // 设置SCLK引脚为LCD_SCLK_PIN
        buscfg.sclk_io_num = LCD_SCLK_PIN;
        // QuadWP引脚未使用
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        // QuadHD引脚未使用
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        // 设置最大传输大小为屏幕像素数*2字节(16位色)
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        // 初始化SPI2_HOST总线，使用DMA自动通道
        ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    // 初始化按钮功能
    void InitializeButtons() {
        // 注册BOOT按钮点击事件回调
        boot_button_.OnClick([this]() {
            // 获取应用程序单例
            auto& app = Application::GetInstance();
            // 如果设备处于启动状态且WiFi未连接，则重置WiFi配置
            if (app.GetDeviceState() == kDeviceStateStarting && !WifiStation::GetInstance().IsConnected()) {
                ResetWifiConfiguration();
            }
        });
        // 注册BOOT按钮按下事件回调：开始语音监听
        boot_button_.OnPressDown([this]() {
            Application::GetInstance().StartListening();
        });
        // 注册BOOT按钮释放事件回调：停止语音监听
        boot_button_.OnPressUp([this]() {
            Application::GetInstance().StopListening();
        });
    }

    // 初始化ST7789 LCD显示屏
    void InitializeSt7789Display() {
        // LCD面板IO句柄(未初始化)
        esp_lcd_panel_io_handle_t panel_io = nullptr;
        // LCD面板句柄(未初始化)
        esp_lcd_panel_handle_t panel = nullptr;
        // 打印调试日志：安装面板IO
        ESP_LOGD(TAG, "Install panel IO");
        
        // 定义LCD面板SPI IO配置结构体
        esp_lcd_panel_io_spi_config_t io_config = {};
        // 设置CS引脚为LCD_CS_PIN
        io_config.cs_gpio_num = LCD_CS_PIN;
        // 设置DC引脚为LCD_DC_PIN
        io_config.dc_gpio_num = LCD_DC_PIN;
        // SPI模式0(CPOL=0, CPHA=0)
        io_config.spi_mode = 0;
        // 像素时钟频率20MHz
        io_config.pclk_hz = 20 * 1000 * 1000;
        // 传输队列深度7
        io_config.trans_queue_depth = 7;
        // LCD命令位宽8位
        io_config.lcd_cmd_bits = 8;
        // LCD参数位宽8位
        io_config.lcd_param_bits = 8;
        // 创建LCD面板SPI IO接口
        esp_lcd_new_panel_io_spi(SPI2_HOST, &io_config, &panel_io);
        panel_io_ = panel_io;   // 保存面板IO句柄(供Stop释放)

        // 打印调试日志：安装LCD驱动
        ESP_LOGD(TAG, "Install LCD driver");
        // 定义LCD面板设备配置结构体
        esp_lcd_panel_dev_config_t panel_config = {};
        // 复位引脚未使用(GPIO_NUM_NC)
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        // RGB颜色顺序为RGB
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        // 像素位宽16位
        panel_config.bits_per_pixel = 16;
        // RGB数据字节序为大端模式
        panel_config.data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        // 创建ST7789面板驱动
        esp_lcd_new_panel_st7789(panel_io, &panel_config, &panel);
        panel_ = panel;   // 保存面板句柄(供Stop释放)
        
        // 复位LCD面板
        esp_lcd_panel_reset(panel);
        // 设置XL9555引脚8输出高电平(背光控制)
        xl9555_->SetOutputState(8, 1);
        // 设置XL9555引脚2输出低电平(显示屏电源控制)
        xl9555_->SetOutputState(2, 0);

        // 初始化LCD面板
        esp_lcd_panel_init(panel);
        // 反转显示颜色
        esp_lcd_panel_invert_color(panel, true);
        // 交换XY轴(根据屏幕旋转需求)
        esp_lcd_panel_swap_xy(panel, DISPLAY_SWAP_XY); 
        // 镜像显示(根据屏幕安装方向)
        esp_lcd_panel_mirror(panel, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y);
        
        // 创建LcdDisplay对象，配置显示参数
        display_ = new LcdDisplay(panel_io, panel, DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT,
                                    DISPLAY_WIDTH, DISPLAY_HEIGHT, DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY,
                                    {
                                        // 设置文本字体为普慧字体
                                        .text_font = &font_puhui_20_4,
                                        // 设置图标字体为Font Awesome
                                        .icon_font = &font_awesome_20_4,
                                        // 初始化emoji字体
                                        .emoji_font = font_emoji_64_init(),
                                    });
    }

    // 物联网设备初始化，注册AI可见设备
    void InitializeIot() {
        // 获取设备管理器单例
        auto& thing_manager = iot::ThingManager::GetInstance();
        // 创建Speaker设备并添加到管理器
        thing_manager.AddThing(iot::CreateThing("Speaker"));

    }

// 公共成员函数
public:
    // 构造函数：初始化启动按钮
    atk_dnesp32s3() : boot_button_(BOOT_BUTTON_GPIO) {
        // 初始化I2C总线
        InitializeI2c();
        // 初始化SPI总线
        InitializeSpi();
        // 初始化ST7789显示屏
        InitializeSt7789Display();
        // 初始化按钮
        InitializeButtons();
        // 初始化物联网设备
        InitializeIot();
    }

    // 重写获取LED设备接口
    virtual Led* GetLed() override {
        // 创建内置LED对象(静态变量，仅初始化一次)
        static SingleLed led(BUILTIN_LED_GPIO);
        // 返回LED对象指针
        return &led;
    }

    // 重写获取音频编解码器接口
    virtual AudioCodec* GetAudioCodec() override {
        // 创建ES8388音频编解码器对象(静态变量，仅初始化一次)
        static Es8388AudioCodec audio_codec(
            i2c_bus_, 
            I2C_NUM_0, 
            AUDIO_INPUT_SAMPLE_RATE, 
            AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_MCLK, 
            AUDIO_I2S_GPIO_BCLK, 
            AUDIO_I2S_GPIO_WS, 
            AUDIO_I2S_GPIO_DOUT, 
            AUDIO_I2S_GPIO_DIN,
            GPIO_NUM_NC, 
            AUDIO_CODEC_ES8388_ADDR
        );
        // 返回音频编解码器对象指针
        return &audio_codec;
    }

    // 重写获取显示设备接口
    virtual Display* GetDisplay() override {
        // 可重入: 若上次Stop已释放显示, 重新初始化SPI2总线并重建ST7789显示
        if (display_ == nullptr) {
            spi_bus_config_t buscfg = {};
            buscfg.mosi_io_num = LCD_MOSI_PIN;
            buscfg.miso_io_num = GPIO_NUM_NC;
            buscfg.sclk_io_num = LCD_SCLK_PIN;
            buscfg.quadwp_io_num = GPIO_NUM_NC;
            buscfg.quadhd_io_num = GPIO_NUM_NC;
            buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
            spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
            InitializeSt7789Display();
        }
        return display_;
    }

    // 重写停止接口: 释放小智的显示+SPI2/LCD+XL9555, 让出硬件供原工程恢复
    void Stop() override {
        if (display_) { delete display_; display_ = nullptr; }
        if (panel_) { esp_lcd_panel_del(panel_); panel_ = nullptr; }
        if (panel_io_) { esp_lcd_panel_io_del(panel_io_); panel_io_ = nullptr; }
        spi_bus_free(SPI2_HOST);
        if (xl9555_) { delete xl9555_; xl9555_ = nullptr; }
    }

};

// 声明当前板型为atk_dnesp32s3，供系统识别
DECLARE_BOARD(atk_dnesp32s3);