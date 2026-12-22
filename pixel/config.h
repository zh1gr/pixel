// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once

#include <Arduino.h>
#include <esp_mac.h>
#include <sdkconfig.h>
#include <esp_wifi.h>
#include <esp32-hal-rgb-led.h>
#include <Preferences.h>
#include "protocol.h"

// Personal settings: see Profile::name, language, appMode below.
#ifndef PIXEL_FW_BUILD
#define PIXEL_FW_BUILD 0
#endif
#define PIXEL_STR_INNER(x) #x
#define PIXEL_STR(x) PIXEL_STR_INNER(x)
#define PIXEL_FW_VERSION "0.9.0." PIXEL_STR(PIXEL_FW_BUILD)
namespace Firmware { constexpr char version[]=PIXEL_FW_VERSION; constexpr uint8_t major=0,minor=9,patch=0,build=PIXEL_FW_BUILD; }
static_assert(PIXEL_FW_BUILD>=0&&PIXEL_FW_BUILD<=255,"Firmware build must fit byte");
// 0 = monochrome (C3 production); 1 = older yellow/blue OLED.
#ifndef PIXEL_PANEL_YELLOW_BLUE
#define PIXEL_PANEL_YELLOW_BLUE 0
#endif
// BLE v4 is the production transport. Leave enabled for interoperability.
#ifndef PIXEL_USE_BLE
#define PIXEL_USE_BLE 1
#endif

// ── profile ──
struct Personality { uint8_t energy,happiness,curiosity,laziness,sarcasm,calmness; };
enum class AppMode : uint8_t { Companion, Focus, Hydration, Stretch, Motivation, Uptime };
enum class Language : uint8_t { English, Russian, Spanish, Kazakh };
namespace Profile {
constexpr Language defaultLanguage = Language::English;
inline Language language=defaultLanguage;
constexpr AppMode appMode = AppMode::Focus;
constexpr bool contextualActions = true; // action engine master switch
constexpr bool autonomousActions = true; // independently of local phrases and dialogues
constexpr bool actionPreview = false; // true: cycle all 10 action examples; production: false
constexpr bool collectiveEvents = true; // opt-in mesh animation events, no text/RGB relay
// Keep this fleet key unchanged on all your PIXEL in future releases. Not a PIN.
constexpr uint8_t collectiveKey[16]={0x4c,0xa9,0x00,0x48,0xfc,0x44,0xde,0xc9,0x00,0xfa,0x48,0x6e,0x90,0x9e,0x74,0x7b};
constexpr bool remoteControl = true; // local authenticated BLE GATT control; false = old radio only
constexpr bool meshEnabled = true; // optional multi-hop BLE; direct v4 remains unchanged
constexpr bool meshPreferRemote = false; // test: choose an indirect neighbor when possible
constexpr bool groupActivities = true; // optional BLE group extension
constexpr bool groupPreview = false; // deterministic group coffee test; restore false
constexpr bool coffeeDialogueTest = false; // true: outgoing invitations are always coffee; answers remain natural
constexpr bool groupTestActive = PIXEL_USE_BLE&&groupActivities&&contextualActions&&groupPreview&&!coffeeDialogueTest&&!actionPreview;
constexpr uint32_t phraseDuration = 10000;
constexpr uint32_t reminderDuration = 15000;
constexpr uint32_t intervalOverride = 0; // milliseconds; 0 = default
constexpr char name[]=""; // UTF-8; empty = automatic MAC name
constexpr unsigned nameLength(const char* s){unsigned n=0;for(;*s;++s)if((static_cast<unsigned char>(*s)&0xC0)!=0x80)++n;return n;}
static_assert(nameLength(name)<=32&&sizeof(name)-1<=RemoteWire::ProfileWire::maxName,"Name exceeds 32 Unicode characters / 64 bytes");
constexpr Personality cheerful={70,95,65,15,5,50};
constexpr Personality lazy={15,60,20,95,20,80};
constexpr Personality serious={45,15,30,20,10,90};
constexpr Personality sarcastic={50,20,45,30,95,50};
constexpr Personality energetic={95,75,80,5,10,10};
constexpr Personality curious={65,65,95,15,10,40};
constexpr Personality thoughtful={20,50,35,40,15,95};
constexpr Personality chaotic={95,50,95,30,70,5};
inline Personality personality=cheerful;
inline uint32_t personalitySeed=0;
inline uint32_t nextTrait(uint32_t &state){
 state ^= state << 13; state ^= state >> 17; state ^= state << 5;
 return state;
}
inline uint32_t seedFor(const uint8_t* mac){
 uint32_t state=2166136261u;
 for(unsigned i=0;i<6;i++){state ^= mac[i];state *= 16777619u;}
 return state?state:1;
}
inline Personality traitsFor(const uint8_t* mac){
 uint32_t state=seedFor(mac);
 auto trait=[&state]()->uint8_t{return 10+nextTrait(state)%81;};
 return {trait(),trait(),trait(),trait(),trait(),trait()};
}
// Separate NVS namespace/key: no change to pixel-social/memory.
using Settings=RemoteWire::ProfileWire::Settings;
namespace Wire=RemoteWire::ProfileWire;
inline Settings settings{};
inline Personality automaticPersonality=cheerful;
inline Preferences profilePrefs;
inline bool profileReady=false;
inline void fillTraits(Settings& value,const Personality& p){
 value.traits[0]=p.energy;value.traits[1]=p.happiness;value.traits[2]=p.curiosity;
 value.traits[3]=p.laziness;value.traits[4]=p.sarcasm;value.traits[5]=p.calmness;
}
inline Settings defaults(){
 Settings value{};value.language=uint8_t(defaultLanguage);fillTraits(value,automaticPersonality);
 value.nameLength=sizeof(name)-1;memcpy(value.name,name,sizeof(name));
 if(!Wire::valid(value)){value.nameLength=0;value.name[0]=0;}
 return value;
}
inline void activate(Settings value){
 if(value.autoTraits)fillTraits(value,automaticPersonality);
 settings=value;language=static_cast<Language>(value.language);
 personality={value.traits[0],value.traits[1],value.traits[2],value.traits[3],value.traits[4],value.traits[5]};
}
inline bool save(Settings value){
 if(!Wire::valid(value)||!profileReady)return false;
 if(value.autoTraits)fillTraits(value,automaticPersonality);
 uint8_t bytes[Wire::maxSize]{},previous[Wire::maxSize]{};
 const size_t n=Wire::encode(value,bytes,sizeof(bytes));
 const size_t stored=profilePrefs.getBytesLength("settings");
 const size_t old=stored&&stored<=sizeof(previous)?profilePrefs.getBytes("settings",previous,stored):0;
 if(!n)return false;
 if(n!=old||memcmp(bytes,previous,n)){
  if(profilePrefs.putBytes("settings",bytes,n)!=n){Serial.println("[PROFILE] save failed");return false;}
 }
 activate(value);Serial.println("[PROFILE] applied");return true;
}
inline bool begin(){
 uint8_t mac[6]{};
 bool macOk=esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK;
 if(macOk){personalitySeed=seedFor(mac);automaticPersonality=traitsFor(mac);}
 activate(defaults());
 profileReady=profilePrefs.begin("pixel-profile",false);
 const char* state=profileReady?"defaults":"unavailable";
 if(profileReady){
  const size_t n=profilePrefs.getBytesLength("settings");
  uint8_t bytes[Wire::maxSize]{};Settings value{};
  if(n&&n<=sizeof(bytes)&&profilePrefs.getBytes("settings",bytes,n)==n&&Wire::decode(bytes,n,value)){activate(value);state="restored";}
  else if(n)state="invalid; defaults";
 }
 Serial.printf("[PROFILE] %s language=%u auto=%u mood=%u\n",state,settings.language,settings.autoTraits,settings.mood);
 Serial.printf("Personality seed: %08lX\n",(unsigned long)personalitySeed);
 Serial.printf("Energy=%u Happiness=%u Curiosity=%u Laziness=%u Sarcasm=%u Calmness=%u\n",personality.energy,personality.happiness,personality.curiosity,personality.laziness,personality.sarcasm,personality.calmness);
 return macOk;
}
constexpr const char* phrases[]={"Hello!","Coffee time?","You got this!","Take a break","All systems OK"};
constexpr const char* ironic[]={"Oh, again?","Works on my PC","Not my bug","Try turning it off","Definitely fine"};
constexpr unsigned phraseCount=sizeof(phrases)/sizeof(phrases[0]);
constexpr unsigned ironicCount=sizeof(ironic)/sizeof(ironic[0]);
constexpr long scale(long a,long b,uint8_t v){return a+(b-a)*v/100;}
}

// ── custom drawings: separate NVS, bounded local catalog ──
namespace Assets {
namespace Wire=RemoteWire::AssetWire;
inline Preferences prefs;
inline bool ready=false;
inline Wire::Record records[Wire::slots]{};
inline Wire::Upload upload;
inline void key(uint8_t slot,char* out){out[0]='a';out[1]='0'+slot;out[2]=0;}
inline uint8_t occupied(){
 uint8_t mask=0;for(unsigned i=0;i<Wire::slots;++i)if(records[i].used)mask|=1u<<i;return mask;
}
inline void begin(){
 upload.clear();ready=prefs.begin("pixel-assets",false);uint8_t b[Wire::recordSize]{};
 for(uint8_t i=0;i<Wire::slots;++i){
  records[i]={};if(!ready)continue;char k[3];key(i,k);const size_t n=prefs.getBytesLength(k);
  if(n&&n<=sizeof(b)&&prefs.getBytes(k,b,n)==n)Wire::decode(b,n,records[i]);
 }
 Serial.printf("[ASSET] storage=%s mask=%02X\n",ready?"ready":"unavailable",occupied());
}
inline bool save(uint8_t slot,const Wire::Record& r){
 if(!ready||slot>=Wire::slots)return false;
 uint8_t b[Wire::recordSize]{},before[Wire::recordSize]{};
 const size_t n=Wire::encode(r,b,sizeof(b)),old=Wire::encode(records[slot],before,sizeof(before));
 if(!n)return false;
 char k[3];key(slot,k);
 if(n!=old||memcmp(b,before,n)){
  if(prefs.putBytes(k,b,n)!=n){Serial.println("[ASSET] save failed");return false;}
 }
 records[slot]=r;return true;
}
inline bool erase(uint8_t slot){
 if(!ready||slot>=Wire::slots)return false;
 char k[3];key(slot,k);
 if(prefs.getBytesLength(k)&&!prefs.remove(k))return false;
 records[slot]={};return true;
}
}

// ── board ──
namespace Board {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr char name[] = "ESP32-C3 Super Mini";
constexpr uint8_t sda=3, scl=4; // tested C3 production wiring
constexpr bool hasRGB=false;
constexpr uint8_t rgbPin=8; // unused
constexpr bool disableStatusLED=true;
constexpr uint8_t statusPin=8;
constexpr uint8_t statusOff=LOW; // matches user-tested C3 setup; verify LED polarity on other revisions
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
constexpr char name[] = "ESP32-C6 Super Mini";
constexpr uint8_t sda=19, scl=20;
constexpr bool hasRGB=true;
constexpr uint8_t rgbPin=8;
constexpr bool disableStatusLED=true;
constexpr uint8_t statusPin=15;
constexpr uint8_t statusOff=LOW; // confirmed on existing C6
#else
#error PIXEL supports ESP32-C3 and ESP32-C6 only
#endif
static_assert(sda!=scl,"I2C pin conflict");
static_assert(!disableStatusLED || (statusPin!=sda && statusPin!=scl),"LED/I2C pin conflict");
static_assert(!hasRGB || (rgbPin!=sda && rgbPin!=scl && (!disableStatusLED || rgbPin!=statusPin)),"RGB pin conflict");
}

// ── power ──
namespace Power {
// Set false for a baseline measurement with original CPU/radio/display settings.
constexpr bool optimized = true;
// Board-specific assumptions. Set false if your board has different wiring.
constexpr bool enableRGB = Board::hasRGB;
constexpr bool disableStatusLED = Board::disableStatusLED;
constexpr uint8_t rgbPin = Board::rgbPin;
constexpr uint8_t statusPin = Board::statusPin;
constexpr uint8_t statusOff = Board::statusOff;
constexpr uint32_t heartbeatMin = optimized ? 4000 : 1800;
constexpr uint32_t heartbeatMax = optimized ? 6000 : 2800;
constexpr uint32_t peerTimeout = optimized ? 30000 : 15000;
constexpr uint32_t busClock = optimized ? 400000 : 100000;
inline void begin() {
  Serial.printf("[BOARD] %s | SDA=%u SCL=%u RGB=%s\n", Board::name, (unsigned)Board::sda, (unsigned)Board::scl, enableRGB ? "yes" : "no");
  if (optimized && !setCpuFrequencyMhz(80)) Serial.println("[POWER] CPU change failed");
  if (enableRGB) neopixelWrite(rgbPin, 0, 0, 0);
  if (disableStatusLED) {
    pinMode(statusPin, OUTPUT);
    digitalWrite(statusPin, statusOff);
  }
}
inline void radio() {
  if (optimized) {
    // ESP-IDF uses quarter-dBm units: 34 = 8.5 dBm.
    esp_err_t err = esp_wifi_set_max_tx_power(34);
    if (err != ESP_OK) Serial.printf("[POWER] TX setting failed: %d\n", (int)err);
  }
  int8_t tx = 0;
  if (esp_wifi_get_max_tx_power(&tx) == ESP_OK)
    Serial.printf("[POWER] TX limit: %.2f dBm\n", tx / 4.0);
}
// Provisional die-temperature thresholds, not enclosure safety limits.
constexpr float warmC=65, hotC=75, recoverC=60, hotRecoverC=68;
enum class Thermal { Normal, Warm, Hot };
inline Thermal thermal=Thermal::Normal;
inline float dieC=NAN,peakDieC=NAN;
inline void sample(uint32_t now) {
  static uint32_t last=0;
  if(now-last<2000)return;
  last=now;
  dieC=temperatureRead();
  if(!isfinite(dieC) || dieC < -40 || dieC > 125)return;
  if(!isfinite(peakDieC)||dieC>peakDieC)peakDieC=dieC;
  if(dieC>=hotC)thermal=Thermal::Hot;
  else if(thermal==Thermal::Hot){if(dieC<=hotRecoverC)thermal=Thermal::Warm;}
  else if(dieC>=warmC)thermal=Thermal::Warm;
  else if(dieC<=recoverC)thermal=Thermal::Normal;
}
inline const char* thermalName(){return thermal==Thermal::Hot?"hot":thermal==Thermal::Warm?"warm":"normal";}
inline uint32_t frameInterval(bool active,bool sleeping){
  if(!optimized)return 40;
  if(thermal==Thermal::Hot)return active?100:200;
  if(thermal==Thermal::Warm)return active?50:100;
  return active?40:sleeping?200:66;
}
inline uint8_t contrast(bool sleeping){
  if(!optimized)return 100;
  return thermal==Thermal::Hot?20:thermal==Thermal::Warm?45:sleeping?30:80;
}
inline void report(uint32_t now, unsigned neighbors) {
  static uint32_t last = 0;
  if (now - last < 30000) return;
  last = now;
  Serial.printf("[HEALTH] Mode: %s | Thermal: %s | CPU: %u MHz | Temperature: %.1f C | Free heap: %u B | Neighbors: %u | Uptime: %lu s\n",
    optimized ? "optimized" : "baseline", thermalName(), (unsigned)getCpuFrequencyMhz(),
    dieC, (unsigned)ESP.getFreeHeap(), neighbors, (unsigned long)(now / 1000));
}
inline uint32_t rgbAt=0;
inline uint16_t rgbDuration=0;
inline void flash(uint8_t r,uint8_t g,uint8_t b,uint16_t duration=300){
  if(!enableRGB || (optimized && thermal==Thermal::Hot))return;
  neopixelWrite(rgbPin,r,g,b);rgbAt=millis();rgbDuration=duration;
}
inline void updateRGB(uint32_t now){
  if(!enableRGB)return;
  if(rgbDuration && ((optimized && thermal==Thermal::Hot) || (uint32_t)(now-rgbAt)>=rgbDuration)){rgbDuration=0;neopixelWrite(rgbPin,0,0,0);}
}
inline void idle() { if (optimized) delay(2); }
}
