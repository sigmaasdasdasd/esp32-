#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include "game.h"
static constexpr int SCK_PIN=18,MOSI_PIN=23,TFT_CS=14,TFT_DC=27,TFT_RST=26,SD_CS=5,SD_MISO=19;
static constexpr int JX=34,JY=35,JSW=32,UP=25,DOWN=33,OK=13,BACK=16;
static constexpr int DW=160,DH=90,DEAD=720;
#define JOY_X_REVERSED 0
#define JOY_Y_REVERSED 0
Adafruit_ST7735 tft(TFT_CS,TFT_DC,TFT_RST);
uint16_t lineBuf[DW]; int centerX=2048,centerY=2048; uint32_t lastFrame;
struct Key{bool raw=false,stable=false;uint32_t changed=0;};
Key ku,kd,ko,kb,kj;
bool key(int pin,Key& k){bool r=digitalRead(pin)==LOW;uint32_t n=millis();if(r!=k.raw){k.raw=r;k.changed=n;}if(n-k.changed>=25)k.stable=k.raw;return k.stable;}
void calibrate(){uint32_t x=0,y=0;for(int i=0;i<16;i++){x+=analogRead(JX);y+=analogRead(JY);delay(4);}centerX=x/16;centerY=y/16;}
unsigned controls(){
 unsigned k=0;int x=analogRead(JX),y=analogRead(JY);
#if JOY_X_REVERSED
 if(x>centerX+DEAD)k|=Left;else if(x<centerX-DEAD)k|=Right;
#else
 if(x<centerX-DEAD)k|=Left;else if(x>centerX+DEAD)k|=Right;
#endif
#if JOY_Y_REVERSED
 if(y>centerY+DEAD)k|=Gas;else if(y<centerY-DEAD)k|=Brake;
#else
 if(y<centerY-DEAD)k|=Gas;else if(y>centerY+DEAD)k|=Brake;
#endif
 bool u=key(UP,ku),d=key(DOWN,kd);if(u)k|=Gas;if(d)k|=Brake;if(u&&d)k|=Reset;
 if(key(OK,ko))k|=Use;if(key(BACK,kb))k|=Pause;if(key(JSW,kj))k|=Jump;return k;
}
void setup(){
 Serial.begin(115200);pinMode(TFT_CS,OUTPUT);pinMode(SD_CS,OUTPUT);digitalWrite(TFT_CS,HIGH);digitalWrite(SD_CS,HIGH);
 pinMode(UP,INPUT_PULLUP); pinMode(DOWN,INPUT_PULLUP);
 pinMode(OK,INPUT_PULLUP); pinMode(BACK,INPUT_PULLUP);
 pinMode(JSW,INPUT_PULLUP); analogReadResolution(12);
 SPI.begin(SCK_PIN,SD_MISO,MOSI_PIN);tft.initR(INITR_BLACKTAB);tft.setRotation(1);tft.fillScreen(ST77XX_BLACK);
 tft.setTextColor(ST77XX_WHITE);tft.setCursor(4,4);tft.println("SA-ADV ESP32");tft.println("SD init...");
 if(!SD.begin(SD_CS,SPI,10000000)){tft.setTextColor(ST77XX_RED);tft.println("SD ERROR");while(true)delay(100);}
 calibrate();Serial.printf("TFT %dx%d heap=%u\n",tft.width(),tft.height(),ESP.getFreeHeap());lastFrame=millis();
}
void loop(){uint32_t n=millis();float dt=(n-lastFrame)*.001f;if(dt<.015f)return;lastFrame=n;tick(controls(),dt);
 tft.startWrite();tft.setAddrWindow(0,19,DW,DH);
 for(int y=0;y<DH;y++){int sy=y*135/DH;for(int x=0;x<DW;x++){uint16_t p=screen[sy][x*240/DW];lineBuf[x]=(p>>8)|(p<<8);}tft.writePixels(lineBuf,DW,true,false);}tft.endWrite();
}