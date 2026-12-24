#include <reg51.h>

#define u8 unsigned char
#define u16 unsigned int

// ================= 引脚定义 =================
sbit DIG_TENS  = P2^0; // 数码管十位
sbit DIG_UNITS = P2^1; // 数码管个位

sbit LED_FAULT = P2^2; // 违规指示灯
sbit BEEP      = P2^3; 

sbit KEY_START  = P1^4;
sbit KEY_RESET  = P1^5;
sbit KEY_ANSWER = P1^6;

// ================= 共阴极段码表 0~9 =================
u8 code seg_code[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

// ================= 全局变量 =================
volatile u8 display_buf[2] = {0, 0}; // 显示缓存，存0~9的数字，11代表空白，12代表'-'
u8 state = 0;               // 系统状态
u8 player = 0;              // 违规或抢答成功的台号
volatile u8 timer = 0;              // 倒计时变量
volatile u16 tick = 0;

#define SHOW_PLAYER 4
#define SHOW_SECONDS 3

// 每个阶段从完整的一秒开始计时，数码管扫描继续运行
void StartTimer(u8 seconds) {
    ET0 = 0;
    tick = 0;
    timer = seconds;
    ET0 = 1;
}

// ================= 延时函数 =================
void Delay_ms(u16 ms) {
    u16 i, j;
    for(i = ms; i > 0; i--) for(j = 110; j > 0; j--);
}

// ================= 定时器初始化 (2ms) =================
void Timer0_Init() {
    TMOD &= 0xF0;
    TMOD |= 0x01;
    TH0 = (65536 - 2000) / 256; // 2ms 中断一次
    TL0 = (65536 - 2000) % 256;
    ET0 = 1; EA = 1; TR0 = 1;
}

// ================= 定时器0中断（扫描与计时） =================
void Timer0_ISR() interrupt 1 {

    static u8 scan_idx = 0;
    
    TH0 = (65536 - 2000) / 256;
    TL0 = (65536 - 2000) % 256;
    
    // 1秒计时逻辑
    tick++;
    if(tick >= 500) { // 2ms * 500 = 1000ms = 1s
        tick = 0;
        if(timer > 0) timer--;
    }
    
    // 数码管动态扫描
    P0 = 0x00; // 共阴，段选全灭
    DIG_TENS = 1; DIG_UNITS = 1; // 关所有位选
    
    if(scan_idx == 0) {
        // 扫十位
        if(display_buf[0] == 11) P0 = 0x00; // 空白
        else if(display_buf[0] == 12) P0 = 0x40; // '-'
        else P0 = seg_code[display_buf[0]];
        DIG_TENS = 0; // 开十位
    } else {
        // 扫个位
        if(display_buf[1] == 11) P0 = 0x00;
        else if(display_buf[1] == 12) P0 = 0x40;
        else P0 = seg_code[display_buf[1]];
        DIG_UNITS = 0; // 开个位
    }
    scan_idx = !scan_idx;
}

// ================= 按键扫描与逻辑处理 =================
void Key_Scan() {
    u8 k = 0;
    
    // 1. 复位按键
    if(KEY_RESET == 0) {
        Delay_ms(10);
        if(KEY_RESET == 0) {
            state = 0; player = 0; timer = 0;
            display_buf[0] = 12; display_buf[1] = 12; // 显示 '- -'
            BEEP = 1; LED_FAULT = 1; 
            while(KEY_RESET == 0);
            return;
        }
    }

    // 2. 主持人开始按键
    if(KEY_START == 0 && state == 0) {
        Delay_ms(10);
        if(KEY_START == 0) {
            state = 1; StartTimer(10); player = 0;
            BEEP = 1; LED_FAULT = 1; 
            return;
        }
    }

    // 3. 判断选手按键
    if(P1 != 0xFF) {
        if((P1 & 0x01) == 0) k = 1;
        else if((P1 & 0x02) == 0) k = 2;
        else if((P1 & 0x04) == 0) k = 3;
        else if((P1 & 0x08) == 0) k = 4;
    }
    
    if(k > 0 && (state == 0 || state == 1)) {
        Delay_ms(10);
        if(P1 & (1 << (k - 1))) return;

        if(state == 1 && timer > 0) {
            // 锁定首位抢答者，显示期间忽略其他选手，无需等松键
            state = SHOW_PLAYER;
            player = k;
            display_buf[0] = 0;
            display_buf[1] = player;
            StartTimer(SHOW_SECONDS);
            BEEP = 1; LED_FAULT = 1;
        }
        else if(state == 0) {
            // 提前抢答违规
            state = 3; player = k;
            BEEP = 0; LED_FAULT = 0; 
            display_buf[0] = 0;
            display_buf[1] = player; // 显示违规台号 01~04
            while(P1 != 0xFF);
        }
    }

    // 4. 答完按键 (只在状态2有效)
    if(KEY_ANSWER == 0 && state == 2) {
        Delay_ms(10);
        if(KEY_ANSWER == 0) {
            // 答题成功，停止蜂鸣器，恢复待机状态
            BEEP = 1; LED_FAULT = 1; 
            state = 0; 
            display_buf[0] = 12; display_buf[1] = 12; // 恢复 '- -'
            while(KEY_ANSWER == 0);
        }
    }
}

// ================= 主函数 =================
void main() {
    u8 remaining;
    Timer0_Init();
    
    // 初始状态显示 '- -'
    display_buf[0] = 12; 
    display_buf[1] = 12;
    BEEP = 1;        
    LED_FAULT = 1;   // 默认灯灭
    
    while(1) {
        Key_Scan();
        
        // 处理倒计时显示与超时判断
        if(state == SHOW_PLAYER && timer == 0) {
            state = 2;
            StartTimer(30);
        }
        if(state == 1 || state == 2) {
            remaining = timer;
            if(remaining > 0) {
                display_buf[0] = remaining / 10;
                display_buf[1] = remaining % 10;
            } else {
                if(state == 1) {
                    display_buf[0] = 12; display_buf[1] = 12;
                } else {
                    display_buf[0] = 0; display_buf[1] = player;
                }
                state = 3;
                BEEP = 0; LED_FAULT = 0;
            }
        }
    }
}
