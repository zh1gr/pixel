// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once
#include "config.h"
#include "display.h"
#include "catalog.h"

#include <Arduino.h>
#include <stdio.h>

// ── animation ──
inline bool due(uint32_t now,uint32_t deadline){return (int32_t)(now-deadline)>=0;}
struct Animation {
 int x=0,y=0,tx=0,ty=0,openness=100;
 uint32_t nextLook=0,nextBlink=0,blinkStart=0,lastMove=0; bool blinking=false;
 void begin(uint32_t now){x=y=tx=ty=0;openness=100;blinking=false;lastMove=now;nextLook=now+1000;nextBlink=now+2000;}
 void update(uint32_t now){
  using namespace Profile; const auto &p=personality;
  if(due(now,nextLook)){
   int range=scale(2,10,p.curiosity);tx=random(-range,range+1);ty=random(-3,4);
   long interval=scale(5000,700,p.curiosity);nextLook=now+random(interval,interval*2+1);
  }
  long moveInterval=scale(20,120,p.calmness);moveInterval=moveInterval*scale(150,60,p.energy)/100;
  if(now-lastMove>=uint32_t(moveInterval)){lastMove=now;int step=p.energy>80 && p.calmness<40?2:1;for(int i=0;i<step;i++){x+=(tx>x)-(tx<x);y+=(ty>y)-(ty<y);}}
  if(!blinking && due(now,nextBlink)){blinking=true;blinkStart=now;}
  if(blinking){uint32_t t=now-blinkStart;if(t>=240){blinking=false;openness=100;nextBlink=now+random(2000,6001);}else if(t<100)openness=100-t;else if(t<140)openness=0;else openness=t-140;}
 }
};

// ── dialogue ──
namespace Dialogue {
struct History {
 uint16_t ids[10]{}; uint8_t pos=0;
 bool has(uint16_t id) const {for(auto v:ids)if(v==id)return true;return false;}
 void add(uint16_t id){ids[pos]=id;pos=(pos+1)%10;}
 uint16_t pick(uint16_t base,uint16_t count){uint16_t start=random(count);for(uint16_t i=0;i<count;i++){uint16_t id=base+(start+i)%count;if(!has(id)){add(id);return id;}}uint16_t id=base+start;add(id);return id;}
};
inline Action::ResponseWeights answerWeights(uint16_t q,Mood mood,const Personality& p,int affinity,const History& history){
 const uint16_t base=Protocol::answerFor(q);
 return Action::responseWeights(q,mood,p.energy,p.happiness,p.laziness,p.sarcasm,p.calmness,affinity,
  history.has(base),history.has(base+1),history.has(base+2));
}
inline uint16_t answer(uint16_t q,Mood mood,History& history,int affinity=0){
 if(!Catalog::isQuestion(q))return 0;
 auto w=answerWeights(q,mood,Profile::personality,affinity,history);
 uint16_t base=Protocol::answerFor(q);
 int r=random(w.positive+w.neutral+w.negative);
 unsigned tone=r<w.positive?0:r<w.positive+w.neutral?1:2;
 history.add(base+tone);
 Serial.printf("[CHOICE] q=%u positive=%d neutral=%d negative=%d affinity=%d answer=%u\n",(unsigned)q,w.positive,w.neutral,w.negative,affinity,(unsigned)(base+tone));
 return base+tone;
}
}

// ── behavior ──
struct Behavior {
 Dialogue::History history;
 Mood mood=Mood::Normal; const char* phrase=nullptr;
 uint16_t phraseId=0; uint32_t phraseToken=0; unsigned previewIndex=0;
 uint32_t nextMood=0,nextPhrase=0,nextSleep=0,wakeAt=0,phraseEnd=0;
 uint32_t moodInterval(){using namespace Profile;long base=scale(15000,3500,personality.energy)+scale(0,10000,personality.calmness);return random(base,base*2+1);}
 void begin(uint32_t now){using namespace Profile;nextMood=now+moodInterval();nextPhrase=now+random(20000,40001);if(actionPreview)nextPhrase=now+1000;long base=scale(240000,25000,personality.laziness);nextSleep=now+random(base,base*2+1);}
 void preemptForCollective(uint32_t now){
  if(phrase){phrase=nullptr;phraseId=0;nextPhrase=now+20000;}
  if(mood==Mood::Sleep){mood=baselineMood();begin(now);}
 }
 Mood chooseMood(){using namespace Profile;if(settings.mood!=RemoteWire::ProfileWire::automaticMood)return static_cast<Mood>(settings.mood);const auto &p=personality;const Mood moods[]={Mood::Normal,Mood::Happy,Mood::Angry,Mood::Sad,Mood::Surprised,Mood::Confused,Mood::Wink,Mood::Excited,Mood::Bored,Mood::Skeptical,Mood::Scared};int weights[]={60+p.calmness,50+p.happiness,4+p.sarcasm/6,4+(100-p.happiness)/8,15+p.curiosity/2,8+p.curiosity/4,15+p.happiness/3,20+p.energy/2,5+p.laziness/5,5+p.sarcasm/5,3+(100-p.calmness)/10};int total=0;for(int w:weights)total+=w;long r=random(total);for(unsigned i=0;i<sizeof(moods)/sizeof(moods[0]);i++){if(r<weights[i])return moods[i];r-=weights[i];}return Mood::Normal;}
 Mood baselineMood() const{return Profile::settings.mood==RemoteWire::ProfileWire::automaticMood?Mood::Normal:static_cast<Mood>(Profile::settings.mood);}
 void profileChanged(uint32_t now){mood=baselineMood();begin(now);}
 void update(uint32_t now, bool appActive=false){using namespace Profile;
  if(mood==Mood::Sleep){if(due(now,wakeAt)){mood=baselineMood();begin(now);}return;}
  if(!actionPreview && !appActive && !phrase && due(now,nextSleep)){mood=Mood::Sleep;phrase=nullptr;long base=scale(3000,20000,personality.laziness);wakeAt=now+random(base,base*2+1);return;}
  if(due(now,nextMood)){mood=chooseMood();nextMood=now+moodInterval();}
  if(phrase && due(now,phraseEnd)){phrase=nullptr;phraseId=0;}
  if(!appActive && !phrase && due(now,nextPhrase)){uint16_t id=random(100)<personality.sarcasm/2?history.pick(321,30):random(100)<personality.curiosity?history.pick(51,30):history.pick(1,50);if(actionPreview)id=Action::previewIds[previewIndex++%Action::previewCount];phraseId=id;++phraseToken;phrase=Catalog::text(id);phraseEnd=now+Screen::readingTime(phrase,phraseDuration);nextPhrase=phraseEnd+random(20000,40001);if(actionPreview)nextPhrase=phraseEnd+1000;}
 }
};

// ── apps ──
struct PersonalApp {
    Dialogue::History history;
    bool active = false;
    uint32_t next = 0, end = 0, previous = 0;
    uint64_t elapsed = 0;
    const char* current = nullptr;
    uint16_t phraseId=0; uint32_t phraseToken=0;
    char uptime[48] = {};

    uint32_t interval() const {
        if (Profile::appMode == AppMode::Companion) return 0;
        if (Profile::intervalOverride) return Profile::intervalOverride;
        switch (Profile::appMode) {
            case AppMode::Focus: return 25UL * 60000;
            case AppMode::Hydration: return 60UL * 60000;
            case AppMode::Stretch: return 45UL * 60000;
            case AppMode::Motivation: return 5UL * 60000;
            case AppMode::Uptime: return 60UL * 1000;
            default: return 0;
        }
    }
    void begin(uint32_t now) {
        previous = now;
        next = now + interval();
    }
    void update(uint32_t now, bool phraseVisible) {
        elapsed += uint32_t(now - previous);
        previous = now;
        if (!interval()) return;
        if (active) {
            if (!due(now, end)) return;
            active = false;
            current = nullptr; phraseId=0;
            next = now + interval();
        }
        if (phraseVisible || !due(now, next)) return;
        switch (Profile::appMode) {
            case AppMode::Focus: phraseId=history.pick(351,5);current = Catalog::text(phraseId); break;
            case AppMode::Hydration: phraseId=history.pick(356,5);current = Catalog::text(phraseId); break;
            case AppMode::Stretch: phraseId=history.pick(361,5);current = Catalog::text(phraseId); break;
            case AppMode::Motivation: {
                phraseId=history.pick(366,5);current = Catalog::text(phraseId); break;
            }
            case AppMode::Uptime: {
                uint64_t minutes = elapsed / 60000;
                snprintf(uptime, sizeof(uptime), Profile::language==Language::Russian ? "ВКЛ %lluч %02lluм" : Profile::language==Language::Spanish ? "ACT %lluh %02llum" : Profile::language==Language::Kazakh ? "ІСКЕ %lluс %02lluм" : "UP %lluh %02llum", (unsigned long long)(minutes/60), (unsigned long long)(minutes%60));
                phraseId=0;current = uptime; break;
            }
            default: return;
        }
        active = true;++phraseToken;
        end = now + Screen::readingTime(current,Profile::reminderDuration);
    }
    void preemptForCollective(uint32_t now) {
        if(active){active=false;current=nullptr;phraseId=0;next=now+15000;}
    }
    const char* message() const { return active ? current : nullptr; }
};

// ── Autonomous activity scheduler ──
struct ActivityScheduler {
 uint32_t next=0;
 Action::Kind last=Action::Kind::None;
 void begin(uint32_t now){next=now+random(12000,25001);}
 void defer(uint32_t now){const uint32_t later=now+8000;if(due(later,next))next=later;}
 Action::Kind pick(Mood mood){
  using namespace Profile;
  using K=Action::Kind;
  const auto& p=personality;
  const K kinds[]={K::Coffee,K::Water,K::Stretch,K::Dance,K::Music,K::Think,K::Celebrate,K::Rest,K::Encourage};
  int weights[]={40+p.energy/2,40,20+p.energy/2,10+p.energy/2+p.happiness/2,30+p.calmness/2,
                 20+p.curiosity,10+p.happiness/2,20+p.laziness,20+p.happiness/2};
  if(mood==Mood::Bored||mood==Mood::Sad)weights[7]+=40;
  if(mood==Mood::Happy||mood==Mood::Excited){weights[3]+=30;weights[6]+=30;}
  int total=0;for(unsigned i=0;i<9;++i){if(kinds[i]==last)weights[i]=0;total+=weights[i];}
  long r=random(total);
  for(unsigned i=0;i<9;++i){if(r<weights[i])return kinds[i];r-=weights[i];}
  return K::Think;
 }
 Action::Kind update(uint32_t now,bool idle,Mood mood){
  using namespace Profile;
  if(!contextualActions||!autonomousActions||actionPreview||coffeeDialogueTest||groupTestActive||!idle||mood==Mood::Sleep||!due(now,next))
   return Action::Kind::None;
  last=pick(mood);
  long base=scale(80000,35000,personality.energy);
  next=now+random(base,base*2+1);
  return last;
 }
};


// Phone presentation overrides only rendering. The real personality/mood and
// social relationship state remain untouched; it is automatically time bounded.
struct RemotePresentation {
 uint8_t type=0;uint32_t until=0;Mood mood=Mood::Normal;
 char text[RemoteWire::maxText+1]{};
 uint8_t bitmap[RemoteWire::AssetWire::bitmapSize]{};
 bool custom() const{return type==RemoteWire::AssetShow;}
 void showAssetBitmap(const uint8_t* bits,uint8_t seconds,uint32_t now){type=RemoteWire::AssetShow;memcpy(bitmap,bits,sizeof(bitmap));until=now+uint32_t(seconds)*1000;}
 void showAsset(const RemoteWire::AssetWire::Record& r,uint8_t seconds,uint32_t now){showAssetBitmap(r.bitmap,seconds,now);}
 bool active() const{return type!=0;}
 void clear(){type=0;text[0]=0;}
 void update(uint32_t now){if(active()&&due(now,until))clear();}
 bool apply(const RemoteWire::Command& c,uint32_t now){
  if(c.op==RemoteWire::Mood){type=c.op;mood=static_cast<Mood>(c.payload[0]);until=now+uint32_t(c.duration)*1000;return true;}
  if(c.op==RemoteWire::Text){
   type=c.op;memcpy(text,c.payload,c.length);text[c.length]=0;
   // Preserve scrolling and the full normal reading window.
   until=now+Screen::readingTime(text,c.duration?uint32_t(c.duration)*1000:10000,true);return true;
  }
  return false;
 }
 const char* message() const{return type==RemoteWire::Text?text:nullptr;}
 Mood displayMood(Mood original) const{return type==RemoteWire::Mood?mood:original;}
};
