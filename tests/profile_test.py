#!/usr/bin/env python3
"""Host-side config/NVS integration test, using simulated Arduino and Preferences.
No claim of real NVS durability or hardware compatibility."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix="pixel-profile-") as td:
    d=Path(td)
    headers={
        "Arduino.h": r'''
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdlib>
using std::isfinite;
constexpr int LOW=0,OUTPUT=1;
struct SerialMock {template<class... T> void printf(const char*,T... ){} void println(const char*){}};
inline SerialMock Serial;
struct EspMock {unsigned getFreeHeap(){return 12345;}};
inline EspMock ESP;
inline bool setCpuFrequencyMhz(int){return true;}
inline unsigned getCpuFrequencyMhz(){return 80;}
inline void pinMode(int,int){} inline void digitalWrite(int,int){}
inline void delay(int){} inline uint32_t millis(){return 123;}
inline float temperatureRead(){return 30;}
''',
        "esp_mac.h":r'''
#pragma once
#include <cstdint>
#include <cstring>
constexpr int ESP_MAC_WIFI_STA=0,ESP_OK=0;
using esp_err_t=int;
inline int esp_read_mac(uint8_t* b,int){const uint8_t mac[6]={0x9c,0x96,0xd5,0xaf,0xe5,0x54};memcpy(b,mac,6);return ESP_OK;}
''',
        "sdkconfig.h":"#pragma once\n#define CONFIG_IDF_TARGET_ESP32C3 1\n",
        "esp_wifi.h":r'''
#pragma once
#include "esp_mac.h"
inline int esp_wifi_set_max_tx_power(int){return ESP_OK;}
inline int esp_wifi_get_max_tx_power(int8_t* p){*p=34;return ESP_OK;}
''',
        "esp32-hal-rgb-led.h":"#pragma once\ninline void neopixelWrite(int,int,int,int){}\n",
        "Preferences.h":r'''
#pragma once
#include <cstring>
#include <string>
#include <vector>
#include <map>
struct Preferences{
 static inline std::map<std::string,std::vector<uint8_t>> disk;
 static inline unsigned writes=0;
 static inline bool failOpen=false,failWrite=false;
 std::string space;
 bool begin(const char* ns,bool){space=ns;return !failOpen;}
 size_t getBytesLength(const char* key){return disk[space+"/"+key].size();}
 size_t getBytes(const char* key,void* out,size_t n){
  const auto& b=disk[space+"/"+key];if(b.size()!=n)return 0;memcpy(out,b.data(),n);return n;}
 bool remove(const char* key){if(failWrite)return false;return disk.erase(space+"/"+key)>0;}
 size_t putBytes(const char* key,const void* data,size_t n){
  if(failWrite)return 0;
  const auto* b=static_cast<const uint8_t*>(data);disk[space+"/"+key]={b,b+n};++writes;return n;}
};
'''
    }
    for name,body in headers.items(): (d/name).write_text(body)
    (d/"test.cpp").write_text(r'''
#include "config.h"
#include <cassert>
#include <iostream>
int main(){
 using namespace Profile;
 Preferences::disk["pixel-social/memory"]={22,44,66};
 assert(begin());assert(settings.autoTraits==1&&language==defaultLanguage);
 const auto initial=personality;
 auto v=settings;v.language=3;v.mood=8;v.autoTraits=0;v.traits[0]=100;v.traits[1]=12;
 const char* n="Жігер";v.nameLength=strlen(n);memcpy(v.name,n,v.nameLength+1);
 assert(save(v));assert(language==Language::Kazakh&&personality.energy==100&&personality.happiness==12);
 assert(!strcmp(settings.name,n)&&Preferences::writes==1);
 assert(save(v)&&Preferences::writes==1);
 // Boot reinitializes live settings; fake NVS stores across that reinitialization.
 activate(defaults());assert(begin());assert(language==Language::Kazakh&&settings.mood==8&&!strcmp(settings.name,n));
 auto changed=v;changed.language=2;
 Preferences::failWrite=true;assert(!save(changed));assert(language==Language::Kazakh&&settings.mood==8);
 Preferences::failWrite=false;
 assert(save(defaults()));assert(settings.autoTraits==1&&settings.mood==255&&language==defaultLanguage&&personality.energy==initial.energy);
 assert(begin()&&settings.nameLength==0&&settings.mood==255);
 Preferences::disk["pixel-profile/settings"]={9,8,7};assert(begin()&&settings.nameLength==0&&language==defaultLanguage);
 Preferences::failOpen=true;assert(begin()&&!profileReady&&!save(v));
 assert((Preferences::disk["pixel-social/memory"]==std::vector<uint8_t>{22,44,66}));
 std::cout<<"PASS: default / saved / restored profile, no-op write, NVS write failure, corruption fallback, reset, unchanged social memory\n";
 Preferences::failOpen=false;
 namespace W=RemoteWire::AssetWire;
 Assets::begin();assert(Assets::ready&&Assets::occupied()==0);
 W::Record a{};a.used=true;memcpy(a.label,"Happy",6);a.labelLength=5;
 for(unsigned i=0;i<W::bitmapSize;++i)a.bitmap[i]=uint8_t(i);W::digest(a.bitmap,a.id);
 assert(Assets::save(3,a)&&Assets::occupied()==8);unsigned w=Preferences::writes;
 assert(Assets::save(3,a)&&Preferences::writes==w);
 Assets::begin();assert(Assets::occupied()==8&&!memcmp(Assets::records[3].bitmap,a.bitmap,W::bitmapSize));
 auto b=a;b.bitmap[20]^=1;W::digest(b.bitmap,b.id);
 Preferences::failWrite=true;assert(!Assets::save(3,b)&&!Assets::erase(3));assert(!memcmp(Assets::records[3].id,a.id,8));
 Preferences::failWrite=false;assert(Assets::erase(3)&&Assets::occupied()==0);
 assert(Assets::save(7,b));Preferences::disk["pixel-assets/a7"][12]^=128;Assets::begin();assert(Assets::occupied()==0);
 assert((Preferences::disk["pixel-social/memory"]==std::vector<uint8_t>{22,44,66}));
 std::cout<<"PASS: asset catalog save, no-op, restore, storage error, delete, corrupt record rejection, social memory isolated\n";
}
''')
    subprocess.run(["g++","-std=c++17","-O2","-I",str(d),"-I",str(root/"pixel"),str(d/"test.cpp"),"-o",str(d/"test")],check=True)
    subprocess.run([str(d/"test")],check=True)
