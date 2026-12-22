// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once

#include <stdint.h>
#include <cstdlib>
#include "protocol.h"

// ── layout ──
namespace DisplayLayout {
enum class Panel : uint8_t { Monochrome, YellowBlue };
// Production: single-color 128x64 SSD1306. For older two-color modules,
// set PIXEL_PANEL_YELLOW_BLUE=1 in config.h to keep the face permanently below the yellow strip.
#if defined(PIXEL_PANEL_YELLOW_BLUE) && PIXEL_PANEL_YELLOW_BLUE
constexpr Panel panel = Panel::YellowBlue;
#else
constexpr Panel panel = Panel::Monochrome;
#endif
constexpr bool adaptive = panel == Panel::Monochrome;

constexpr int width = 128;
constexpr int height = 64;
constexpr int titleBottom = 16;
constexpr int footerTop = 56;
constexpr int full = 1000;
constexpr uint32_t transitionMs = 400;
// A transition plus the worst active frame interval (100 ms in hot mode)
// and margin. Added to message lifetime, not taken from reading time.
constexpr uint32_t readingAllowanceMs = adaptive ? transitionMs + 200 : 0;

struct Geometry {
    int expansion = 0; // 0 = original compact face; 1000 = large idle face
    int scale() const { return full + expansion / 4; }
    int length(int n) const {
        int scaled = n * scale();
        return (scaled + (scaled < 0 ? -full/2 : full/2)) / full;
    }
    int x(int value) const { return 64 + length(value - 64); }
    int y(int value) const { return 55 + length(value - 55); }
    // Shared by face and future action renderers. Rectangles use exclusive
    // right/bottom bounds. No action renderer may draw into the footer.
    int top() const { return expansion == 0 ? titleBottom : 0; }
    int bottom() const { return footerTop; }
};

struct Transition {
    explicit Transition(bool enabled = adaptive) : enabled_(enabled) {}
    void begin(uint32_t now) {
        from_ = target_ = level_ = enabled_ ? full : 0;
        started_ = now;
    }
    // Call on every loop, even when drawing is rate-limited. Use unsigned
    // subtraction to tolerate millis() overflow.
    void update(uint32_t now, bool hasTitle) {
        uint32_t elapsed = now - started_;
        if (elapsed >= transitionMs) level_ = target_;
        else {
            int32_t t = int32_t(elapsed * full / transitionMs);
            // Smoothstep, evaluated from elapsed time rather than frame count.
            int32_t eased = t * t * (3 * full - 2 * t) / (full * full);
            level_ = from_ + (target_ - from_) * eased / full;
        }
        const int desired = enabled_ && !hasTitle ? full : 0;
        if (desired != target_) {
            from_ = level_;
            target_ = desired;
            started_ = now;
        }
    }
    Geometry geometry() const { return Geometry{level_}; }
    // Make title and associated peer indicator visible together, only after
    // the compact face is reached. No title pixels can overlap the face.
    bool titleReady() const { return level_ == 0; }
    bool moving() const { return level_ != target_; }
private:
    bool enabled_;
    int from_=0, target_=0, level_=0;
    uint32_t started_=0;
};
}

// Large six-digit pairing PIN, two groups of three. Drawn separately from
// the face and footer; no dependency on extra font tables.
namespace Pairing {
template<class D> inline void drawDigits(D& d,uint32_t pin){
 static constexpr uint8_t segments[10]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
 unsigned divisor=100000;
 for(int i=0;i<6;++i){
  const int x=7+i*18+(i>=3?6:0),y=22;
  const uint8_t mask=segments[(pin/divisor)%10];divisor/=10;
  if(mask&1)d.drawBox(x+3,y,10,3);
  if(mask&2)d.drawBox(x+13,y+3,3,10);
  if(mask&4)d.drawBox(x+13,y+15,3,10);
  if(mask&8)d.drawBox(x+3,y+25,10,3);
  if(mask&16)d.drawBox(x,y+15,3,10);
  if(mask&32)d.drawBox(x,y+3,3,10);
  if(mask&64)d.drawBox(x+3,y+13,10,3);
 }
}
}
// Bitmap pixels fit within the same face region as built-in expressions.
// 64 x 28, row-major, MSB first. Uniform aspect ratio; no footer pixels.
namespace CustomFace {
template<typename D> void draw(D& d,DisplayLayout::Geometry g,const uint8_t* bits){
 namespace W=RemoteWire::AssetWire;
 const int h=g.bottom()-g.top(),w=h*W::width/W::height,x0=(DisplayLayout::width-w)/2;
 for(int y=0;y<W::height;++y)for(int x=0;x<W::width;++x){
  if(!(bits[y*(W::width/8)+x/8]&(0x80u>>(x&7))))continue;
  const int x1=x0+x*w/W::width,x2=x0+(x+1)*w/W::width;
  const int y1=g.top()+y*h/W::height,y2=g.top()+(y+1)*h/W::height;
  if(x2>x1&&y2>y1)d.drawBox(x1,y1,x2-x1,y2-y1);
 }
}
}
// ── face_render ──
enum class Mood : uint8_t { Normal, Happy, Angry, Sad, Surprised, Sleep, Confused, Wink, Excited, Bored, Skeptical, Scared };
namespace Face {
// A coordinate adapter: preserve the exact original compact drawing and
// scale eyes, mouth and movement together for the mono OLED idle layout.
// Future action renderers can use the same geometry and drawing primitives.
template<class Display>
struct Canvas {
 Display &out;
 DisplayLayout::Geometry g;
 void drawRBox(int x,int y,int w,int h,int r){out.drawRBox(g.x(x),g.y(y),g.length(w),g.length(h),g.length(r));}
 void drawBox(int x,int y,int w,int h){out.drawBox(g.x(x),g.y(y),g.length(w),g.length(h));}
 void drawLine(int x1,int y1,int x2,int y2){out.drawLine(g.x(x1),g.y(y1),g.x(x2),g.y(y2));}
 void drawHLine(int x,int y,int w){out.drawHLine(g.x(x),g.y(y),g.length(w));}
 void drawTriangle(int x1,int y1,int x2,int y2,int x3,int y3){out.drawTriangle(g.x(x1),g.y(y1),g.x(x2),g.y(y2),g.x(x3),g.y(y3));}
 void drawCircle(int x,int y,int r){out.drawCircle(g.x(x),g.y(y),g.length(r));}
 void drawCircle(int x,int y,int r,uint8_t opt){out.drawCircle(g.x(x),g.y(y),g.length(r),opt);}
 void drawDisc(int x,int y,int r){out.drawDisc(g.x(x),g.y(y),g.length(r));}
 void drawEllipse(int x,int y,int rx,int ry){out.drawEllipse(g.x(x),g.y(y),g.length(rx),g.length(ry));}
 void setDrawColor(uint8_t color){out.setDrawColor(color);}
};
template<class Display>
inline void drawTo(Display& out, DisplayLayout::Geometry geometry, Mood mood,int dx,int dy,int openness,uint32_t now,bool talking,uint8_t upperMask,bool mouthVisible=true){
 Canvas<Display> d{out,geometry};
 for(int i=0;i<2;i++){
  int x=28+i*48+dx, y=25+dy;
  if(mood==Mood::Wink && i==1){d.drawRBox(x,y+12,24,3,1);continue;}
  if(mood==Mood::Sleep){d.drawLine(x,y+12,x+12,y+16);d.drawLine(x+12,y+16,x+23,y+12);continue;}
  int h=24*openness/100; if(h<2)h=2;
  if(h<20){d.drawRBox(x,y+(24-h)/2,24,h,h>6?3:0);continue;}
  switch(mood){
   case Mood::Happy: d.drawCircle(x+12,y+15,11,upperMask);d.drawCircle(x+12,y+15,10,upperMask);break;
   case Mood::Angry: d.drawBox(x,y+8,24,16); if(i==0)d.drawTriangle(x,y,x,y+8,x+23,y+8);else d.drawTriangle(x+23,y,x,y+8,x+23,y+8);break;
   case Mood::Sad: d.drawRBox(x,y+7,24,17,5);break;
   case Mood::Surprised: d.drawDisc(x+12,y+12,12);break;
   case Mood::Confused: d.drawRBox(x,y+(i?6:0),24,i?15:23,4);break;
   case Mood::Excited: d.drawDisc(x+12,y+12,12);d.setDrawColor(0);d.drawDisc(x+8,y+8,4);d.setDrawColor(1);break;
   case Mood::Bored: d.drawRBox(x,y+9,24,12,3);break;
   case Mood::Skeptical: d.drawRBox(x,y+(i?8:2),24,i?12:20,3);d.drawLine(x,y-1,x+23,y+(i?2:-3));break;
   case Mood::Scared: d.drawCircle(x+12,y+12,11);d.drawDisc(x+12,y+12,4);break;
   default: d.drawRBox(x,y,24,24,6);break;
  }
 }
 if(!mouthVisible)return;
 // Mouth and eyes share the same face translation.
 int mx=64+dx, my=54+dy;
 int wave=(std::abs)(int((now/90)%8)-4);
 if(mood==Mood::Sleep){
  int breath=1+(std::abs)(int((now/250)%8)-4)/2;
  d.drawEllipse(64,my,4,breath);return;
 }
 if(talking){
  int h=1+wave;
  // A closed mouth is a line; open mouth uses a valid radius.
  if(h==1) d.drawHLine(mx-6,my,13);
  else d.drawRBox(mx-6,my-h,13,2*h+1,2);
  return;
 }
 int pulse=(std::abs)(int((now/300)%8)-4)/2;
 switch(mood){
 case Mood::Surprised:case Mood::Scared:d.drawEllipse(mx,my,4,3+pulse);break;
 case Mood::Angry:case Mood::Sad:d.drawLine(mx-10,my+2,mx,my-3-pulse);d.drawLine(mx,my-3-pulse,mx+10,my+2);break;
 case Mood::Happy:case Mood::Excited:d.drawLine(mx-12,my-4,mx-6,my+2+pulse);d.drawLine(mx-6,my+2+pulse,mx+6,my+2+pulse);d.drawLine(mx+6,my+2+pulse,mx+12,my-4);break;
 case Mood::Confused:case Mood::Skeptical:d.drawLine(mx-7,my+1,mx+7,my-2+pulse);break;
 case Mood::Bored:d.drawLine(mx-7,my,mx+7,my);break;
 default:d.drawLine(mx-10,my-3,mx-5,my+pulse);d.drawLine(mx-5,my+pulse,mx+5,my+pulse);d.drawLine(mx+5,my+pulse,mx+10,my-3);break;
 }
}
}

// ── Contextual actions ──
// Local presentation only. Existing wire phrase IDs have unchanged meanings.
namespace Action {
enum class Kind : uint8_t { None, Wave, Coffee, Water, Stretch, Dance, Music, Think, Celebrate, Rest, Encourage, NewYear, Christmas, Count };
constexpr Kind forPhrase(uint16_t id){
 // Only the affirmative answer can inherit the invitation's action.
 // Neutral/negative answers retain the original talking face.
 if(Protocol::isAnswer(id)){
  if((id-Protocol::answerBase)%Protocol::answersPerQuestion!=0)return Kind::None;
  id=Protocol::questionFor(id);
 }
 if((id>=281&&id<=320)||id==1||id==130)return Kind::Wave;
 if(id==51||id==81||id==329||id==337)return Kind::Coffee;
 if(id==57||id==112||(id>=356&&id<=360))return Kind::Water;
 if(id==60||id==111||(id>=361&&id<=365))return Kind::Stretch;
 if(id==125)return Kind::Dance;
 if(id==79||id==95)return Kind::Music;
 if(id==4||id==23||id==27||id==33||id==64||id==74||id==110||id==128||id==333)return Kind::Think;
 if(id==44||id==115)return Kind::Celebrate;
 if(id==53||id==59||id==62||id==76||id==84||id==91||id==118||id==126||id==345||(id>=351&&id<=355))return Kind::Rest;
 if(id==18||id==20||id==67||id==127||(id>=366&&id<=370))return Kind::Encourage;
 return Kind::None;
}
constexpr uint16_t previewIds[]={281,51,57,60,125,79,4,115,126,366};
constexpr unsigned previewCount=sizeof(previewIds)/sizeof(previewIds[0]);
constexpr const char* label(Kind k){
 switch(k){
 case Kind::Wave:return "wave"; case Kind::Coffee:return "coffee"; case Kind::Water:return "water";
 case Kind::Stretch:return "stretch"; case Kind::Dance:return "dance";case Kind::Music:return "music";
 case Kind::Think:return "think";case Kind::Celebrate:return "celebrate";case Kind::Rest:return "rest";
 case Kind::Encourage:return "encourage";case Kind::NewYear:return "new year";case Kind::Christmas:return "christmas";default:return "none";
 }
}
// Invitations are semantic, not presentation. A question by itself never
// initiates the activity on either participant. Only an affirmative answer
// to a genuine invitation may generate a dialogue activity.
constexpr Kind invitation(uint16_t q){
 switch(q){
 case 81:return Kind::Coffee;
 case 84:case 118:case 126:return Kind::Rest;
 case 95:return Kind::Music;
 case 111:return Kind::Stretch;
 case 112:return Kind::Water;
 case 115:return Kind::Celebrate;
 case 125:return Kind::Dance;
 default:return Kind::None;
 }
}
constexpr Kind accepted(uint16_t answer){
 return Protocol::isAnswer(answer)&&
  (answer-Protocol::answerBase)%Protocol::answersPerQuestion==0
  ? invitation(Protocol::questionFor(answer)):Kind::None;
}
constexpr Kind socialGesture(uint16_t phrase){
 return phrase>=281&&phrase<=320?Kind::Wave:Kind::None;
}
// Pure response policy. The personality hash and phrase ID mapping are unchanged.
struct ResponseWeights {int positive,neutral,negative;};
constexpr ResponseWeights responseWeights(uint16_t q,Mood mood,int energy,int happiness,int laziness,int sarcasm,int calmness,int affinity,bool recentPos,bool recentNeutral,bool recentNeg){
 int positive=150+happiness+energy/2,neutral=20+calmness/3,negative=8+sarcasm/5+laziness/6;
 if(mood==Mood::Happy||mood==Mood::Excited)positive+=30;
 if(mood==Mood::Angry||mood==Mood::Sad||mood==Mood::Bored||mood==Mood::Skeptical)negative+=15;
 if(invitation(q)!=Kind::None)positive+=50;
 int bounded=affinity<-40?-40:affinity>40?40:affinity;
 positive+=bounded/2;
 if(bounded<0)negative+=(-bounded)/5;
 if(recentPos)positive=positive*85/100;
 if(recentNeutral)neutral=neutral*85/100;
 if(recentNeg)negative=negative*85/100;
 return {positive,neutral,negative};
}
constexpr uint32_t duration(Kind kind){
 switch(kind){
 case Kind::Wave:return 2600;
 case Kind::Coffee:return 6000;
 case Kind::Water:return 4500;
 case Kind::Stretch:return 5000;
 case Kind::Dance:return 7000;
 case Kind::Music:return 6000;
 case Kind::Think:return 4000;
 case Kind::Celebrate:return 4500;
 case Kind::Rest:return 8000;
 case Kind::Encourage:return 3500;
 case Kind::NewYear:return 9000;
 case Kind::Christmas:return 9000;
 default:return 0;
 }
}
enum class Origin : uint8_t { Autonomous, Local, Reminder, Greeting, Dialogue, Preview, Group, Remote, Collective };
constexpr const char* label(Origin origin){
 switch(origin){
 case Origin::Autonomous:return "autonomous";case Origin::Local:return "local";
 case Origin::Reminder:return "reminder";case Origin::Greeting:return "greeting";
 case Origin::Dialogue:return "dialogue";case Origin::Preview:return "preview";case Origin::Group:return "group";case Origin::Remote:return "remote";case Origin::Collective:return "collective";
 default:return "?";
 }
}
struct Intent {
 Kind kind=Kind::None;
 Origin origin=Origin::Autonomous;
 uint32_t transaction=0;
 uint8_t peer[6]{};
 uint8_t participants=0;
};
struct Frame {Kind kind=Kind::None;uint32_t elapsed=0;bool started=false;};
enum class Phase : uint8_t { Idle, Queued, Preparing, Performing, Recovering };
constexpr uint32_t prepareMs=600,recoverMs=600,queueTtlMs=90000;
constexpr uint32_t lifetime(Kind kind){return prepareMs+duration(kind)+recoverMs;}
// Single nonblocking actor. The clock/lifetime are independent of OLED frames,
// title visibility and the phrase lifetime. One queued request is permitted;
// an agreed dialogue takes priority over a not-yet-started local request.
class Engine {
 Intent pending_{},active_{};
 uint32_t requestedAt_=0,startedAt_=0;
public:
 struct Events {Intent started{},finished{},expired{};};
 bool queued() const{return pending_.kind!=Kind::None;}
 bool running() const{return active_.kind!=Kind::None;}
 bool occupied() const{return queued()||running();}
 const Intent& pending() const{return pending_;}
 const Intent& current() const{return active_;}
 // Telephone collective has priority over queued and running local actors.
 // Keep a collective actor itself intact across subsequent loop ticks.
 Events preemptForCollective(){
  Events e{};
  if(running()&&active_.origin!=Origin::Collective){e.finished=active_;active_={};}
  if(queued()&&pending_.origin!=Origin::Collective){e.expired=pending_;pending_={};}
  return e;
 }
 bool submit(Intent intent,uint32_t now){
  if(!duration(intent.kind))return false;
  if(queued() && !((intent.origin==Origin::Dialogue||intent.origin==Origin::Group)&&pending_.origin!=Origin::Dialogue&&pending_.origin!=Origin::Group))return false;
  pending_=intent;requestedAt_=now;return true;
 }
 Phase phase(uint32_t now) const {
  if(running()){
   uint32_t age=now-startedAt_;
   if(age<prepareMs)return Phase::Preparing;
   if(age<prepareMs+duration(active_.kind))return Phase::Performing;
   if(age<lifetime(active_.kind))return Phase::Recovering;
  }
  return queued()?Phase::Queued:Phase::Idle;
 }
 // Update before arbitration (allowStart=false), then after requests.
 Events update(uint32_t now,bool allowStart){
  Events events{};
  if(running()&&now-startedAt_>=lifetime(active_.kind)){
   events.finished=active_;active_={};
  }
  if(queued()&&now-requestedAt_>=queueTtlMs){
   events.expired=pending_;pending_={};
  }
  if(!running()&&queued()&&allowStart){
   active_=pending_;pending_={};startedAt_=now;events.started=active_;
  }
  return events;
 }
 bool compact(uint32_t now) const{
  const auto value=phase(now);
  return value==Phase::Preparing||value==Phase::Performing;
 }
 Frame frame(uint32_t now) const {
  if(phase(now)!=Phase::Performing)return {};
  return {active_.kind,now-startedAt_-prepareMs,false};
 }
};

inline int triangle(uint32_t now,uint32_t step,int peak){
 const int p=int((now/step)%uint32_t(2*peak));
 return p<=peak?p:2*peak-p;
}
template<class D> inline void sparkle(D& d,int x,int y,int radius){
 d.drawLine(x-radius,y,x+radius,y);d.drawLine(x,y-radius,x,y+radius);
}
template<class D> inline void note(D& d,int x,int y){
 d.drawDisc(x,y+9,2);d.drawLine(x+2,y+9,x+2,y);d.drawLine(x+2,y,x+7,y+3);d.drawLine(x+7,y+3,x+7,y+6);
}
template<class D> inline void zed(D& d,int x,int y,int size){
 d.drawLine(x,y,x+size,y);d.drawLine(x+size,y,x,y+size);d.drawLine(x,y+size,x+size,y+size);
}
template<class D> inline void cup(D& d,int y,uint32_t age){
 // Between the eyes, intentionally replacing the mouth while sipping.
 const int left=56,right=70, bottom=y+8;
 d.drawLine(left,y,right,y);
 d.drawLine(left,y,left+2,bottom);d.drawLine(right,y,right-2,bottom);
 d.drawLine(left+2,bottom,right-2,bottom);
 d.drawLine(right,y+1,right+4,y+1);d.drawLine(right+4,y+1,right+4,y+5);d.drawLine(right+4,y+5,right-1,y+5);
 int steam=int((age/150)%3);
 d.drawLine(60,y-2-steam,59,y-5-steam);d.drawLine(65,y-3-steam,66,y-6-steam);
 d.drawHLine(54,bottom+1,20);
}
template<class D>
inline void drawTo(D& out,Frame frame,uint8_t upperMask){
 using namespace Face;
 if(frame.kind==Kind::None||frame.kind==Kind::Count)return;
 const uint32_t t=frame.elapsed;
 const int slow=triangle(t,130,4), quick=triangle(t,90,4);
 int dx=0,dy=-5,openness=100;
 Mood mood=Mood::Normal;
 bool talk=true, mouth=true;
 switch(frame.kind){
 case Kind::Wave:mood=Mood::Happy;break;
 case Kind::Coffee:case Kind::Water:mood=Mood::Normal;openness=100-slow*13;mouth=false;break;
 case Kind::Stretch:mood=Mood::Normal;dx=0;dy=-5-slow%2;openness=100-slow*12;talk=false;break;
 case Kind::Dance:mood=Mood::Excited;dx=quick*2-4;dy=-7+slow%3;talk=false;break;
 case Kind::Music:mood=Mood::Sleep;dx=0;talk=false;break;
 case Kind::Think:mood=Mood::Skeptical;dx=-2;talk=false;break;
 case Kind::Celebrate:mood=Mood::Excited;dy=-6+quick%3;break;
 case Kind::Rest:mood=Mood::Sleep;talk=false;break;
 case Kind::Encourage:mood=Mood::Happy;dy=-6+slow%3;break;
 case Kind::NewYear:mood=Mood::Excited;dy=-6+quick%3;break;
 case Kind::Christmas:mood=Mood::Happy;talk=false;break;
 default:return;
 }
 // Actions run only in the compact title-visible area. The left and upper
 // right margins are reserved for props; never draw into the footer or peer icon.
 Face::drawTo(out,DisplayLayout::Geometry{0},mood,dx,dy,openness,t,talk,upperMask,mouth);
 Canvas<D> d{out,DisplayLayout::Geometry{0}};
 switch(frame.kind){
 case Kind::Wave: {
  const int lean=quick-2;
  d.drawRBox(9,38,7,10,2);
  d.drawLine(9,40,5,35+lean);d.drawLine(9,39,9+lean,31);
  d.drawLine(11,38,13+lean,29);d.drawLine(14,38,17+lean,32);
  d.drawLine(16,40,20,37+lean);
  d.drawLine(5,29,8,26);d.drawLine(4,26,6,24);
  break;
 }
 case Kind::Coffee:cup(d,45-slow,t);break;
 case Kind::Water:{
  // Tall transparent glass, moving liquid level and single round droplet.
  int y=38-slow;
  d.drawLine(56,y,70,y);d.drawLine(56,y,59,y+15);d.drawLine(70,y,67,y+15);d.drawHLine(59,y+15,9);
  d.drawHLine(58,y+6+slow/2,11);d.drawHLine(59,y+9+slow/2,9);
  int drop=20+quick;d.drawLine(12,drop,9,drop+5);d.drawLine(12,drop,15,drop+5);d.drawDisc(12,drop+6,3);
  break;
 }
 case Kind::Stretch:{
  // Both arms raise dumbbells together and lower slowly. Horizontal bars,
  // round hands, block weights; no triangular "mountains" or dance steps.
  const int y=23+slow*3;
  d.drawLine(24,40,18,y+6);d.drawLine(18,y+6,14,y+2);
  d.drawLine(103,40,109,y+6);d.drawLine(109,y+6,113,y+2);
  d.drawHLine(5,y+2,18);d.drawHLine(105,y+2,18);
  d.drawBox(5,y-2,4,9);d.drawBox(19,y-2,4,9);
  d.drawBox(105,y-2,4,9);d.drawBox(119,y-2,4,9);
  d.drawDisc(14,y+2,2);d.drawDisc(113,y+2,2);
  // Synchronized up/down motion marks stay outside the relationship region.
  d.drawHLine(8,45,5);d.drawHLine(115,43,5);
  break;
 }
 case Kind::Dance:{
  // Bent moving arms and floor steps, no music-note silhouettes.
  const bool left=(t/240)%2==0;
  const int ly=left?21:32,ry=left?32:21;
  d.drawLine(22,37,13,ly+6);d.drawLine(13,ly+6,6,ly);
  d.drawDisc(6,ly,2);
  d.drawLine(105,37,114,ry+6);d.drawLine(114,ry+6,121,ry);d.drawDisc(121,ry,2);
  int step=left?2:0;
  d.drawRBox(12+step,48,11,4,2);d.drawRBox(100-step,48,11,4,2);
  d.drawHLine(4,42,6);d.drawHLine(118,41,6);
  break;
 }
 case Kind::Music:{
  // Headphone earcups and audio equalizer, calm face rather than dancing.
  d.drawLine(19,34,19,26);d.drawLine(19,26,26,19);d.drawHLine(26,19,76);d.drawLine(101,19,108,26);d.drawLine(108,26,108,34);
  d.drawRBox(15,33,9,13,3);d.drawRBox(104,33,9,13,3);
  for(int i=0;i<4;++i){int h=3+((t/95+i*3)%7);d.drawBox(4+i*3,53-h,2,h);}
  note(d,116,23+slow);
  break;
 }
 case Kind::Think:
  d.drawCircle(10,24,4);d.drawCircle(17,33,2);d.drawDisc(19,40,1);
  for(int i=0;i<=slow%3;++i)d.drawDisc(7+i*3,46,1);
  break;
 case Kind::Celebrate:
  sparkle(d,10,22+quick,3);sparkle(d,17,40-quick,2);sparkle(d,117,29-quick,3);
  d.drawDisc(5,45-quick,1);break;
 case Kind::NewYear:{
  // Snowman + expanding fireworks; no fir tree.
  d.drawCircle(12,43,7);d.drawCircle(12,30,5);d.drawBox(8,22,9,3);d.drawHLine(6,25,13);
  d.drawDisc(10,29,1);d.drawDisc(14,29,1);d.drawLine(13,31,17,32);
  d.drawDisc(12,40,1);d.drawDisc(12,45,1);
  d.drawLine(5,40,2,35);d.drawLine(19,40,22,35);
  const int r=2+quick; sparkle(d,116,27,r);
  d.drawLine(116-r,27-r,116+r,27+r);d.drawLine(116+r,27-r,116-r,27+r);
  d.drawDisc(109,38+slow,1);d.drawDisc(121,38-slow,1);
  break;
 }
 case Kind::Christmas:{
  // Fir tree, blinking ornaments and falling snow in the side margins.
  sparkle(d,12,22,2);
  for(int i=0;i<3;++i){int y=25+i*6,w=3+i*2;d.drawLine(12,y,12-w,y+9);d.drawLine(12,y,12+w,y+9);d.drawLine(12-w,y+9,12+w,y+9);}
  d.drawLine(12,46,12,49);
  d.drawDisc(10+(slow%2)*4,36,1);d.drawDisc(7+quick,43,1);
  // Wrapped present with ribbon and bow.
  d.drawBox(108,31,15,12);d.setDrawColor(0);d.drawBox(114,31,3,12);d.drawHLine(108,36,15);d.setDrawColor(1);
  d.drawCircle(112,28,3);d.drawCircle(119,28,3);
  sparkle(d,117,20+slow,1);
  break;
 }
 case Kind::Rest:zed(d,7,24-slow,5);zed(d,15,35-slow,4);break;
 case Kind::Encourage:
  d.drawLine(6,39,12,31-slow);d.drawLine(12,31-slow,18,39);
  d.drawLine(12,31-slow,12,49-slow);sparkle(d,117,30,2);
  break;
 default:break;
 }
}
}

// ── Optional group session, independent of legacy dialogue transactions ──
namespace Group {
enum class State : uint8_t { Idle, Preparing, Following, Arming, LeadCountdown, FollowCountdown };
constexpr uint32_t slotMs=6500, directOfferMs=5000, meshSlotMs=12000, guardMs=3000, intervalMs=350, followQuietMs=20000, meshFollowQuietMs=120000;
struct Result {bool send=false;GroupSeqWire::Frame frame{};Action::Intent launch{};bool abandoned=false;};
class Session {
 using Wire=GroupSeqWire::Frame;
 struct Candidate {uint8_t mac[6]{};bool ready=false,armed=false;uint16_t slot=directOfferMs;};
 Candidate peers_[48]{};
 uint8_t own_[6]{},leader_[6]{},q_=0,n_=0,cursor_=0,ready_=0,armed_=0,participants_=0;
 uint32_t id_=0,slotUntil_=0,nextTx_=0,startAt_=0,lastProgress_=0;
 State state_=State::Idle;
 bool replyEnabled_=false,remote_=false;
 uint32_t replyUntil_=0;
 Wire rejection_{};uint32_t rejectionUntil_=0,rejectionTx_=0;
 struct Recent{uint8_t leader[6]{};uint32_t id=0;} recent_[16]{};
 uint8_t pos_=0;
 static bool due(uint32_t now,uint32_t when){return int32_t(now-when)>=0;}
 bool seen(const Wire& f) const{for(const auto& x:recent_)if(x.id==f.session&&GroupSeqWire::equal(x.leader,f.sender))return true;return false;}
 void remember(uint32_t id,const uint8_t* lead){auto& r=recent_[pos_++%16];r.id=id;std::memcpy(r.leader,lead,6);}
 bool leaderMode() const{return state_==State::Preparing||state_==State::Arming||state_==State::LeadCountdown;}
 void clear(){if(id_)remember(id_,leader_);state_=State::Idle;id_=0;q_=n_=cursor_=ready_=armed_=participants_=0;replyEnabled_=false;remote_=false;}
 void beginSlot(uint32_t now){slotUntil_=now+(cursor_<n_?peers_[cursor_].slot:slotMs);nextTx_=now;}
 void advance(uint32_t now){++cursor_;if(state_==State::Arming)while(cursor_<n_&&!peers_[cursor_].ready)++cursor_;beginSlot(now);}
 Wire frame(uint8_t type,const uint8_t* target) const{Wire f{};std::memcpy(f.sender,own_,6);std::memcpy(f.target,target,6);f.type=type;f.question=q_;f.session=id_;return f;}
 void follow(const Wire& f,uint32_t now,bool relayed){
  remote_=relayed;
  state_=State::Following;id_=f.session;q_=f.question;std::memcpy(leader_,f.sender,6);
  participants_=0;lastProgress_=now;replyEnabled_=true;replyUntil_=now+(remote_?meshSlotMs:slotMs);nextTx_=now;
 }
public:
 void begin(const uint8_t* mac){std::memcpy(own_,mac,6);}
 bool busy() const{return state_!=State::Idle;}
 // Remember the aborted session so a delayed Prepare/Arm cannot revive it.
 void cancel(){clear();rejection_={};}
 void ignore(const Wire& f){if(f.type==GroupSeqWire::Prepare&&GroupSeqWire::equal(f.target,own_)&&!seen(f))remember(f.session,f.sender);}
 State state() const{return state_;}
 uint8_t question() const{return q_;}
 uint8_t participants() const{return state_==State::Preparing?uint8_t(ready_+1):participants_;}
 uint8_t confirmed() const{return armed_;}
 uint32_t sessionId() const{return id_;}
 bool startOffer(uint8_t question,uint32_t id,uint32_t now,const uint8_t (*peers)[6],unsigned count,const uint8_t* links=nullptr){
  if(busy()||!GroupWire::invitation(question)||!id||!peers||!count)return false;
  n_=ready_=armed_=cursor_=0;
  for(unsigned i=0;i<count&&n_<48;++i){
   if(GroupSeqWire::equal(peers[i],own_))continue;
   bool duplicate=false;for(unsigned j=0;j<n_;++j)if(GroupSeqWire::equal(peers_[j].mac,peers[i]))duplicate=true;
   if(!duplicate){peers_[n_]={};peers_[n_].slot=links&&links[i]>1?meshSlotMs:directOfferMs;std::memcpy(peers_[n_++].mac,peers[i],6);}
  }
  if(!n_)return false;
  id_=id;q_=question;std::memcpy(leader_,own_,6);state_=State::Preparing;beginSlot(now);
  return true;
 }
 bool consider(const Wire& f,bool available) const{
  return available&&GroupSeqWire::valid(f)&&f.type==GroupSeqWire::Prepare&&GroupSeqWire::equal(f.target,own_)&&!seen(f)&&
   (state_==State::Idle||(state_==State::Preparing&&std::memcmp(f.sender,own_,6)<0));
 }
 // receivedAt is the local BLE callback tick, not the delayed main-loop tick.
 void receive(const Wire& f,uint32_t receivedAt,uint32_t now,bool available,bool approve,bool relayed=false){
  using namespace GroupSeqWire;
  if(!valid(f)||equal(f.sender,own_)||int32_t(now-receivedAt)>1500)return;
  bool toUs=equal(f.target,own_);
  bool sameLeader=busy()&&!leaderMode()&&f.session==id_&&f.question==q_&&equal(f.sender,leader_);
  if(sameLeader){
   remote_=remote_||relayed;lastProgress_=now;
   // When the leader moves to a different recipient, do not keep transmitting a stale reply.
   if(!toUs){replyEnabled_=false;return;}
   if(f.type==Prepare&&state_==State::Following){
    replyEnabled_=true;replyUntil_=now+(remote_?meshSlotMs:slotMs);return;
   }
   if(f.type==Arm&&(state_==State::Following||state_==State::FollowCountdown)){
    uint32_t estimate=receivedAt+uint32_t(f.remaining)*10;
    if(due(now,estimate))return; // stale frame cannot start an expired event
    const bool firstArm=state_==State::Following;
    if(firstArm||int32_t(estimate-startAt_)<0)startAt_=estimate;
    state_=State::FollowCountdown;participants_=f.participants;
    replyEnabled_=true;replyUntil_=now+(remote_?meshSlotMs:slotMs);if(firstArm)nextTx_=now;return;
   }
   return;
  }
  if(!toUs)return;
  if(f.type==Prepare){
   if(seen(f)){
    // A repeated declined Prepare may re-request the same rejection, not reroll consent.
    if(rejection_.session==f.session&&equal(rejection_.target,f.sender)){rejectionUntil_=now+(relayed?meshSlotMs:slotMs);}
    return;
   }
   const bool canJoin=consider(f,available);
   // A busy device need not silently cost the leader a full slot. Send a
   // bounded Decline at the next radio-free opportunity, without reserving
   // the actor or disturbing a different active group. Phone events use
   // their independent high-priority path and never consult this policy.
   if(!canJoin&&(available||busy()))return;
   if(!canJoin||!approve){
    remember(f.session,f.sender);rejection_={};std::memcpy(rejection_.sender,own_,6);std::memcpy(rejection_.target,f.sender,6);
    rejection_.session=f.session;rejection_.question=f.question;rejection_.type=Decline;
    rejectionUntil_=now+(relayed?meshSlotMs:slotMs);rejectionTx_=now;return;
   }
   if(busy())clear();
   follow(f,now,relayed);return;
  }
  if(!leaderMode()||f.session!=id_||f.question!=q_||cursor_>=n_||!equal(f.sender,peers_[cursor_].mac))return;
  if(state_==State::Preparing&&(f.type==Ready||f.type==Decline)){
   if(f.type==Ready){peers_[cursor_].ready=true;++ready_;}
   advance(now);
  }else if(state_==State::Arming&&f.type==Armed){
   peers_[cursor_].armed=true;++armed_;advance(now);
  }
 }
 Result update(uint32_t now,bool radioAvailable){
  using namespace GroupSeqWire;
  Result r{};
  if((state_==State::Preparing||state_==State::Arming)&&cursor_<n_&&due(now,slotUntil_))advance(now);
  if(state_==State::Preparing&&cursor_>=n_){
   if(!ready_){clear();r.abandoned=true;return r;}
   state_=State::Arming;participants_=ready_+1;cursor_=0;
   while(cursor_<n_&&!peers_[cursor_].ready)++cursor_;
   uint32_t budget=guardMs;for(unsigned i=0;i<n_;++i)if(peers_[i].ready)budget+=peers_[i].slot;startAt_=now+budget;beginSlot(now);
  }
  if(state_==State::Arming&&cursor_>=n_)state_=State::LeadCountdown;
  if(state_==State::Following&&now-lastProgress_>=(remote_?meshFollowQuietMs:followQuietMs)){clear();r.abandoned=true;return r;}
  if((state_==State::Arming||state_==State::LeadCountdown||state_==State::FollowCountdown)&&due(now,startAt_)){
   r.launch.kind=Action::invitation(q_);r.launch.origin=Action::Origin::Group;
   r.launch.transaction=id_;r.launch.participants=participants_;std::memcpy(r.launch.peer,leader_,6);
   clear();return r;
  }
  if(!radioAvailable)return r;
  if(state_==State::Idle&&rejection_.session&&!due(now,rejectionUntil_)&&due(now,rejectionTx_)){
   r.send=true;r.frame=rejection_;rejectionTx_=now+intervalMs;return r;
  }
  if(!busy()||!due(now,nextTx_))return r;
  if(state_==State::Preparing&&cursor_<n_)r.frame=frame(Prepare,peers_[cursor_].mac);
  else if(state_==State::Arming&&cursor_<n_){
   r.frame=frame(Arm,peers_[cursor_].mac);r.frame.participants=participants_;
   r.frame.remaining=uint16_t((startAt_-now+9)/10);
  }else if((state_==State::Following||state_==State::FollowCountdown)&&replyEnabled_&&!due(now,replyUntil_)){
   r.frame=frame(state_==State::Following?Ready:Armed,leader_);
  }else return r;
  r.send=true;nextTx_=now+intervalMs;return r;
 }
};
}
