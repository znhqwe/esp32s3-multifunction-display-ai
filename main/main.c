/**
 * @file        main.c
 * @brief       正点原子DNESP32S3 串口+按键 多功能显示控制程序
 *              功能模块:
 *              开机界面 -> 锁屏(BOOT解锁) -> 主菜单(KEY0/1/2/3选择) ->
 *              功能一:图片显示 | 功能二:颜色显示 | 功能三:文字显示
 * @author      第3组 曾锘铧，陈严懿，陈佩怡
 */
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"      /* 延迟函数头文件 */
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "spilcd.h"
#include "xl9555.h"
#include "pic_office.h"
#include "pic_rbc.h"
#include "pic_rc.h"
#include "FontDotMatrix32.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* 小智AI聊天融合入口/出口(定义于application.cc, extern "C") */
extern void ai_chat_start(void);
extern void ai_chat_stop(void);

/* 创建存放设备句柄的变量 */
spi_device_handle_t handle;

/* ==================== 原有代码 ==================== */
void led_init(void)
{
    gpio_config_t led = {0};
    led.pin_bit_mask    = 1ull << GPIO_NUM_1;
    led.mode            = GPIO_MODE_INPUT_OUTPUT;
    led.pull_up_en      = GPIO_PULLUP_ENABLE;
    led.pull_down_en    = GPIO_PULLDOWN_DISABLE;
    led.intr_type       = GPIO_INTR_DISABLE;
    gpio_config(&led);
}

void key_init(void)
{
    gpio_config_t key = {0};
    key.pin_bit_mask    = 1ull << GPIO_NUM_0;
    key.mode            = GPIO_MODE_INPUT;
    key.pull_up_en      = GPIO_PULLUP_ENABLE;
    key.pull_down_en    = GPIO_PULLDOWN_DISABLE;
    key.intr_type       = GPIO_INTR_DISABLE;
    gpio_config(&key);
}

void IRAM_ATTR exit_handler(void *arg)
{
    uint32_t gpio_num = (uint32_t)arg;
    if (gpio_num == GPIO_NUM_0)
    {
        gpio_set_level(GPIO_NUM_1, !gpio_get_level(GPIO_NUM_1));
    }
}

void exit_init(void)
{
    gpio_config_t exit = {0};
    exit.pin_bit_mask    = 1ull << GPIO_NUM_0;
    exit.mode            = GPIO_MODE_INPUT;
    exit.pull_up_en      = GPIO_PULLUP_ENABLE;
    exit.pull_down_en    = GPIO_PULLDOWN_DISABLE;
    exit.intr_type       = GPIO_INTR_NEGEDGE;
    gpio_config(&exit);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(GPIO_NUM_0, exit_handler, (void *)GPIO_NUM_0);
}

void uart_init(void)
{
    uart_config_t uart = {0};
    uart.baud_rate              = 115200;
    uart.data_bits              = UART_DATA_8_BITS;
    uart.parity                 = UART_PARITY_DISABLE;
    uart.stop_bits              = UART_STOP_BITS_1;
    uart.flow_ctrl              = UART_HW_FLOWCTRL_DISABLE;
    uart.source_clk             = UART_SCLK_APB;
    uart.rx_flow_ctrl_thresh    = 122;
    uart_param_config(UART_NUM_0, &uart);

    uart_set_pin(UART_NUM_0, GPIO_NUM_43, GPIO_NUM_44, -1, -1);

    uart_driver_install(UART_NUM_0, 1024 * 2, 1024 * 2, 20, NULL, 0);
}

void spi_init(void)
{
    spi_bus_config_t spi = {0};
    spi.miso_io_num     = GPIO_NUM_13;
    spi.mosi_io_num     = GPIO_NUM_11;
    spi.sclk_io_num     = GPIO_NUM_12;
    spi.quadwp_io_num   = -1;
    spi.quadhd_io_num   = -1;
    spi.max_transfer_sz = 320 * 240 * 2;
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &spi, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {0};
    dev.clock_speed_hz  = 20 * 1000 * 1000;
    dev.mode            = 0;
    dev.spics_io_num    = GPIO_NUM_2;
    dev.queue_size      = 7;
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev, &handle));
}

/* ==================== 系统状态机 ==================== */
typedef enum {
    ST_BOOT,      /* 开机界面 */
    ST_LOCK,      /* 锁屏 */
    ST_LOGIN,     /* 拓展:账号密码解锁 */
    ST_MENU,      /* 主菜单 */
    ST_PICTURE,   /* 功能一:图片 */
    ST_COLOR,     /* 功能二:颜色 */
    ST_TEXT,      /* 功能三:文字 */
    ST_CHAT       /* 功能四:AI聊天(小智) */
} sys_state_t;

static sys_state_t g_state = ST_BOOT;
static int g_pic_index = 0;                 /* 当前图片索引 0/1/2 */
static int g_pwd_step = 0;                  /* 密码输入进度 0~3 */
static int g_pwd_wrong = 0;                 /* 密码错误标志 */
static uint8_t edge_prev[4] = {1, 1, 1, 1}; /* 按键边沿检测: 各KEY上一次电平(1=松开), 全局统一使用 */
static int g_pic_scale = 0;                 /* 图片比例 0=全屏 1=半屏 2=缩略浏览 */

/* 文字显示配置 */
static uint32_t g_txt_x = 10, g_txt_y = 10; /* 文字位置 */
static uint32_t g_txt_fc = RED;             /* 文字颜色 */
static uint32_t g_txt_bc = WHITE;           /* 文字背景色 */
static uint32_t g_txt_size = 16;            /* 字号 16/32 */
static char g_txt_buf[64] = "Hi im Luna";/* 文字内容(16号字库含477常用字+ASCII) */

/* ==================== 功能一:图片显示(含缩略浏览+图片个数) ==================== */
static const unsigned char *g_pic_data[3] = {
    g_image_office_320x240, g_image_rbc_320x240, g_image_rc_320x240
};

static void show_picture(int idx)
{
    char title[24];
    const unsigned char *img = g_pic_data[idx];
    spilcd_clear(BLACK);

    if (g_pic_scale == 2)      /* 缩略浏览: 3张80x60并排, 黄框高亮当前, 左上角图片个数 */
    {
        for (int i = 0; i < 3; i++)
            lcd_display_picture_scaled(20 + i * 100, 80, 80, 60, g_pic_data[i], 320, 240);
        spilcd_draw_rectangle(20 + idx * 100, 80, 20 + idx * 100 + 79, 139, YELLOW);
        sprintf(title, "图片 %d/3", idx + 1);
        spilcd_show_string(6, 4, 320, 240, 16, title, YELLOW);
    }
    else if (g_pic_scale == 1) /* 半屏 160x120 居中显示 */
    {
        lcd_display_picture_scaled(80, 60, 160, 120, img, 320, 240);
        sprintf(title, "图片 %d/3", idx + 1);
        spilcd_show_string(6, 4, 320, 240, 16, title, YELLOW);
    }
    else                       /* 全屏 320x240 */
    {
        lcd_display_picture(0, 0, 320, 240, (uint8_t *)img);
        sprintf(title, "图片 %d/3", idx + 1);
        spilcd_show_string(6, 4, 320, 240, 16, title, YELLOW);
    }
}

/* ==================== 功能二:颜色显示 ==================== */
static uint16_t parse_color(const char *s)
{
    if (strstr(s, "红") || strstr(s, "red")) return RED;
    if (strstr(s, "绿") || strstr(s, "green")) return GREEN;
    if (strstr(s, "蓝") || strstr(s, "blue")) return BLUE;
    if (strstr(s, "白") || strstr(s, "white")) return WHITE;
    if (strstr(s, "黑") || strstr(s, "black")) return BLACK;
    if (strstr(s, "黄") || strstr(s, "yellow")) return YELLOW;
    if (strstr(s, "青") || strstr(s, "cyan")) return CYAN;
    if (strstr(s, "洋红") || strstr(s, "magenta")) return MAGENTA;
    if (strstr(s, "紫") || strstr(s, "purple")) return 0xF81F;
    if (strstr(s, "橙") || strstr(s, "orange")) return 0xFD20;
    if (strstr(s, "灰") || strstr(s, "gray")) return GRAY;
    return 0xFFFF;   /* 默认白色 */
}

/* ==================== 功能三:文字显示 ==================== */
static void show_text(void)
{
    /* 用背景色清屏, 再以spilcd_show_string透明显示 */
    spilcd_clear(g_txt_bc);
    spilcd_show_string(g_txt_x, g_txt_y, 320, 240, g_txt_size, g_txt_buf, g_txt_fc);
}

/* ==================== 界面绘制 ==================== */
static void show_boot(void)
{
    spilcd_clear(BLUE);
    spilcd_show_string(65, 70, 320, 240, 32, "Luna", YELLOW);
    spilcd_show_string(75, 145, 320, 240, 32, "欢迎使用系统", CYAN);
}

static void show_lock(void)
{
    spilcd_clear(DARKBLUE);
    spilcd_show_string(95, 95, 320, 240, 32, "已锁定", WHITE);
    spilcd_show_string(25, 160, 320, 240, 16, "按BOOT键解除屏锁", CYAN);
}

/* ==================== 账号密码解锁 ==================== */
static void show_menu(void);   /* 前置声明 */
/* 账号: teamwork03; 密码: 按KEY3->KEY0->KEY1顺序按键 */
static void redraw_login(void)
{
    char status[16];
    spilcd_clear(DARKBLUE);
    spilcd_show_string(130, 15, 320, 240, 32, "登录", YELLOW);
    spilcd_show_string(16, 75, 320, 240, 32, "账号: teamwork03", WHITE);
    spilcd_show_string(90, 130, 320, 240, 32, "密码: K3 K0 K1", CYAN);
    if (g_pwd_wrong)
    {
        spilcd_show_string(100, 195, 320, 240, 32, "错误重试", RED);
    }
    else
    {
        sprintf(status, "第%d步/3", g_pwd_step);
        spilcd_show_string(100, 195, 320, 240, 32, status, GREEN);
    }
}

static void check_pwd(uint8_t key)
{
    uint8_t expect[3] = {KEY3_PRES, KEY0_PRES, KEY1_PRES};
    static const char *kn[] = {"", "KEY0", "KEY1", "KEY2", "KEY3"};
    printf("PWD %s step=%d\n", kn[key & 0x7], g_pwd_step);
    if (g_pwd_wrong) { g_pwd_wrong = 0; g_pwd_step = 0; redraw_login(); }
    if (key == expect[g_pwd_step])
    {
        g_pwd_step++;
        if (g_pwd_step >= 3)
        {
            g_pwd_step = 0;
            g_state = ST_MENU;
            show_menu();
        }
        else
        {
            redraw_login();
        }
    }
    else
    {
        g_pwd_step = 0;
        g_pwd_wrong = 1;
        redraw_login();
        vTaskDelay(pdMS_TO_TICKS(800));
        g_pwd_wrong = 0;
        redraw_login();
    }
}

static void show_menu(void)
{
    spilcd_clear(LIGHTBLUE);
    spilcd_show_string(95, 8, 320, 240, 32, "@功能菜单@", YELLOW);
    spilcd_show_string(40, 60, 320, 240, 32, "1.图片显示", YELLOW);
    spilcd_show_string(40, 110, 320, 240, 32, "2.颜色显示", YELLOW);
    spilcd_show_string(40, 160, 320, 240, 32, "3.文字显示", YELLOW);
    spilcd_show_string(40, 192, 320, 240, 32, "4.AI聊天", YELLOW);
    spilcd_show_string(10, 225, 300, 30, 16, "KEY3: 锁屏", BLACK);
}

/* ==================== 按键处理(KEY0/1/2/3) ==================== */
static void handle_key(uint8_t key)
{
    if (g_state == ST_LOCK) return;      /* 锁屏时按键不响应, 需BOOT进入密码解锁 */

    if (g_state == ST_LOGIN)             /* 密码解锁: 按KEY3->KEY0->KEY1 */
    {
        check_pwd(key);
        return;
    }

    if (g_state == ST_MENU)
    {
        if (key == KEY0_PRES) { g_state = ST_PICTURE; g_pic_index = 0; g_pic_scale = 0; show_picture(g_pic_index); }
        else if (key == KEY1_PRES) { g_state = ST_COLOR; spilcd_clear(parse_color("红色")); }
        else if (key == KEY2_PRES) { g_state = ST_TEXT; show_text(); }
        else if (key == KEY3_PRES) { g_state = ST_LOCK; show_lock(); }
    }
    else if (g_state == ST_PICTURE)      /* 图片功能: KEY0缩小 KEY1放大 KEY3返回菜单 */
    {
        if (key == KEY0_PRES) { if (g_pic_scale < 2) g_pic_scale++; show_picture(g_pic_index); }   /* KEY0 缩小(scale增大=画面变小) */
        else if (key == KEY1_PRES) { if (g_pic_scale > 0) g_pic_scale--; show_picture(g_pic_index); }   /* KEY1 放大 */
        else if (key == KEY3_PRES) { g_state = ST_MENU; show_menu(); }
    }
    else if (key == KEY3_PRES)          /* 颜色/文字功能内: 返回主菜单(可退出可重进) */
    {
        g_state = ST_MENU;
        show_menu();
    }
}

/* ==================== 串口命令处理 ==================== */
/* GBK中文 -> UTF-8 (stc-isp发送中文默认GBK, 命令匹配统一转UTF-8), 依赖字库GBK表 */
static void gbk_to_utf8(const char *src, char *dst, int dstmax)
{
    int di = 0;
    for (int i = 0; src[i] && di < dstmax - 1; )
    {
        uint8_t b0 = (uint8_t)src[i];
        if (b0 < 0x80) { dst[di++] = src[i++]; continue; }
        if (b0 >= 0x81 && b0 <= 0xFE && src[i + 1])
        {
            uint8_t b1 = (uint8_t)src[i + 1];
            if (b1 >= 0x40 && b1 <= 0xFE)
            {
                int idx = -1;
                for (int k = 0; k < FONT_16_INDEX_SIZE; k++)
                    if (g_font_gbk[k][0] == b0 && g_font_gbk[k][1] == b1) { idx = k; break; }
                if (idx >= 0)
                {
                    const char *u = g_font_dot_matrix_16_index[idx];
                    while (u[0] && di < dstmax - 1) dst[di++] = *u++;
                    i += 2;
                    continue;
                }
            }
        }
        dst[di++] = src[i++];   /* 无法转换则原样保留 */
    }
    dst[di] = 0;
}

static void handle_cmd(char *cmd)
{
    if (g_state == ST_CHAT)
    {
        /* AI聊天时小智接管, 只响应退出命令回主菜单(ASCII命令最可靠) */
        if (strstr(cmd, "exit") || strstr(cmd, "menu") || strstr(cmd, "back") || strcmp(cmd, "9") == 0)
        {
            ai_chat_stop();       /* 停小智, 释放SPI2/LCD等硬件 */
            spi_init();           /* 原工程重建SPI2总线 */
            spilcd_init();        /* 原工程重建ST7789 LCD */
            g_state = ST_MENU;
            show_menu();
        }
        return;
    }
    char u[128];
    gbk_to_utf8(cmd, u, sizeof(u));
    cmd = u;                    /* 后续所有中文匹配统一使用UTF-8 */
    /* 统一命令: 菜单/锁屏(在任何功能内可用) */
    if (strstr(cmd, "菜单") || strstr(cmd, "menu") || strstr(cmd, "exit"))
    {
        g_state = ST_MENU;
        show_menu();
        return;
    }
    if (strstr(cmd, "锁屏") || strstr(cmd, "lock"))
    {
        g_state = ST_LOCK;
        show_lock();
        return;
    }

    if (g_state == ST_LOCK) return;      /* 锁屏时其余命令不响应 */

    /* ---------- 主菜单状态: 选择功能 ---------- */
    if (g_state == ST_MENU)
    {
        if (strstr(cmd, "图片") || strstr(cmd, "pic") || strcmp(cmd, "1") == 0)
        { g_state = ST_PICTURE; g_pic_index = 0; show_picture(g_pic_index); }
        else if (strstr(cmd, "颜色") || strstr(cmd, "color") || strcmp(cmd, "2") == 0)
        { g_state = ST_COLOR; spilcd_clear(parse_color("红色")); }
        else if (strstr(cmd, "文字") || strstr(cmd, "text") || strcmp(cmd, "3") == 0)
        { g_state = ST_TEXT; show_text(); }
        else if (strstr(cmd, "AI") || strstr(cmd, "ai") || strstr(cmd, "chat") || strcmp(cmd, "4") == 0)
        { g_state = ST_CHAT; lcd_release(); ai_chat_start(); }
        return;
    }

    /* ---------- 功能一:图片显示 ---------- */
    if (g_state == ST_PICTURE)
    {
        if (strstr(cmd, "图片一") || strstr(cmd, "pic1")) { g_pic_index = 0; show_picture(0); }
        else if (strstr(cmd, "图片二") || strstr(cmd, "pic2")) { g_pic_index = 1; show_picture(1); }
        else if (strstr(cmd, "图片三") || strstr(cmd, "pic3")) { g_pic_index = 2; show_picture(2); }
        else if (strstr(cmd, "下一张") || strstr(cmd, "next"))
        { g_pic_index = (g_pic_index + 1) % 3; show_picture(g_pic_index); }
        else if (strstr(cmd, "上一张") || strstr(cmd, "prev"))
        { g_pic_index = (g_pic_index + 2) % 3; show_picture(g_pic_index); }   /* 第一张->回到末尾 */
        else if (strstr(cmd, "放大") || strstr(cmd, "big"))
        { if (g_pic_scale > 0) g_pic_scale--; show_picture(g_pic_index); }
        else if (strstr(cmd, "缩小") || strstr(cmd, "small"))
        { if (g_pic_scale < 2) g_pic_scale++; show_picture(g_pic_index); }
        return;
    }

    /* ---------- 功能二:颜色显示 ---------- */
    if (g_state == ST_COLOR)
    {
        spilcd_clear(parse_color(cmd));
        return;
    }

    /* ---------- 功能三:文字显示 ---------- */
    if (g_state == ST_TEXT)
    {
        /* 位置 X Y */
        if (strstr(cmd, "位置") || strstr(cmd, "pos"))
        {
            int a = 0, b = 0;
            sscanf(cmd, "%*[^0-9]%d %d", &a, &b);
            g_txt_x = (a >= 0) ? a : 0;
            g_txt_y = (b >= 0) ? b : 0;
            show_text();
        }
        /* 颜色 X(文字颜色) */
        else if (strstr(cmd, "颜色") || strstr(cmd, "color"))
        {
            g_txt_fc = parse_color(cmd);
            show_text();
        }
        /* 背景 X */
        else if (strstr(cmd, "背景") || strstr(cmd, "bg"))
        {
            g_txt_bc = parse_color(cmd);
            show_text();
        }
        /* 大小 16/32 */
        else if (strstr(cmd, "大小") || strstr(cmd, "size"))
        {
            int s = 32;
            sscanf(cmd, "%*[^0-9]%d", &s);
            g_txt_size = (s == 16) ? 16 : 32;
            show_text();
        }
        /* 内容 X(设置文字内容) */
        else if (strstr(cmd, "内容") || strstr(cmd, "set"))
        {
            char *p = strchr(cmd, ' ');
            if (p) { strncpy(g_txt_buf, p + 1, sizeof(g_txt_buf) - 1); g_txt_buf[sizeof(g_txt_buf) - 1] = 0; }
            show_text();
        }
        /* 文字/显示: 用当前配置重绘 */
        else if (strstr(cmd, "文字") || strstr(cmd, "show"))
        {
            show_text();
        }
        return;
    }
}

/* ==================== 主函数 ==================== */
void app_main(void)
{
    /* 原有初始化 */
    led_init();
    exit_init();
    uart_init();
    myiic_init();
    xl9555_init();
    spi_init();
    spilcd_init();

    /* 按键边沿检测基线: 采样当前KEY电平, 避免KEY1等引脚误读导致开机/进菜单瞬间误报 */
    {
        uint8_t boot_lev[4] = {KEY0, KEY1, KEY2, KEY3};
        for (int i = 0; i < 4; i++) edge_prev[i] = boot_lev[i];
    }

    /* 开机界面 -> 锁屏 */
    g_state = ST_BOOT;
    show_boot();
    vTaskDelay(pdMS_TO_TICKS(1000));
    g_state = ST_LOCK;
    show_lock();

    char cmd_buf[128];
    int cmd_len = 0;
    uint8_t rx[8];

    while (1)
    {
        /* 串口接收并解析命令 */
        int n = uart_read_bytes(UART_NUM_0, rx, sizeof(rx), pdMS_TO_TICKS(50));
        for (int i = 0; i < n; i++)
        {
            if (rx[i] == '\n' || rx[i] == '\r')
            {
                if (cmd_len > 0)
                {
                    cmd_buf[cmd_len] = 0;
                    handle_cmd(cmd_buf);
                    cmd_len = 0;
                }
            }
            else if (cmd_len < (int)sizeof(cmd_buf) - 1)
            {
                cmd_buf[cmd_len++] = rx[i];
            }
        }

        /* 按键: 锁屏/AI聊天不扫描; 其余状态统一边沿检测, 规避引脚误读反复触发 */
        uint8_t key = 0;
        if (g_state != ST_LOCK && g_state != ST_CHAT)
        {
            uint8_t lev[4] = {KEY0, KEY1, KEY2, KEY3};
            for (int i = 0; i < 4; i++)
            {
                if (lev[i] == 0 && edge_prev[i] == 1)   /* 松开->按下 边沿 */
                {
                    key = (uint8_t)(i + 1);            /* KEY0=1, KEY1=2, KEY2=3, KEY3=4 */
                    break;
                }
            }
            for (int i = 0; i < 4; i++) edge_prev[i] = lev[i];
            if (key) handle_key(key);
        }

        /* 锁屏时: 按BOOT(GPIO0)进入密码解锁界面 */
        if (g_state == ST_LOCK && gpio_get_level(GPIO_NUM_0) == 0)
        {
            vTaskDelay(pdMS_TO_TICKS(50));
            if (gpio_get_level(GPIO_NUM_0) == 0)
            {
                while (gpio_get_level(GPIO_NUM_0) == 0) vTaskDelay(pdMS_TO_TICKS(10)); /* 等待松开 */
                g_state = ST_LOGIN;
                g_pwd_step = 0;
                g_pwd_wrong = 0;
                redraw_login();
                printf("LOGIN KEY0=%d KEY1=%d KEY2=%d KEY3=%d\n", KEY0, KEY1, KEY2, KEY3);
                vTaskDelay(pdMS_TO_TICKS(100));   /* 静默: 丢弃BOOT进入瞬间的按键毛刺 */
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
