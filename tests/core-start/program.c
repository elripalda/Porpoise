typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32;
#define R16(a) (*(volatile u16*)(a))
#define R32(a) (*(volatile u32*)(a))
#define P8 (*(volatile u8*)0xCC008000)
#define P16 (*(volatile u16*)0xCC008000)
#define P32 (*(volatile u32*)0xCC008000)
#define PF (*(volatile float*)0xCC008000)
static void bp(u32 r,u32 v){P8=0x61;P32=(r<<24)|(v&0xffffff);}
static void cp(u8 r,u32 v){P8=0x08;P8=r;P32=v;}
static void xf(u32 a,u32 v){P8=0x10;P32=a;P32=v;}
static void xff(u32 a,const float*f,int n){P8=0x10;P32=((n-1)<<16)|a;for(int i=0;i<n;i++)PF=f[i];}
static void flush(void){for(int i=0;i<32;i++)P8=0;__asm__ volatile("sync");}
#define FIFO 0x00400000u
#define FSZ 0x40000u
#define XFB 0x00200000u
static const float I[12]={1,0,0,0,0,1,0,0,0,0,1,0};
static const float PR[6]={1,0,1,0,0,0};
static const float VP[6]={320,-240,16777215.f,662,582,16777215.f};
static void vtx(float x,float y,u32 c){PF=x;PF=y;PF=0;P32=c;}
__asm__(".section .text.start,\"ax\"\n.globl _start\n_start:\n lis 1,0x8070\n li 0,0\n stwu 0,-64(1)\n mfspr 3,920\n oris 3,3,0x4000\n mtspr 920,3\n lis 3,0x0C00\n ori 3,3,0x8000\n mtspr 921,3\n mfmsr 3\n ori 3,3,0x2000\n mtmsr 3\n isync\n bl main2\n1: b 1b\n.text\n");
void main2(void){
 for(u32 i=0;i<640*480/2;i++) R32(0xC0000000|(XFB+i*4))=0x10801080;
 R32(0xCC002000+0x1C)=XFB; R32(0xCC002000+0x24)=XFB+1280; R16(0xCC002048)=0x2850;
 R16(0xCC002000)=0x0F06;R32(0xCC002004)=0x476901AD;R32(0xCC002008)=0x02EA5140;R32(0xCC00200C)=0x00030018;R32(0xCC002010)=0x00020019;R32(0xCC002014)=0x410C410C;R32(0xCC002018)=0x40ED40ED;R16(0xCC00204A)=0x0100;R16(0xCC00206C)=0;R16(0xCC002002)=1;
 R16(0xCC000002)=0;
 R32(0xCC00300C)=FIFO;R32(0xCC003010)=FIFO+FSZ-32;R32(0xCC003014)=FIFO;
 R16(0xCC000020)=FIFO&0xffff;R16(0xCC000022)=FIFO>>16;R16(0xCC000024)=(FIFO+FSZ-32)&0xffff;R16(0xCC000026)=(FIFO+FSZ-32)>>16;
 R16(0xCC000028)=(FSZ-0x4000)&0xffff;R16(0xCC00002A)=(FSZ-0x4000)>>16;R16(0xCC00002C)=0x4000;R16(0xCC00002E)=0;
 R16(0xCC000030)=0;R16(0xCC000032)=0;R16(0xCC000034)=FIFO&0xffff;R16(0xCC000036)=FIFO>>16;R16(0xCC000038)=FIFO&0xffff;R16(0xCC00003A)=FIFO>>16;
 R16(0xCC000002)=0x11;
 cp(0x50,0x2200);cp(0x60,0);cp(0x70,1|(4<<1)|(1<<13)|(5<<14)|(1<<30));cp(0x80,0x80000000u);cp(0x90,0);cp(0x30,0);
 xff(0,I,12);xff(0x101A,VP,6);P8=0x10;P32=(6<<16)|0x1020;for(int i=0;i<6;i++)PF=PR[i];P32=1;
 xf(0x1005,0);xf(0x1008,1);xf(0x1009,1);xf(0x100E,1);xf(0x1010,1);xf(0x103F,0);xf(0x1018,0);
 bp(0x00,1<<4);bp(0x20,(342<<12)|342);bp(0x21,((342+639)<<12)|(342+479));bp(0x59,(171<<10)|171);
 bp(0x28,0);bp(0xC0,0x8FFFA);bp(0xC1,(1<<19)|(5<<4)|(7<<7)|(7<<10)|(7<<13));bp(0x40,0);bp(0x41,(1<<3)|(1<<4));bp(0x43,0);bp(0xF3,(7<<16)|(7<<19));bp(0xFE,0);
 for(u32 f=0;;f++){
  float d=(float)(int)(f&63)*(0.3f/64.f);
  P8=0x90;P16=3;vtx(-0.8f+d,-0.8f,0xff2020ff);vtx(0.0f+d,0.8f,0x20ff20ff);vtx(0.8f,-0.8f,0x2020ffff);
  bp(0x49,0);bp(0x4A,639|(479<<10));bp(0x4B,XFB>>5);bp(0x4D,40);bp(0x4E,256);bp(0x4F,0xff10);bp(0x50,0x4070);bp(0x51,0xffffff);
  bp(0x53,0x595000);bp(0x54,0x000015);
  bp(0x52,0x4803);bp(0x45,2);flush();
  /* a field's wait: the beam back at the top */
  while((R16(0xCC00202C)&0x7ff)<200);while((R16(0xCC00202C)&0x7ff)>=200);
 }}
