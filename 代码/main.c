/* AT89C51, 12 MHz, classic 12T core. Keil C51, SMALL model.
 * K5 cycles: timer, LEDs, LCD, motor. K1..4 are active low.
 * Timer: start/pause/reset. LEDs: reverse/speed/all on/off.
 * Motor: +10%/-10%/full/stop. Serial: 1/L R 2/B 3/A 0/O ?
 */
#include <REG51.H>
sbit MOTOR=P3^2;
sbit E_LCD=P2^4;
sbit RS_LCD=P2^3;
sbit RX_PIN=P3^0;
sbit TX_PIN=P3^1;
typedef unsigned char u8;
enum { WATCH, LIGHT, LCD, FAN };
enum { OFF, CHASE, FLASH, ON };
static const u8 code segments[]={63,6,91,79,102,109,125,7,127,111};
static const u8 code selects[]={0xfe,0xfd,0xfb,0xf7};
static const u8 code top[]="NAME: STUDENT       ";
static const u8 code bottom[]="ID: 00000000        ";
static const u8 code rates[]={40,20,10,5};
static volatile u8 mode, running, digits[4], ticks, duty;
static u8 divider, scan, phase;
static u8 effect, reverseDir, rate=1, pos, remaining, offset, scroll;
static u8 previous, stable, count;
static volatile u8 received, txByte;
static volatile bit ready, sending;
static u8 rxStep, rxByte, txStep;


/* Mode 2: 250 cycles = 250 us. 4 slots/ms, 40 slots/centisecond.
 * Disable all cathodes before changing the shared segment bus. */
void timer0(void) interrupt 1 using 1
{
    if(mode==FAN){
        if(++phase==20) phase=0;
        MOTOR=(phase<duty);
    }
    if(++divider & 3) return;
    if(mode==WATCH){
        P2=0xef;
        P0=segments[digits[scan]];
        P2=selects[scan]&0xef;
        scan=(scan+1)&3;
    }
    if(divider==40){
        divider=0;
        ++ticks;
        if(running && ++digits[3]==10){
            digits[3]=0;
            if(++digits[2]==10){
                digits[2]=0;
                if(++digits[1]==10){
                    digits[1]=0;
                    if(++digits[0]==10) digits[0]=0;
                }
            }
        }
    }
}
/* Software 9600 8N1 on P3.0/P3.1. One command, then its reply.
 * T1 auto-reloads every 40 us while idle. On start, TH1 changes
 * the period AFTER the next overflow. First sample at 40+104 us
 * from detection, remaining samples 104 us apart. High priority.
 */
void serialClock(void) interrupt 3 using 2
{
    if(!sending){
        if(rxStep==0){
            if(!RX_PIN){
                TH1=152;
                rxStep=1;
            }
            return;
        }
        if(rxStep==1){
            rxStep=2;
            return;
        }
        if(rxStep<10){
            rxByte>>=1;
            if(RX_PIN) rxByte|=128;
            if(++rxStep==10) TH1=216;
        }else{
            if(RX_PIN && !ready){received=rxByte;ready=1;}
            rxStep=0;
        }
    }else{
        if(txStep==0) TH1=152;
        else if(txStep==1) TX_PIN=0;
        else if(txStep<10){
            TX_PIN=txByte & 1;
            txByte>>=1;
        }else if(txStep==10){
            TX_PIN=1;
            TH1=216;
        }else{
            sending=0;
            txStep=0;
            return;
        }
        ++txStep;
    }
}
static void sendByte(u8 c)
{
    txByte=c;
    sending=1;
    while(sending){}
}
static void reply(const u8 code *s)
{
    while(*s) sendByte(*s++);
}
static void waitLoop(unsigned int n)
{
    volatile unsigned int i;
    for(i=0;i<n;++i){}
}
static void writeLCD(u8 rs,u8 v)
{
    RS_LCD=rs;
    P0=v;
    E_LCD=1;
    E_LCD=0;
    P0=0;
    RS_LCD=1;
    waitLoop(20);
}
static void initLCD(void)
{
    waitLoop(8000);
    writeLCD(0,0x30);waitLoop(2500);
    writeLCD(0,0x30);waitLoop(100);
    writeLCD(0,0x30);writeLCD(0,0x38);
    writeLCD(0,8);writeLCD(0,1);waitLoop(1200);
    writeLCD(0,6);
}
static void drawLCD(void)
{
    u8 i,j;
    for(i=0;i<32;i++){
        if(!(i&15)) writeLCD(0,i?0xc0:0x80);
        j=offset+(i&15);
        if(j>=20) j-=20;
        writeLCD(1,i<16?top[j]:bottom[j]);
    }
}
static void lights(u8 v)
{
    /* D1..3 on P1.5..7; D4..8 on P3.7..3. Keep UART pins high.
       Only call outside FAN, with motor disabled. */
    u8 x=3,i;
    P1=31|(v<<5);
    for(i=0;i<5;i++){
        if(v&8) x|=(0x80>>i);
        v>>=1;
    }
    P3=x;
}
static void render(void)
{
    if(effect==CHASE) lights(1u<<pos);
    else if(effect==FLASH) lights(pos?255:0);
    else lights(effect==ON?255:0);
    remaining=rates[rate];
}
static void enter(u8 next)
{
    if(mode==LCD) writeLCD(0,8);
    ET0=0;
    MOTOR=0; duty=phase=0;
    P0=0; P2=0xef;
    mode=next;
    if(next==FAN) P2=0xeb; /* IN1=1, IN2=0 */
    ET0=1;
    lights(0);
    if(next==LIGHT) render();
    if(next==LCD){
        offset=0;scroll=0;drawLCD();writeLCD(0,12);
    }
}
static void control(u8 k)
{
    if(k==16){enter((mode+1)&3);return;}
    if(mode==WATCH){
        if(k==1) running=1;
        if(k==2) running=0;
        if(k==4){
            ET0=0;running=0;
            digits[0]=digits[1]=digits[2]=digits[3]=0;
            ET0=1;
        }
    }else if(mode==LIGHT){
        if(k==1){reverseDir^=1;effect=CHASE;}
        if(k==2){rate=(rate+1)&3;effect=CHASE;}
        if(k==4) effect=ON;
        if(k==8) effect=OFF;
        render();
    }else if(mode==FAN){
        if(k==1 && duty<20) duty+=2;
        if(k==2 && duty) duty-=2;
        if(k==4) duty=20;
        if(k==8) duty=0;
    }
}
static void tick(void)
{
    u8 sample=(~P1)&31;
    if(sample!=previous){previous=sample;count=1;}
    else if(count<3 && ++count==3){
        if(!stable && sample) control(sample);
        stable=sample;
    }
    if(mode==LIGHT && !--remaining){
        if(effect==CHASE) pos=(pos+(reverseDir?7:1))&7;
        if(effect==FLASH) pos=!pos;
        render();
    }
    if(mode==LCD && ++scroll==35){
        scroll=0;if(++offset==20) offset=0;
        drawLCD();
    }
}
static void command(u8 c)
{
    if(c==13 || c==10) return;
    if(c>='a' && c<='z') c-=32;
    switch(c){
    case '1': case 'L': effect=CHASE;reverseDir=0;pos=0;break;
    case 'R': effect=CHASE;reverseDir=1;pos=7;break;
    case '2': case 'B': effect=FLASH;pos=1;break;
    case '3': case 'A': effect=ON;break;
    case '0': case 'O': effect=OFF;break;
    case '?': if(mode!=LIGHT){reply("OFF\r\n");return;} break;
    default: reply("ERR\r\n");return;
    }
    if(c!='?') enter(LIGHT);
    if(effect==OFF) reply("OFF\r\n");
    if(effect==ON) reply("ON\r\n");
    if(effect==FLASH) reply("BLINK\r\n");
    if(effect==CHASE){
        if(reverseDir) reply("D8>D1\r\n");
        else reply("D1>D8\r\n");
    }
}
void main(void)
{
    u8 last=0,c;
    P3=3;P1=31;P0=0;P2=0xef;
    initLCD();
    effect=CHASE;
    TMOD=0x22;
    TH0=TL0=6;             /* 250 us, 40 ticks per 10 ms */
    SCON=0;
    TH1=TL1=216;
    PT1=1;ET0=1;ET1=1;TR1=1;TR0=1;EA=1;
    for(;;){
        if(last!=ticks){++last;tick();}
        if(ready){
            c=received;ready=0;
            command(c);
        }
    }
}
