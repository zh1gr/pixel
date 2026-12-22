// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once
#include "config.h"
#include "graphics.h"

#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

// ── display ──
namespace Screen {
constexpr uint8_t SDA_PIN=Board::sda, SCL_PIN=Board::scl;
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0,U8X8_PIN_NONE,SCL_PIN,SDA_PIN);
inline void begin(){ Wire.begin(SDA_PIN,SCL_PIN); oled.setBusClock(Power::busClock); oled.setI2CAddress(0x3C<<1); oled.begin(); oled.setPowerSave(0); oled.setContrast(100); }
constexpr uint32_t stepMs=84, startPause=2000, endPause=3000;
constexpr int endMargin=4;
inline void titleFont(){oled.setFont((Profile::language==Language::Russian||Profile::language==Language::Kazakh)?u8g2_font_unifont_t_cyrillic:u8g2_font_unifont_t_latin);}
inline bool smallFont=false,mixedTitleFont=false;
inline int specialIndex(uint16_t cp){
 switch(cp){
 case 0x04d8: return 0;
 case 0x04d9: return 1;
 case 0x0492: return 2;
 case 0x0493: return 3;
 case 0x049a: return 4;
 case 0x049b: return 5;
 case 0x04a2: return 6;
 case 0x04a3: return 7;
 case 0x04e8: return 8;
 case 0x04e9: return 9;
 case 0x04b0: return 10;
 case 0x04b1: return 11;
 case 0x04ae: return 12;
 case 0x04af: return 13;
 case 0x04ba: return 14;
 case 0x04bb: return 15;
 case 0x0406: return 16;
 case 0x0456: return 17;
 default:return -1;}}
inline const uint8_t* specialSmall(int i){static constexpr uint8_t rows[18][8]={{14,17,1,15,17,17,14,0},{0,0,14,1,15,17,14,0},{31,16,16,30,16,16,16,0},{0,0,31,16,30,16,16,0},{17,18,20,24,20,18,17,1},{0,0,18,20,24,20,18,1},{17,17,17,31,17,17,17,1},{0,0,17,17,31,17,17,1},{14,17,17,31,17,17,14,0},{0,0,14,17,31,17,14,0},{17,17,10,4,31,4,4,0},{0,0,17,10,4,31,4,4},{17,17,10,10,4,4,4,0},{0,0,17,17,10,4,4,4},{16,16,16,30,17,17,17,0},{16,16,16,30,17,17,17,0},{14,4,4,4,4,4,14,0},{4,0,12,4,4,4,14,0}};return rows[i];}
inline uint16_t codepoint(const char* g){unsigned char a=g[0],b=g[1];return a<128?a:a<224?((a&31)<<6)|(b&63):0;}
inline const uint8_t* footerGlyph(uint16_t cp){
 static const uint8_t rows[][7]={{4,15,14,8,15,8,15},{2,15,14,8,15,8,15},{28,8,15,9,9,3,0},{0,15,15,8,8,8,8},{7,8,8,14,8,8,7},{14,8,8,14,1,1,14},{15,4,4,4,4,4,15},{2,14,14,4,4,4,15},{6,2,2,2,2,2,30},{12,12,12,14,10,10,22},{16,20,20,30,22,22,22},{28,8,8,15,9,9,9},{0,0,18,28,28,22,18},{4,0,27,27,29,29,25},{12,26,10,12,4,12,8},{1,25,25,25,25,14,0},{4,12,12,10,10,30,18},{15,8,8,14,9,9,14},{14,9,9,14,9,9,15},{15,8,8,8,8,8,8},{14,10,10,10,10,30,18},{15,8,8,15,8,8,15},{30,14,14,14,14,30,22},{14,11,3,6,3,3,14},{27,27,27,29,29,25,25},{14,27,27,29,29,29,25},{18,22,28,28,20,18,18},{15,9,9,9,9,9,25},{26,26,30,30,30,18,18},{25,25,25,31,25,25,25},{14,11,25,25,25,11,14},{31,25,25,25,25,25,25},{14,9,9,14,8,8,8},{7,8,8,8,8,8,7},{30,4,4,4,4,4,4},{26,10,14,12,4,12,8},{4,14,30,30,30,14,4},{26,10,12,4,12,10,18},{18,18,18,18,18,30,2},{25,25,25,9,15,1,1},{21,21,21,21,21,21,31},{22,22,22,30,22,30,2},{24,8,14,9,9,9,14},{17,17,29,23,23,23,29},{8,8,8,14,9,9,14},{30,2,1,15,1,2,30},{22,30,26,26,26,30,22},{15,9,9,15,13,9,25},{14,10,3,15,11,11,15},{14,8,30,27,9,11,14},{14,10,10,14,10,10,14},{31,30,16,16,16,16,16},{15,11,9,8,15,31,17},{14,11,11,31,8,8,15},{26,14,14,14,14,10,26},{14,11,11,6,3,11,14},{11,11,11,13,13,9,9},{10,6,11,11,13,13,9},{22,20,28,28,20,22,18},{15,15,9,9,9,25,25},{18,26,26,30,30,18,18},{9,9,11,15,11,9,9},{14,15,9,9,9,15,14},{15,15,9,9,9,9,9},{14,9,9,9,14,8,8},{7,14,8,8,8,14,7},{15,14,4,4,4,4,4},{18,10,12,4,4,12,8},{4,4,14,29,29,14,4},{10,14,12,4,12,10,26},{18,18,26,18,31,15,1},{9,9,9,9,15,7,1},{21,21,21,21,21,31,31},{22,22,30,16,30,31,0},{24,24,8,14,10,10,14},{17,17,25,29,31,31,29},{8,8,8,14,11,11,14},{14,10,3,15,3,10,14},{22,22,26,26,26,22,22},{14,14,10,14,14,10,10},{0,0,12,12,10,30,26},{0,0,12,12,10,30,26},{4,0,12,12,10,30,26},{12,0,12,12,10,30,26},{4,0,12,12,10,30,26},{12,12,12,14,10,30,18},{14,12,12,14,28,28,22},{15,8,8,8,12,7,6},{0,15,14,8,15,8,15},{0,15,14,8,15,8,15},{0,15,14,8,15,8,15},{2,15,14,8,15,8,15},{4,14,14,4,4,4,15},{0,14,14,4,4,4,15},{0,14,14,4,4,4,15},{2,14,14,4,4,4,15},{30,27,25,29,25,27,30},{6,0,25,29,29,27,27},{4,4,15,25,25,9,14},{0,4,15,25,25,9,14},{0,4,15,25,25,9,14},{14,4,15,25,25,9,14},{10,4,15,25,25,9,14},{9,10,6,6,6,10,9},{0,14,26,26,26,30,0},{4,0,25,9,9,9,14},{0,0,25,9,9,9,14},{6,0,25,9,9,9,14},{10,0,25,9,9,9,14},{0,0,26,12,4,4,4},{8,14,10,10,14,8,8},{12,10,12,12,10,10,14},{12,4,12,14,7,11,15},{2,0,12,14,7,11,15},{4,10,14,1,15,27,15},{14,10,14,1,15,27,15},{10,0,14,1,15,27,15},{6,2,14,10,15,11,15},{30,14,15,31,28,28,30},{7,8,8,8,7,2,6},{4,4,6,15,31,8,15},{2,0,6,15,31,8,15},{4,2,14,9,31,8,15},{10,0,14,9,31,8,15},{12,4,8,12,4,4,15},{2,0,8,12,4,4,15},{4,10,12,4,4,4,15},{14,0,12,4,4,4,15},{12,6,6,15,9,9,14},{14,10,14,11,9,9,9},{12,4,0,15,9,9,14},{2,0,4,15,9,9,14},{4,10,14,11,9,11,14},{14,10,14,11,9,11,14},{10,0,14,11,9,11,14},{4,0,0,30,0,0,4},{0,14,26,10,10,30,0},{12,4,0,9,9,11,15},{2,4,0,9,9,11,15},{4,10,9,9,9,11,15},{10,0,9,9,9,11,15},{4,0,2,10,4,4,8},{8,8,14,9,9,14,8},{4,0,10,12,4,4,8},{28,0,28,28,28,28,28},{4,0,4,4,12,8,14}};
 if(cp>=0x400&&cp<0x450)return rows[cp-0x400];if(cp>=0xc0&&cp<0x100)return rows[80+cp-0xc0];if(cp==0xa1)return rows[144];if(cp==0xbf)return rows[145];return nullptr;}
inline void selectGlyphFont(uint16_t cp){if(!smallFont&&mixedTitleFont)oled.setFont(cp>=0x0400&&cp<=0x052f?u8g2_font_unifont_t_cyrillic:u8g2_font_unifont_t_latin);}
inline int glyphWidth(const char* g){uint16_t cp=codepoint(g);selectGlyphFont(cp);if(smallFont&&specialIndex(cp)>=0)return 6;return smallFont&&footerGlyph(cp)?6:oled.getUTF8Width(g);}
inline void glyphDraw(int x,int baseline,const char* g){
 uint16_t cp=codepoint(g);selectGlyphFont(cp);int i=specialIndex(cp);
 if(smallFont&&i>=0){const uint8_t* r=specialSmall(i);for(int y=0;y<8;++y)for(int c=0;c<5;++c)if(r[y]&(16>>c))oled.drawPixel(x+c,baseline-7+y);return;}
 if(smallFont){if(const uint8_t* r=footerGlyph(cp)){for(int y=0;y<7;++y)for(int c=0;c<5;++c)if(r[y]&(16>>c))oled.drawPixel(x+c,baseline-7+y);return;}}
 oled.drawUTF8(x,baseline,g);
}
inline int textWidth(const char* s){int width=0;for(const char* q=s;*q;){char glyph[5]{};unsigned char c=*q;unsigned n=c<128?1:c<224?2:c<240?3:4;unsigned j=0;while(j<n&&q[j]){glyph[j]=q[j];++j;}width+=glyphWidth(glyph);q+=j;}return width;}
inline uint32_t readingTime(const char* s,uint32_t minimum=10000,bool mixed=false){smallFont=false;mixedTitleFont=mixed;titleFont();int w=textWidth(s);uint32_t t=w>128?startPause+(w-128+endMargin)*stepMs+endPause+100:0;return (t>minimum?t:minimum)+DisplayLayout::readingAllowanceMs;}
struct Scroll {
 char previous[128]{}; uint32_t started=0; int previousWidth=0;
 int offset(const char* s,int width,int viewport,uint32_t now){
  if(strcmp(previous,s)||previousWidth!=viewport){snprintf(previous,sizeof(previous),"%s",s);started=now;previousWidth=viewport;}
  if(width<=viewport)return 0;
  const uint32_t travel=width-viewport+endMargin, duration=travel*stepMs;
  uint32_t phase=(now-started)%(startPause+endPause+2*duration);
  if(phase<startPause)return 0;
  phase-=startPause;
  if(phase<duration)return phase/stepMs;
  phase-=duration;
  if(phase<endPause)return travel;
  return travel-(phase-endPause)/stepMs;
 }
};
inline Scroll titleScroll, nameScroll, peerScroll;
// Render glyphs individually to avoid unsigned coordinate wrap at the left edge.
inline void line(const char* s,int left,int right,int top,int bottom,int baseline,Scroll& scroll,bool centered,uint32_t now){
 if(!s)s="";
 int width=textWidth(s), viewport=right-left;
 int offset=scroll.offset(s,width,viewport,now);
 int x=left+(width<=viewport?(centered?(viewport-width)/2:viewport-width):0)-offset;
 oled.setClipWindow(left,top,right,bottom);
 for(const char* q=s;*q;){char glyph[5]{}; unsigned char c=*q; unsigned n=c<128?1:c<224?2:c<240?3:4; unsigned j=0;while(j<n&&q[j]){glyph[j]=q[j];++j;} int gw=glyphWidth(glyph);if(x>=0&&x+gw>left&&x<right)glyphDraw(x,baseline,glyph);x+=gw;q+=j;if(x>=right)break;}
 oled.setMaxClipWindow();
}
inline void title(const char* s,uint32_t now,bool mixed=false){
 smallFont=false;mixedTitleFont=mixed;titleFont();
 line(s,0,DisplayLayout::width,0,DisplayLayout::titleBottom,12,titleScroll,true,now);
}
// 9x9 icon, x=116..124, y=45..53; outside the animated face.
inline void relationship(int affinity){
 constexpr int x=116,y=45;
 oled.setClipWindow(x,y,x+9,y+9);
 if(affinity>=60){
  static constexpr uint8_t heart[9]={0x00,0x6c,0xfe,0xfe,0x7c,0x38,0x10,0x00,0x00};
  for(int row=0;row<9;++row)for(int col=0;col<8;++col)if(heart[row]&(0x80>>col))oled.drawPixel(x+1+col,y+row);
 }else if(affinity>=20){oled.drawHLine(x+1,y+4,7);oled.drawVLine(x+4,y+1,7);}
 else if(affinity<=-60){oled.drawLine(x+1,y+1,x+7,y+7);oled.drawLine(x+7,y+1,x+1,y+7);}
 else if(affinity<=-20){oled.drawHLine(x+1,y+4,7);}
 else{oled.drawHLine(x+1,y+2,7);oled.drawHLine(x+1,y+6,7);}
 oled.setMaxClipWindow();
}
inline void drawPairing(uint32_t pin){
 oled.setMaxClipWindow();oled.clearBuffer();oled.setFont(u8g2_font_5x7_tf);
 oled.drawStr(56,11,"PIN");
 Pairing::drawDigits(oled,pin);
}
inline void footer(const char* name,const char* peer,unsigned count,uint32_t now){
 smallFont=true;oled.setFont(u8g2_font_5x7_tf);
 int peerWidth=peer&&*peer?min(44,textWidth(peer)):0;
 int right=peerWidth?128-peerWidth-2:108;
 right=min(108,right);
 line(name,128-right,right,56,64,63,nameScroll,true,now);
 if(count){char buf[4];snprintf(buf,sizeof(buf),"%u",count);oled.setClipWindow(0,56,20,64);oled.drawDisc(3,59,2);oled.drawStr(8,63,buf);oled.setMaxClipWindow();}
 if(peerWidth)line(peer,128-peerWidth,128,56,64,63,peerScroll,false,now);
 else{peerScroll.previous[0]=0;peerScroll.previousWidth=0;}
 smallFont=false;
}
}

// ── face ──
namespace Face {
inline void draw(DisplayLayout::Geometry geometry,Mood mood,int dx,int dy,int openness,uint32_t now,bool talking){
 drawTo(Screen::oled,geometry,mood,dx,dy,openness,now,talking,U8G2_DRAW_UPPER_LEFT|U8G2_DRAW_UPPER_RIGHT);
}
}
