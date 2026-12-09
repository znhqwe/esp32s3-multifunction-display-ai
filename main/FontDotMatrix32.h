#ifndef __FONTDOTMATRIX32_H__
#define __FONTDOTMATRIX32_H__

/* ============ 统一中文字库头 ============
 * 16号字库 / GBK表 / 32号字库 的数组定义全部集中在 FontDotMatrix32.c
 * 本头只做声明, 供 spilcd.c / main.c 使用
 * 16号: 542项(ASCII+汉字)   32号: 542项(与16索引对齐)
 * 方向: 行扫描 bit0=最左
 */

#define FONT_16_INDEX_SIZE 542
#define FONT_32_INDEX_SIZE 542

/* 16号字库索引与点阵(定义于 FontDotMatrix32.c) */
extern const char* g_font_dot_matrix_16_index[FONT_16_INDEX_SIZE];
extern const char  g_font_dot_matrix_16[FONT_16_INDEX_SIZE][32];

/* GBK编码表(定义于 FontDotMatrix32.c), 与16索引一一对应 */
extern const uint8_t g_font_gbk[FONT_16_INDEX_SIZE][2];

/* 32号字库索引与点阵(定义于 FontDotMatrix32.c) */
extern const char* g_font_dot_matrix_32_index[FONT_32_INDEX_SIZE];
extern const char  g_font_dot_matrix_32[FONT_32_INDEX_SIZE][128];

#endif
