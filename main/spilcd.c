/**
 ****************************************************************************************************
 * @file        spilcd.c
 * @author      正点原子团队(ALIENTEK)
 * @version     V1.0
 * @date        2025-01-01
 * @brief       SPILCD驱动代码
 * @license     Copyright (c) 2020-2032, 广州市星翼电子科技有限公司
 ****************************************************************************************************
 * @attention
 *
 * 实验平台:正点原子 ESP32-S3开发板
 * 在线视频:www.yuanzige.com
 * 技术论坛:www.openedv.com
 * 公司网址:www.alientek.com
 * 购买地址:openedv.taobao.com
 *
 ****************************************************************************************************
 */

#include "spilcd.h"
#include "spilcdfont.h"
#include "FontDotMatrix32.h"
#include "driver/spi_master.h"

DRAM_ATTR volatile uint8_t refresh_done_flag = 0;    
esp_lcd_panel_handle_t panel_handle = NULL;
esp_lcd_panel_io_handle_t spilcd_io_handle = NULL;   /* LCD面板IO句柄(用于释放) */
extern spi_device_handle_t handle;                   /* main.c的SPI设备句柄(CS=GPIO2, 释放SPI总线用) */
_spilcd_dev spilcddev;
#define SPI_LCD_TYPE    1           /* SPI接口屏幕类型（1：2.4寸SPILCD  0：1.3寸SPILCD） */ 

/* LCD的宽和高定义 */
#if SPI_LCD_TYPE                    /* 2.4寸SPI_LCD屏幕 */
uint16_t spilcd_width  = 320;       /* 屏幕的宽度 320(横屏) */
uint16_t spilcd_height = 240;       /* 屏幕的宽度 240(横屏) */
#else
uint16_t spilcd_width  = 240;       /* 屏幕的宽度 240(横屏) */
uint16_t spilcd_height = 240;       /* 屏幕的宽度 240(横屏) */
#endif                              /* 1.3寸SPI_LCD屏幕 */

#define LCD_BUF_SIZE    (spilcd_width * spilcd_height * 2)
static bool notify_lcd_flush_ready(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    refresh_done_flag = 1;
    return false;
}

/**
 * @brief       spilcd初始化
 * @param       无
 * @retval      ESP_OK:初始化成功
 */
esp_err_t spilcd_init(void)
{
    LCD_PWR(1);
    vTaskDelay(pdMS_TO_TICKS(100));

    LCD_RST(0);
    vTaskDelay(pdMS_TO_TICKS(100));
    LCD_RST(1);
    vTaskDelay(pdMS_TO_TICKS(100));

    esp_lcd_panel_io_handle_t io_handle = NULL;     /* LCD IO设备句柄 */
    /* spi配置 */
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num         = LCD_DC_PIN,          /* DC IO */
        .cs_gpio_num         = LCD_CS_PIN,          /* CS IO */
        .pclk_hz             = 60 * 1000 * 1000,    /* PCLK为60MHz */
        .lcd_cmd_bits        = 8,                   /* 命令位宽 */
        .lcd_param_bits      = 8,                   /* LCD参数位宽 */
        .spi_mode            = 0,                   /* SPI模式 */
        .trans_queue_depth   = 7,                   /* 传输队列 */
    };
    /* 将LCD设备挂载至SPI总线上 */
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io_handle));
    spilcd_io_handle = io_handle;   /* 保存IO句柄, 供进入AI聊天时释放LCD使用 */

    spilcddev.pheight = spilcd_height;  /* 高度 */
    spilcddev.pwidth  = spilcd_width;   /* 宽度 */

    /* LCD设备配置 */
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = LCD_RST_PIN,                  /* RTS IO */
        .rgb_ele_order  = COLOR_RGB_ELEMENT_ORDER_RGB,  /* RGB颜色格式 */
        .bits_per_pixel = 16,                           /* 颜色深度 */
        .data_endian    = LCD_RGB_DATA_ENDIAN_BIG,      /* 大端顺序 */
    };
    /* 为ST7789创建LCD面板句柄，并指定SPI IO设备句柄 */
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(io_handle, &panel_config, &panel_handle));
    /* 复位LCD */
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    /* 反显 */
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_handle, true));
    /* 初始化LCD句柄 */
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    /* 打开屏幕 */
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    const esp_lcd_panel_io_callbacks_t cbs = {
        .on_color_trans_done = notify_lcd_flush_ready,
    };
    /* 注册屏幕刷新完成回调函数 */
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io_handle, &cbs, NULL));

    spilcd_display_dir(1);      /* 横屏显示 */
    
    spilcd_clear(WHITE);        /* 清屏 */
    xl9555_pin_write(LCD_BL_IO, 1);
    return ESP_OK;
}

/**
 * @brief       设置屏幕方向
 * @param       dir: 0为竖屏，1为横屏
 * @retval      无
 */
void spilcd_display_dir(uint8_t dir)
{
    spilcddev.dir = dir;

    if (spilcddev.dir == 0)         /* 竖屏 */
    {
        spilcddev.width = spilcddev.pheight;
        spilcddev.height = spilcddev.pwidth;
        esp_lcd_panel_swap_xy(panel_handle, false);
        esp_lcd_panel_mirror(panel_handle, false, false);

        if (SPI_LCD_TYPE == 0)
        {
            esp_lcd_panel_set_gap(panel_handle, 0, 80);
        }
    }
    else if (spilcddev.dir == 1)    /* 横屏 */
    {
        spilcddev.width = spilcddev.pwidth;
        spilcddev.height = spilcddev.pheight;
        esp_lcd_panel_swap_xy(panel_handle, true);
        esp_lcd_panel_mirror(panel_handle, true, false);

        if (SPI_LCD_TYPE == 0)
        {
            esp_lcd_panel_set_gap(panel_handle, 80, 0);
        }
    }
}

/**
 * @brief       清屏
 * @param       color: 颜色值
 * @retval      无
 */
void spilcd_clear(uint16_t color)
{
    /* 以40行作为缓冲,提高速率,若出现内存不足,可以减少缓冲行数 */
    uint16_t *buffer = heap_caps_malloc(spilcddev.width * sizeof(uint16_t) * 40, MALLOC_CAP_DMA);
    uint16_t color_tmp = ((color & 0x00FF) << 8) | ((color & 0xFF00) >> 8);   /* 需要转换一下颜色值 */
    if (NULL == buffer)
    {
        ESP_LOGE("TAG", "Memory for bitmap is not enough");
    }
    else
    {
        for (uint32_t i = 0; i < spilcddev.width * 40; i++)
        {
            buffer[i] = color_tmp;
        }
        
        for (uint16_t y = 0; y < spilcddev.height; y+=40)
        {
            esp_lcd_panel_draw_bitmap(panel_handle, 0, y, spilcddev.width, y + 40, buffer);
        }
    }

    refresh_done_flag = 0;

    do
    {
        /* 等待内部缓存刷新完成 */
        vTaskDelay(1);
    }
    while (refresh_done_flag != 1);

    heap_caps_free(buffer);
}

/**
 * @brief       在指定区域内填充单个颜色
 * @param       (sx,sy),(ex,ey):填充矩形对角坐标,区域大小为:(ex - sx + 1) * (ey - sy + 1)
 * @param       color:要填充的颜色
 * @retval      无
 */
void spilcd_fill(uint16_t sx, uint16_t sy, uint16_t ex, uint16_t ey, uint16_t color)
{
    /* 计算填充区域宽度 */
    uint16_t width = ex -sx;
    uint16_t height = ey - sy;

    /* 分配内存 */
    uint16_t *buffer = heap_caps_malloc(width * sizeof(uint16_t), MALLOC_CAP_INTERNAL);
    uint16_t color_tmp = ((color & 0x00FF) << 8) | ((color & 0xFF00) >> 8);   /* 需要转换一下颜色值 */

    if (NULL == buffer)
    {
        ESP_LOGE("TAG", "Memory for bitmap is not enough");
    }
    else
    {
        /* 填充颜色 */
        for (uint16_t i = 0; i < width; i++)
        {
            buffer[i] = color_tmp;
        }

        /* 绘制填充区域 */
        for (uint16_t y = 0; y < height; y++)
        {
            esp_lcd_panel_draw_bitmap(panel_handle, sx, sy + y, ex, sy + y + 1, buffer);
        }

        /* 释放内存 */
        heap_caps_free(buffer);
    }
}

/**
 * @brief       绘画一个像素点
 * @param       x    : x轴坐标
 * @param       y    : y轴坐标
 * @param       color: 颜色值
 * @retval      无
 */
void spilcd_draw_point(uint16_t x, uint16_t y, uint16_t color)
{
    uint16_t color_tmp = ((color & 0x00FF) << 8) | ((color & 0xFF00) >> 8);   /* 需要转换一下颜色值 */
    esp_lcd_panel_draw_bitmap(panel_handle, x, y, x + 1, y + 1, &color_tmp);
}

/**
 * @brief       画线函数(直线、斜线)
 * @param       x1,y1   起点坐标
 * @param       x2,y2   终点坐标
 * @param       color 填充颜色
 * @retval      无
 */
void spilcd_draw_line(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    uint16_t t;
    int xerr = 0, yerr = 0, delta_x, delta_y, distance;
    int incx, incy, row, col;
    delta_x = x2 - x1;
    delta_y = y2 - y1;
    row = x1;
    col = y1;

    if (delta_x > 0)
    {
        incx = 1;
    }
    else if (delta_x == 0)
    {
        incx = 0;
    }
    else
    {
        incx = -1;
        delta_x = -delta_x;
    }

    if (delta_y > 0)
    {
        incy = 1;
    }
    else if (delta_y == 0)
    {
        incy = 0;
    }
    else
    {
        incy = -1;
        delta_y = -delta_y;
    }

    if ( delta_x > delta_y)
    {
        distance = delta_x;
    }
    else
    {
        distance = delta_y;
    }

    for (t = 0; t <= distance + 1; t++)
    {
        spilcd_draw_point(row, col, color);
        xerr += delta_x;
        yerr += delta_y;

        if (xerr > distance)
        {
            xerr -= distance;
            row += incx;
        }

        if (yerr > distance)
        {
            yerr -= distance;
            col += incy;
        }
    }
}

/**
 * @brief       画水平线
 * @param       x0,y0: 起点坐标
 * @param       len  : 线长度
 * @param       color: 矩形的颜色
 * @retval      无
 */
void spilcd_draw_hline(uint16_t x, uint16_t y, uint16_t len, uint16_t color)
{
    /* 确保坐标在LCD范围内 */
    if (len == 0 || x >= spilcddev.width || y >= spilcddev.height) return;

    uint16_t ex = fmin(spilcddev.width - 1, x + len - 1);
    uint16_t ey = y;

    /* 填充颜色区域 */
    uint32_t width = ex - x + 1;
    uint32_t h = ey - y + 1;
    uint16_t *color_buffer = malloc(width * h * sizeof(uint16_t));

    if (color_buffer == NULL) 
    {
        return; /* 检查内存分配是否成功 */
    }

    for (uint32_t i = 0; i < width * h; i++)
    {
        color_buffer[i] = color;
    }

    esp_lcd_panel_draw_bitmap(panel_handle, x, y, ex + 1, ey + 1, color_buffer);
    free(color_buffer);
}

/**
 * @brief       画一个矩形
 * @param       x1,y1   起点坐标
 * @param       x2,y2   终点坐标
 * @param       color 填充颜色
 * @retval      无
 */
void spilcd_draw_rectangle(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1,uint16_t color)
{
    spilcd_draw_line(x0, y0, x1, y0,color);
    spilcd_draw_line(x0, y0, x0, y1,color);
    spilcd_draw_line(x0, y1, x1, y1,color);
    spilcd_draw_line(x1, y0, x1, y1,color);
}

/**
 * @brief       画一个圆
 * @param       x0,y0   圆心坐标
 * @param       r   圆半径
 * @param       color 填充颜色
 * @retval      无
 */
void spilcd_draw_circle(uint16_t x0, uint16_t y0, uint16_t r, uint16_t color)
{
    int a, b;
    int di;
    a = 0;
    b = r;
    di = 3 - (r << 1);

    while (a <= b)
    {
        spilcd_draw_point(x0 - b, y0 - a, color);
        spilcd_draw_point(x0 + b, y0 - a, color);
        spilcd_draw_point(x0 - a, y0 + b, color);
        spilcd_draw_point(x0 - b, y0 - a, color);
        spilcd_draw_point(x0 - a, y0 - b, color);
        spilcd_draw_point(x0 + b, y0 + a, color);
        spilcd_draw_point(x0 + a, y0 - b, color);
        spilcd_draw_point(x0 + a, y0 + b, color);
        spilcd_draw_point(x0 - b, y0 + a, color);
        a++;

        if (di < 0)
        {
            di += 4 * a + 6;
        }
        else
        {
            di += 10 + 4 * (a - b);
            b--;
        }

        spilcd_draw_point(x0 + a, y0 + b, color);
    }
}

/**
 * @brief       在指定位置显示一个字符
 * @param       x,y  : 坐标
 * @param       chr  : 要显示的字符:" "--->"~"
 * @param       size : 字体大小 12/16/24/32
 * @param       mode : 叠加方式(1); 非叠加方式(0);
 * @param       color : 字符的颜色;
 * @retval      无
 */
void spilcd_show_char(uint16_t x, uint16_t y, uint8_t chr, uint8_t size, uint8_t mode, uint16_t color)
{
    const uint8_t *ch_code;     /* 存放chr字符对应数组的首地址 */
    uint8_t ch_width;           /* 字符的宽度 */
    uint8_t ch_height;          /* 字符的高度 */
    uint8_t ch_size;            /* 字符的大小(字节) */
    uint8_t ch_offset;          /* 字符在字库的相对位置 */
    uint8_t byte_index;         /* 字符对应数据的索引值 */
    uint8_t byte_code;          /* 字符对应数据 */
    uint8_t bit_index;          /* 字符对应字节数据的位索引 */
    uint16_t colortemp = 0;     /* 颜色数据 */
    uint16_t pix_index = 0;
    uint16_t *pcolor = NULL;

    /* 字体大小(字节) =       字体宽度占用字体大小              * 字体高度 */
    ch_size = ((size / 2) / 8 +  (((size / 2) % 8) ? 1 : 0)) * size;         /* 得到字体一个字符对应点阵集所占的字节数 */

    pcolor = heap_caps_malloc(size * (size / 2) * 2, MALLOC_CAP_DMA);        /* 申请大小 */
    uint16_t color_tmp = ((color & 0x00FF) << 8) | ((color & 0xFF00) >> 8);  /* 需要转换一下颜色值 */

    if (NULL == pcolor)
    {
        ESP_LOGE("TAG", "Memory for bitmap is not enough");
    }

    ch_offset = chr - ' ';    /* 得到偏移后的值（ASCII字库是从空格开始取模，所以-' '就是对应字符的字库） */

    switch (size)
    {
        case 12:
            ch_code = (uint8_t *)asc2_1206[ch_offset];  /* 调用1206字体 */
            ch_width = 6;
            ch_height = 12;
            break;

        case 16:
            ch_code = (uint8_t *)asc2_1608[ch_offset];  /* 调用1608字体 */
            ch_width = 8;
            ch_height = 16;
            break;

        case 24:
            ch_code = (uint8_t *)asc2_2412[ch_offset];  /* 调用2412字体 */
            ch_width = 12;
            ch_height = 24;
            break;

        case 32:
            ch_code = (uint8_t *)asc2_3216[ch_offset];  /* 调用3216字体 */
            ch_width = 16;
            ch_height = 32;
            break;

        default:
            return ;
    }

    for (byte_index = 0; byte_index < ch_size; byte_index++)
    {
        byte_code = ch_code[byte_index];    /* 获取字符的点阵数据 */

        for (bit_index = 0; bit_index < 8; bit_index++)   /* 一个字节8个点 */
        {
            if ((byte_code & 0x80) != 0)        /* 有效点,需要显示 */
            {
                colortemp = color_tmp;  
            }
            else if (mode == 0)     /* 无效点,不显示 */
            {
                colortemp = 0xFFFF;
            }

            pcolor[pix_index] = colortemp;
            pix_index++;

            if ((size == 24) && (byte_index % 2))   /* 24号字体比较特殊,奇数字节只有四位有效 */
            {
                if (bit_index == 3)
                {
                    break;
                }
            }

            byte_code <<= 1; /* 移位, 以便获取下一个位的状态 */
        }
    }

    esp_lcd_panel_draw_bitmap(panel_handle, x, y, x + ch_width, y + ch_height, (uint16_t *)pcolor);

    refresh_done_flag = 0;

    do
    {
        /* 等待内部缓存刷新完成 */
        vTaskDelay(1);
    }
    while (refresh_done_flag != 1);

    heap_caps_free(pcolor);
}

/**
 * @brief       m^n函数
 * @param       m,n: 输入参数
 * @retval      m^n次方
 */
uint32_t lcd_pow(uint8_t m, uint8_t n)
{
    uint32_t result = 1;

    while(n--) result *= m;

    return result;
}

/**
 * @brief       显示len个数字
 * @param       x,y : 起始坐标
 * @param       num : 数值(0 ~ 2^32)
 * @param       len : 显示数字的位数
 * @param       size: 选择字体 12/16/24/32
 * @retval      无
 */
void spilcd_show_num(uint16_t x, uint16_t y, uint32_t num, uint8_t len, uint8_t size, uint16_t color)
{
    uint8_t t, temp;
    uint8_t enshow = 0;

    for (t = 0; t < len; t++)                                               /* 按总显示位数循环 */
    {
        temp = (num / lcd_pow(10, len - t - 1)) % 10;                       /* 获取对应位的数字 */

        if (enshow == 0 && t < (len - 1))                                   /* 没有使能显示,且还有位要显示 */
        {
            if (temp == 0)
            {
                spilcd_show_char(x + (size / 2)*t, y, ' ', size, 0, color);    /* 显示空格,占位 */
                continue;                                                   /* 继续下个一位 */
            }
            else
            {
                enshow = 1;                                                 /* 使能显示 */
            }

        }

        spilcd_show_char(x + (size / 2)*t, y, temp + '0', size, 0, color);     /* 显示字符 */
    }
}

/**
 * @brief       扩展显示len个数字(高位是0也显示)
 * @param       x,y : 起始坐标
 * @param       num : 数值(0 ~ 2^32)
 * @param       len : 显示数字的位数
 * @param       size: 选择字体 12/16/24/32
 * @param       mode: 显示模式
 *              [7]:0,不填充;1,填充0.
 *              [6:1]:保留
 *              [0]:0,非叠加显示;1,叠加显示.
 * @param       color : 数字的颜色;
 * @retval      无
 */
void spilcd_show_xnum(uint16_t x, uint16_t y, uint32_t num, uint8_t len, uint8_t size, uint8_t mode, uint16_t color)
{
    uint8_t t, temp;
    uint8_t enshow = 0;

    for (t = 0; t < len; t++)                                                           /* 按总显示位数循环 */
    {
        temp = (num / lcd_pow(10, len - t - 1)) % 10;                                   /* 获取对应位的数字 */

        if (enshow == 0 && t < (len - 1))                                               /* 没有使能显示,且还有位要显示 */
        {
            if (temp == 0)
            {
                if (mode & 0X80)                                                        /* 高位需要填充0 */
                {
                    spilcd_show_char(x + (size / 2)*t, y, '0', size, mode & 0X01, color);  /* 用0占位 */
                }
                else
                {
                    spilcd_show_char(x + (size / 2)*t, y, ' ', size, mode & 0X01, color);  /* 用空格占位 */
                }
                continue;
            }
            else
            {
                enshow = 1;                                                             /* 使能显示 */
            }
        }
        spilcd_show_char(x + (size / 2)*t, y, temp + '0', size, mode & 0X01, color);
    }
}

/**
 * @brief       显示字符串
 * @param       x,y         : 起始坐标
 * @param       width,height: 区域大小
 * @param       size        : 选择字体 12/16/24/32
 * @param       p           : 字符串首地址
 * @retval      无
 */
/* 透明绘制一个ASCII字符(asc2字库, bit7=左, 背景不填充) */
static void spilcd_show_char_trans(uint16_t x, uint16_t y, uint8_t chr, uint8_t size, uint16_t color)
{
    const uint8_t *code;
    uint8_t cw, ch;
    switch (size)
    {
        case 16: code = asc2_1608[chr - ' ']; cw = 8;  ch = 16; break;
        case 32: code = asc2_3216[chr - ' ']; cw = 16; ch = 32; break;
        default: return;
    }
    uint16_t nbytes = cw * ch / 8;      /* 一个字符占用的字节数 */
    uint8_t  bpr    = cw / 8;           /* 每行占用的字节数 */
    for (uint16_t bi = 0; bi < nbytes; bi++)
    {
        uint8_t b = code[bi];
        for (uint8_t bit = 0; bit < 8; bit++)
        {
            if (b & (0x80 >> bit))      /* bit7=最左 */
                spilcd_draw_point(x + (bi % bpr) * 8 + bit, y + bi / bpr, color);
        }
    }
}

/* 透明绘制一个16x16中文字(477字库, bit0=左, 背景不填充), scale=1原大, scale=2放大2倍(用于32号) */
static void spilcd_show_char_cn(uint16_t x, uint16_t y, int index, uint16_t color, uint8_t scale)
{
    for (uint8_t r = 0; r < 16; r++)
        for (uint8_t c = 0; c < 16; c++)
        {
            uint8_t b = g_font_dot_matrix_16[index][r * 2 + c / 8];
            if ((b >> (c % 8)) & 1)     /* bit0=最左 */
            {
                for (uint8_t dy = 0; dy < scale; dy++)
                    for (uint8_t dx = 0; dx < scale; dx++)
                        spilcd_draw_point(x + c * scale + dx, y + r * scale + dy, color);
            }
        }
}

/* 透明绘制一个32x32中文字(542字库32点阵, bit0=左, 用于32号清晰显示, 不再2倍放大) */
static void spilcd_show_char_cn32(uint16_t x, uint16_t y, int index, uint16_t color)
{
    for (uint8_t r = 0; r < 32; r++)
        for (uint8_t c = 0; c < 32; c++)
        {
            uint8_t b = (uint8_t)g_font_dot_matrix_32[index][r * 4 + c / 8];
            if ((b >> (c % 8)) & 1)     /* bit0=最左 */
                spilcd_draw_point(x + c, y + r, color);
        }
}

void spilcd_show_string(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint8_t size, char *p, uint16_t color)
{
    uint16_t x0 = x;
    width += x;
    height += y;

    while (*p != '\0')
    {
        uint8_t b0 = (uint8_t)*p;

        /* ASCII可显示字符 */
        if (b0 <= 0x7F)
        {
            if ((b0 >= ' ') && (b0 <= '~'))
            {
                if (x >= width) { x = x0; y += size; }
                if (y >= height) break;
                spilcd_show_char_trans(x, y, b0, size, color);
                x += size / 2;
            }
            p += 1;
        }
        /* UTF-8中文字符(3字节) */
        else if ((b0 & 0xE0) == 0xE0)
        {
            if (x >= width) { x = x0; y += size; }
            if (y >= height) break;
            int idx = FindFontIndex(p, 16);
            if (idx >= 0)
            {
                if (size >= 32) { spilcd_show_char_cn32(x, y, idx, color); x += 32; }
                else            { spilcd_show_char_cn(x, y, idx, color, 1); x += 16; }
            }
            p += 3;
        }
        /* GBK 2字节中文(串口助手常按GBK发送) */
        else if (b0 >= 0x81 && b0 <= 0xFE)
        {
            uint8_t b1 = (uint8_t)p[1];
            if (b1 >= 0x40 && b1 <= 0xFE)
            {
                if (x >= width) { x = x0; y += size; }
                if (y >= height) break;
                int idx = -1;
                for (int i = 0; i < FONT_16_INDEX_SIZE; i++)
                {
                    if (g_font_gbk[i][0] == b0 && g_font_gbk[i][1] == b1) { idx = i; break; }
                }
                if (idx >= 0)
                {
                    if (size >= 32) { spilcd_show_char_cn32(x, y, idx, color); x += 32; }
                    else            { spilcd_show_char_cn(x, y, idx, color, 1); x += 16; }
                }
                p += 2;
            }
            else p += 1;
        }
        else p += 1;     /* 跳过其他多字节字符 */
    }
}


/*----------------------------------------
 * @brief       显示图片
 * @param       x_s：图片的X轴起始坐标
 * @param       y_s：图片的Y轴起始坐标
 * @param       width：图片的宽度
 * @param       height：图片的高度
 * @param       pic：图片数据（RGB565格式）
 * @retval      无
----------------------------------------*/
void lcd_display_picture(uint32_t x_s, uint32_t y_s, uint32_t width, uint32_t height, uint8_t *pic)
{
    // 指向图片数据的指针p，用于遍历像素数据
    uint8_t *p = pic;
    // 每次发送的行数，根据可用DMA内存动态调整，这里以20行为例
    uint32_t lines_per_send = 20; 
    // 计算单次发送所需的缓冲区字节数
    uint32_t buf_size = width * lines_per_send * 2;
    // 分配DMA内存用于存放待发送的RGB565数据
    uint16_t *lcd_buf = heap_caps_malloc(buf_size, MALLOC_CAP_DMA);

    if (lcd_buf == NULL)
    {
        ESP_LOGE("TAG", "Memory for picture is not enough");
        return;
    }

    // 遍历图片的所有行，分块刷新
    for (uint32_t y = 0; y < height; y += lines_per_send)
    {
        // 计算当前块的实际行数（处理最后不足 lines_per_send 行的情况）
        uint32_t cur_lines = ((height - y) < lines_per_send) ? (height - y) : lines_per_send;
        uint32_t cur_buf_size = width * cur_lines * 2;
        
        // 将图片数据拷贝至缓冲区，并交换高低字节以匹配LCD大端格式要求
        for (uint32_t i = 0; i < cur_buf_size; i += 2)
        {
            ((uint8_t *)lcd_buf)[i]     = p[i + 1];
            ((uint8_t *)lcd_buf)[i + 1] = p[i];
        }

        // 等待上一次LCD内部缓存刷新完成
        refresh_done_flag = 0;
        
        // 使用ESP-IDF标准LCD接口发送当前块的数据
        esp_lcd_panel_draw_bitmap(panel_handle, x_s, y_s + y, x_s + width, y_s + y + cur_lines, lcd_buf);

        do
        {
            /* 等待内部缓存刷新完成，确保DMA读取完毕后再覆盖缓冲区或提交新数据 */
            vTaskDelay(1);
        } while (refresh_done_flag != 1);

        // 指针偏移，指向下一块图片数据
        p += cur_buf_size;
    }

    // 释放分配的缓冲区内存
    heap_caps_free(lcd_buf);
}

/*----------------------------------------
 * @brief       缩放显示图片(RGB565近邻采样, 分块DMA发送)
 * @param       x_s,y_s：目标显示起点
 * @param       dw,dh：目标显示宽高(缩放后)
 * @param       pic：源图片数据(RGB565小端)
 * @param       sw,sh：源图片宽高
 * @retval      无
----------------------------------------*/
void lcd_display_picture_scaled(uint32_t x_s, uint32_t y_s, uint32_t dw, uint32_t dh,
                                const uint8_t *pic, uint32_t sw, uint32_t sh)
{
    uint32_t lines = 20;
    uint32_t buf_size = dw * lines * 2;
    uint16_t *buf = heap_caps_malloc(buf_size, MALLOC_CAP_DMA);

    if (buf == NULL)
    {
        ESP_LOGE("TAG", "Memory for scaled picture is not enough");
        return;
    }

    for (uint32_t y = 0; y < dh; y += lines)
    {
        uint32_t cur = ((dh - y) < lines) ? (dh - y) : lines;
        for (uint32_t r = 0; r < cur; r++)
        {
            uint32_t sr = (uint32_t)(y + r) * sh / dh;      /* 源行(近邻) */
            for (uint32_t c = 0; c < dw; c++)
            {
                uint32_t sc = (uint32_t)c * sw / dw;        /* 源列(近邻) */
                const uint8_t *p = pic + (sr * sw + sc) * 2;
                /* 小端RGB565 -> 大端, 与lcd_display_picture一致 */
                buf[r * dw + c] = (uint16_t)((p[0] << 8) | p[1]);
            }
        }

        refresh_done_flag = 0;
        esp_lcd_panel_draw_bitmap(panel_handle, x_s, y_s + y, x_s + dw, y_s + y + cur, buf);
        do
        {
            vTaskDelay(1);
        } while (refresh_done_flag != 1);
    }

    heap_caps_free(buf);
}

/*----------------------------------------
 * @brief       显示一个字符
 * @param       x：字符的X轴坐标
 * @param       y：字符的Y轴坐标
 * @param       fc：字符的前景色
 * @param       bc：字符的背景色
 * @param       font_size：字符的大小
 * @param       index：字符的索引
 * @param       is_chinese：是否为中文字符(1:是, 0:否)
 * @retval      无
----------------------------------------*/
void lcd_display_char(uint32_t x, uint32_t y, uint32_t fc, uint32_t bc, uint32_t font_size,
                      uint32_t index, uint8_t is_chinese)
{
    uint32_t i = 0, j = 0;
    uint8_t tmp = 0;
    uint32_t char_width = is_chinese ? font_size : (font_size / 2);
    uint32_t total_bytes = char_width * font_size / 8;
    uint32_t pixel_count = char_width * font_size;
    
    /* 颜色大小端转换，匹配LCD大端格式要求 */
    uint16_t fc_tmp = ((fc & 0x00FF) << 8) | ((fc & 0xFF00) >> 8);
    uint16_t bc_tmp = ((bc & 0x00FF) << 8) | ((bc & 0xFF00) >> 8);

    /* 申请DMA内存存放像素颜色数据 */
    uint16_t *pcolor = heap_caps_malloc(pixel_count * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (NULL == pcolor)
    {
        ESP_LOGE("TAG", "Memory for char is not enough");
        return;
    }

    uint32_t pix_index = 0;

    for (i = 0; i < total_bytes; i++) 
    {
        if (font_size == 16)
            tmp = g_font_dot_matrix_16[index][i];
        else if (font_size == 32)
            tmp = g_font_dot_matrix_32[index][i];

        for (j = 0; j < 8; j++) {
            if (tmp & (1 << j)) {
                pcolor[pix_index] = fc_tmp;
            } 
            else {
                pcolor[pix_index] = bc_tmp;
            }
            pix_index++;
        }
    }

    /* 使用ESP-IDF标准LCD接口发送当前字符的像素数据 */
    esp_lcd_panel_draw_bitmap(panel_handle, x, y, x + char_width, y + font_size, pcolor);

    refresh_done_flag = 0;
    do
    {
        vTaskDelay(1);
    } while (refresh_done_flag != 1);

    heap_caps_free(pcolor);
}

/*----------------------------------------
 * @brief       获取UTF-8字符字节长度
 * @param       target：UTF-8字符
 * @param       max_len：最大可读长度，防止越界
 * @retval      字符字节长度
----------------------------------------*/
int GetUtf8CharLength(char *target, int max_len)
{
    if (max_len >= 1 && (uint8_t)target[0] <= 0x7F) {
        return 1;
    } 
    else if (max_len >= 2 && ((uint8_t)target[0] >= 0xC2 && (uint8_t)target[0] <= 0xDF) && ((uint8_t)target[1] & 0xC0) == 0x80) {
        return 2;
    } 
    else if (max_len >= 3 && ((uint8_t)target[0] >= 0xE0 && (uint8_t)target[0] <= 0xEF) && ((uint8_t)target[1] & 0xC0) == 0x80
               && ((uint8_t)target[2] & 0xC0) == 0x80) {
        return 3;
    } 
    else if (max_len >= 4 && ((uint8_t)target[0] >= 0xF0 && (uint8_t)target[0] <= 0xF7) && ((uint8_t)target[1] & 0xC0) == 0x80
               && ((uint8_t)target[2] & 0xC0) == 0x80 && ((uint8_t)target[3] & 0xC0) == 0x80) {
        return 4;
    }
    return 1;
}

/*----------------------------------------
 * @brief       查找字体索引
 * @param       target：UTF-8字符
 * @param       font_size：字体大小
 * @retval      字体索引
----------------------------------------*/
int FindFontIndex(char *target, uint32_t font_size)
{
    int i;
    int char_len = GetUtf8CharLength(target, 4);

    if (font_size == 32)
    {
        if (memcmp(target, "\xE6\x9B\xBE", 3) == 0) return 0;
        if (memcmp(target, "\xE9\x94\x98", 3) == 0) return 1;
        if (memcmp(target, "\xE9\x93\xA7", 3) == 0) return 2;
    }

    if (font_size == 16) {
        /* 使用宏定义FONT_16_INDEX_SIZE替代sizeof计算 */
        for (i = 0; i < FONT_16_INDEX_SIZE; i++) {
            if (strncmp(g_font_dot_matrix_16_index[i], (char *)target, char_len) == 0) {
                return i;
            }
        }
    }   

    if (font_size == 32) {
        /* 使用宏定义FONT_32_INDEX_SIZE替代sizeof计算 */
        for (i = 0; i < FONT_32_INDEX_SIZE; i++) {
            if (strncmp(g_font_dot_matrix_32_index[i], (char *)target, char_len) == 0) {
                return i;
            }
        }
    }

    return -1;
}

/*----------------------------------------
 * @brief       显示字符串
 * @param       x：字符串的X轴坐标
 * @param       y：字符串的Y轴坐标
 * @param       fc：字符串的前景色
 * @param       bc：字符串的背景色
 * @param       font_size：字符串的大小
 * @param       str：字符串
 * @retval      无
----------------------------------------*/
void lcd_display_string(uint32_t x, uint32_t y, uint32_t fc, uint32_t bc, uint32_t font_size,
                        char *str)
{
    uint32_t x_s = x;
    uint32_t i = 0;
    int32_t font_index = 0;
    int char_len = 0;
    uint8_t is_chinese = 0;

    while (str[i] != '\0') {
        char_len = GetUtf8CharLength(&str[i], 256); 
        is_chinese = ((uint8_t)str[i] > 0x7F) ? 1 : 0;

        font_index = FindFontIndex(&str[i], font_size);

        if (font_index < 0) {
            i += char_len;
            continue;
        }

        lcd_display_char(x, y, fc, bc, font_size, font_index, is_chinese);

        if (is_chinese) {
            x += font_size;
        } 
        else {
            x += font_size / 2;
        }

        i += char_len;

        if ((x + font_size) >= spilcddev.width) {
            x = x_s;
            y += font_size;
        }
    }
}

/*----------------------------------------
 * @brief       显示格式化字符串
 * @param       x：字符串的X轴坐标
 * @param       y：字符串的Y轴坐标
 * @param       fc：字符串的前景色
 * @param       bc：字符串的背景色
 * @param       font_size：字符串的大小
 * @param       str：格式化字符串模板
 * @retval      无
 * @note        支持可变参数列表的格式化字符串显示
----------------------------------------*/
void lcd_display_string_fmt(uint32_t x, uint32_t y, uint32_t fc, uint32_t bc, uint32_t font_size,
                        char *str, ...)
{
    va_list args;
    char temp_buf[256]; 
    va_start(args, str);
    vsnprintf(temp_buf, sizeof(temp_buf), str, args);  
    va_end(args);
    lcd_display_string(x, y, fc, bc, font_size, temp_buf);  
}

/*----------------------------------------
 * @brief       释放LCD与SPI总线(供进入AI聊天时, 让小智接管SPI2+LCD)
 * @note        释放后原工程的spilcd无法再绘制; 退出AI聊天时需重新调用spi_init+spilcd_init恢复
----------------------------------------*/
void lcd_release(void)
{
    if (panel_handle) {
        esp_lcd_panel_del(panel_handle);
        panel_handle = NULL;
    }
    if (spilcd_io_handle) {
        esp_lcd_panel_io_del(spilcd_io_handle);
        spilcd_io_handle = NULL;
    }
    spi_bus_remove_device(handle);   /* 移除main.c挂载的SPI设备(CS=GPIO2) */
    spi_bus_free(SPI2_HOST);         /* 释放SPI2总线, 小智可重新初始化 */
}