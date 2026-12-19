/*
 * AT32F403ACCT7 + ST7789 (240x320, 8 位 8080 并口) 点屏程序
 * 裸机直接操作寄存器, 使用上电默认的内部 8MHz 时钟, 不依赖固件库。
 *
 * 接线 (从原固件反汇编得到):
 *   D0~D7 = PA0~PA7     CS = PB3    RST = PB4    DC = PB5
 *   WR = PB8            RD = PB9    背光 = PA10 (高电平点亮)
 */
#include <stdint.h>

#define REG(a)          (*(volatile uint32_t *)(a))

#define CRM_APB2EN      REG(0x40021018)
#define IOMUX_REMAP     REG(0x40010004)

#define GPIOA_CFGLR     REG(0x40010800)
#define GPIOA_CFGHR     REG(0x40010804)
#define GPIOA_IDT       REG(0x40010808)
#define GPIOA_SCR       REG(0x40010810)

#define GPIOB_CFGLR     REG(0x40010C00)
#define GPIOB_CFGHR     REG(0x40010C04)
#define GPIOB_SCR       REG(0x40010C10)
#define GPIOB_CLR       REG(0x40010C14)

#define IWDG_KEY        REG(0x40003000)

#define PIN_CS          (1u << 3)
#define PIN_RST         (1u << 4)
#define PIN_DC          (1u << 5)
#define PIN_WR          (1u << 8)
#define PIN_RD          (1u << 9)
#define PIN_BL          (1u << 10)      /* PA10 */

#define LCD_W           320
#define LCD_H           240

#define BLACK           0x0000
#define WHITE           0xFFFF
#define RED             0xF800
#define GREEN           0x07E0
#define BLUE            0x001F
#define YELLOW          0xFFE0
#define CYAN            0x07FF
#define MAGENTA         0xF81F

/* 调试器可读的运行状态 */
volatile struct {
    uint32_t magic;         /* 0x4C434431 = 画面已画完 */
    uint32_t id;            /* RDDID(0x04) 读回值 */
    uint32_t pixel;         /* 回读的测试像素 R:G:B */
    uint32_t seconds;       /* 运行计数 */
} g_status;

static void delay_ms(uint32_t ms)
{
    while (ms--) {
        volatile uint32_t n = 800;      /* 8MHz 下约 1ms */
        while (n--) { }
        IWDG_KEY = 0xAAAA;              /* 若选项字节开了硬件看门狗, 喂狗 */
    }
}

/* ---------------- 总线 ---------------- */

static void data_pins_output(void) { GPIOA_CFGLR = 0x33333333; }
static void data_pins_input(void)  { GPIOA_CFGLR = 0x44444444; }

static void bus_write(uint8_t v)
{
    GPIOA_SCR = ((uint32_t)(uint8_t)~v << 16) | v;
    GPIOB_CLR = PIN_WR;
    GPIOB_SCR = PIN_WR;                 /* 上升沿锁存 */
}

static uint8_t bus_read(void)
{
    uint8_t v;
    volatile uint32_t n = 4;

    GPIOB_CLR = PIN_RD;
    while (n--) { }
    v = (uint8_t)GPIOA_IDT;
    GPIOB_SCR = PIN_RD;
    return v;
}

static void lcd_cmd(uint8_t c)
{
    GPIOB_CLR = PIN_CS | PIN_DC;
    bus_write(c);
    GPIOB_SCR = PIN_CS | PIN_DC;
}

static void lcd_data(uint8_t d)
{
    GPIOB_SCR = PIN_DC;
    GPIOB_CLR = PIN_CS;
    bus_write(d);
    GPIOB_SCR = PIN_CS;
}

/* 发命令后连续读 n 个字节 (含第一个空读) */
static void lcd_read(uint8_t cmd, uint8_t *buf, int n)
{
    int i;

    GPIOB_CLR = PIN_CS | PIN_DC;
    bus_write(cmd);
    GPIOB_SCR = PIN_DC;
    data_pins_input();
    for (i = 0; i < n; i++)
        buf[i] = bus_read();
    GPIOB_SCR = PIN_CS;
    data_pins_output();
}

/* ---------------- 初始化 ---------------- */

static void gpio_init(void)
{
    CRM_APB2EN |= (1u << 0) | (1u << 2) | (1u << 3);    /* IOMUX, GPIOA, GPIOB */

    /* PB3/PB4 默认是 JTAG, 改为仅保留 SWD */
    IOMUX_REMAP = (IOMUX_REMAP & ~(7u << 24)) | (2u << 24);

    GPIOB_SCR = PIN_CS | PIN_RST | PIN_DC | PIN_WR | PIN_RD;
    GPIOB_CFGLR = (GPIOB_CFGLR & ~0x00FFF000u) | 0x00333000u;   /* PB3,4,5 */
    GPIOB_CFGHR = (GPIOB_CFGHR & ~0x000000FFu) | 0x00000033u;   /* PB8,9 */

    data_pins_output();

    GPIOA_SCR = (uint32_t)PIN_BL << 16;                         /* 先关背光 */
    GPIOA_CFGHR = (GPIOA_CFGHR & ~0x00000F00u) | 0x00000300u;   /* PA10 */
}

/* 格式: 命令, 参数个数, 参数...  (与原固件一致) */
static const uint8_t init_table[] = {
    0x36, 1, 0x00,
    0x3A, 1, 0x55,
    0xB2, 5, 0x0C, 0x0C, 0x00, 0x33, 0x33,
    0xB7, 1, 0x71,
    0xBB, 1, 0x25,
    0xC0, 1, 0x2C,
    0xC2, 1, 0x01,
    0xC3, 1, 0x14,
    0xC4, 1, 0x20,
    0xC6, 1, 0x0F,
    0xD0, 2, 0xA4, 0xA1,
    0xE0, 14, 0xD0, 0x08, 0x0E, 0x0A, 0x0A, 0x06, 0x38,
              0x44, 0x50, 0x29, 0x15, 0x16, 0x33, 0x36,
    0xE1, 14, 0xD0, 0x07, 0x0D, 0x09, 0x08, 0x06, 0x33,
              0x33, 0x4D, 0x28, 0x16, 0x15, 0x33, 0x35,
    0x21, 0,
    0xB0, 2, 0x00, 0xD0,
    0x26, 1, 0x00,
    0x36, 1, 0xA0,                      /* 横屏 320x240 */
};

static void lcd_init(void)
{
    uint32_t i = 0;

    GPIOB_SCR = PIN_RST;  delay_ms(50);
    GPIOB_CLR = PIN_RST;  delay_ms(50);
    GPIOB_SCR = PIN_RST;  delay_ms(150);

    lcd_cmd(0x11);                      /* 退出睡眠 */
    delay_ms(200);

    while (i < sizeof(init_table)) {
        uint8_t cmd = init_table[i++];
        uint8_t n = init_table[i++];
        lcd_cmd(cmd);
        while (n--)
            lcd_data(init_table[i++]);
    }
    lcd_cmd(0x29);                      /* 开显示 */
}

/* ---------------- 画图 ---------------- */

static void lcd_window(int x, int y, int w, int h)
{
    int x1 = x + w - 1, y1 = y + h - 1;

    lcd_cmd(0x2A);
    lcd_data(x >> 8);  lcd_data(x);
    lcd_data(x1 >> 8); lcd_data(x1);
    lcd_cmd(0x2B);
    lcd_data(y >> 8);  lcd_data(y);
    lcd_data(y1 >> 8); lcd_data(y1);
}

static void lcd_fill(int x, int y, int w, int h, uint16_t color)
{
    uint32_t n = (uint32_t)w * h;

    lcd_window(x, y, w, h);
    lcd_cmd(0x2C);
    GPIOB_SCR = PIN_DC;
    GPIOB_CLR = PIN_CS;
    while (n--) {
        bus_write(color >> 8);
        bus_write((uint8_t)color);
        if ((n & 0xFFF) == 0)
            IWDG_KEY = 0xAAAA;
    }
    GPIOB_SCR = PIN_CS;
}

/* 5x7 点阵, 每字节一列, bit0 在上; 只收录用到的字符 */
static const char font_chars[] = "0123456789ABCDEFIKLNOSTUX";
static const uint8_t font[][5] = {
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E},
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36},
    {0x3E,0x41,0x41,0x41,0x22}, {0x7F,0x41,0x41,0x22,0x1C},
    {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x00,0x41,0x7F,0x41,0x00}, {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x04,0x08,0x10,0x7F},
    {0x3E,0x41,0x41,0x41,0x3E}, {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},
};

static void lcd_char(int x, int y, char c, int scale, uint16_t fg, uint16_t bg)
{
    int i, col, row;
    const uint8_t *g = 0;

    for (i = 0; font_chars[i]; i++)
        if (font_chars[i] == c)
            g = font[i];

    for (col = 0; col < 6; col++) {
        uint8_t bits = (g && col < 5) ? g[col] : 0;
        for (row = 0; row < 8; row++)
            lcd_fill(x + col * scale, y + row * scale, scale, scale,
                     (bits >> row) & 1 ? fg : bg);
    }
}

static void lcd_text(int x, int y, const char *s, int scale, uint16_t fg)
{
    for (; *s; s++, x += 6 * scale)
        lcd_char(x, y, *s, scale, fg, BLACK);
}

static void draw_screen(void)
{
    static const uint16_t bars[8] = {
        WHITE, YELLOW, CYAN, GREEN, MAGENTA, RED, BLUE, BLACK
    };
    int i;

    lcd_fill(0, 0, LCD_W, LCD_H, BLACK);
    for (i = 0; i < 8; i++)
        lcd_fill(i * 40, 0, 40, 80, bars[i]);

    /* 白色边框, 用来检查显示区域是否偏移 */
    lcd_fill(0, 0, LCD_W, 2, WHITE);
    lcd_fill(0, LCD_H - 2, LCD_W, 2, WHITE);
    lcd_fill(0, 0, 2, LCD_H, WHITE);
    lcd_fill(LCD_W - 2, 0, 2, LCD_H, WHITE);

    lcd_text(20, 100, "AT32F403A", 4, WHITE);
    lcd_text(20, 145, "LCD OK", 4, GREEN);
    lcd_text(20, 190, "COUNT", 3, YELLOW);
}

static void draw_count(uint32_t v)
{
    char s[7];
    int i;

    for (i = 5; i >= 0; i--, v /= 10)
        s[i] = '0' + v % 10;
    s[6] = 0;
    lcd_text(130, 190, s, 3, YELLOW);
}

int main(void)
{
    uint8_t b[4];

    gpio_init();
    lcd_init();

    lcd_read(0x04, b, 4);
    g_status.id = ((uint32_t)b[1] << 16) | (b[2] << 8) | b[3];

    /* 写一个红色像素再读回, 验证数据总线和显存 */
    lcd_fill(10, 10, 1, 1, RED);
    lcd_window(10, 10, 1, 1);
    lcd_read(0x2E, b, 4);
    g_status.pixel = ((uint32_t)b[1] << 16) | (b[2] << 8) | b[3];

    draw_screen();
    GPIOA_SCR = PIN_BL;                 /* 画完再开背光, 避免花屏闪一下 */
    g_status.magic = 0x4C434431;

    for (;;) {
        draw_count(g_status.seconds);
        delay_ms(1000);
        g_status.seconds++;
    }
}
