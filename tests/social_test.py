#!/usr/bin/env python3
"""Host-only sketch integration with fake Arduino, OLED, BLE and queues.
The radio/clock is simulated; does NOT validate ESP32 libraries or RF timing."""
from pathlib import Path
from tempfile import TemporaryDirectory
import ast, subprocess
root=Path(__file__).resolve().parents[1]
tree=ast.parse((root/"tests/profile_test.py").read_text())
headers=next(ast.literal_eval(n.value) for n in ast.walk(tree) if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=="headers" for t in n.targets))
headers["Arduino.h"]=headers["Arduino.h"].replace("inline uint32_t millis(){return 123;}","inline uint32_t fakeNow=123; inline uint32_t millis(){return fakeNow;}")
headers["Arduino.h"]=headers["Arduino.h"].replace("struct SerialMock {","struct SerialMock {void begin(int){} ")
headers["Preferences.h"]=headers["Preferences.h"].replace("std::string space;","std::string space; void end(){}")
headers["Arduino.h"]+='''
#include <algorithm>
using std::min;using std::max;
template<class T> T constrain(T x,T lo,T hi){return x<lo?lo:x>hi?hi:x;}
inline long random(long n){return n? n/2:0;}
inline long random(long a,long b){return a+(b-a)/2;}
inline void randomSeed(unsigned){}
'''
headers.update({
"esp_system.h": "#pragma once\ninline unsigned esp_random(){static unsigned x=1234567;return ++x;} inline void esp_restart(){} inline unsigned esp_reset_reason(){return 1;} inline unsigned esp_get_free_heap_size(){return 20000;} inline unsigned esp_get_minimum_free_heap_size(){return 19000;}\n",
"esp_timer.h":"#pragma once\n#include <Arduino.h>\ninline long long esp_timer_get_time(){return (long long)fakeNow*1000;}\n",
"WiFi.h": "#pragma once\nconstexpr int WIFI_OFF=0,WIFI_STA=1;struct WiFiStub{bool mode(int){return true;}void setAutoReconnect(bool){}void disconnect(){}};inline WiFiStub WiFi;\n",
"esp_now.h": "#pragma once\n#include <stdint.h>\nstruct esp_now_recv_info_t {uint8_t src_addr[6];};",
"freertos/FreeRTOS.h":"#pragma once\nconstexpr int pdTRUE=1;\n",
"freertos/queue.h":r'''
#pragma once
#include <deque>
#include <vector>
#include <cstring>
struct QueueStub{unsigned capacity,size;std::deque<std::vector<uint8_t>> q;};
using QueueHandle_t=QueueStub*;
inline QueueHandle_t xQueueCreate(unsigned n,unsigned s){return new QueueStub{n,s,{}};}
inline int xQueueSend(QueueHandle_t q,const void* p,int){if(!q||q->q.size()>=q->capacity)return 0;auto b=(const uint8_t*)p;q->q.emplace_back(b,b+q->size);return 1;}
inline int xQueueReceive(QueueHandle_t q,void* p,int){if(!q||q->q.empty())return 0;memcpy(p,q->q.front().data(),q->size);q->q.pop_front();return 1;}
''',
"Wire.h":"#pragma once\nstruct WireStub{void begin(int,int){}};inline WireStub Wire;",
"U8g2lib.h":r'''
#pragma once
#include <cstring>
constexpr int U8G2_R0=0,U8X8_PIN_NONE=0,U8G2_DRAW_UPPER_LEFT=1,U8G2_DRAW_UPPER_RIGHT=2;
constexpr int u8g2_font_5x7_tf=0,u8g2_font_unifont_t_cyrillic=1,u8g2_font_unifont_t_latin=2;
struct U8G2_SSD1306_128X64_NONAME_F_HW_I2C{
 template<class...T> U8G2_SSD1306_128X64_NONAME_F_HW_I2C(T...){}
 #define MOCK(name) template<class...T> void name(T...){}
 MOCK(begin) MOCK(clearBuffer) MOCK(drawFrame) MOCK(drawBox) MOCK(drawRBox) MOCK(drawCircle) MOCK(drawDisc) MOCK(drawEllipse) MOCK(drawTriangle) MOCK(drawHLine) MOCK(drawVLine) MOCK(drawLine) MOCK(drawPixel) MOCK(drawStr) MOCK(drawUTF8) MOCK(setDrawColor) MOCK(setBusClock) MOCK(setClipWindow) MOCK(setContrast) MOCK(setFont) MOCK(setI2CAddress) MOCK(setMaxClipWindow) MOCK(setPowerSave) MOCK(sendBuffer)
 #undef MOCK
 int getUTF8Width(const char* s){unsigned n=0;for(;*s;s++)if(((unsigned char)*s&0xc0)!=0x80)++n;return n*7;}
};
''',
"NimBLEDevice.h":r'''
#pragma once
#include <string>
#include <map>
#include <vector>
#include <stdint.h>
constexpr int BLE_HS_IO_DISPLAY_ONLY=1,BLE_GAP_CONN_MODE_UND=1,BLE_GAP_CONN_MODE_NON=0,BLE_GAP_DISC_MODE_GEN=1,BLE_GAP_DISC_MODE_NON=0;
namespace NIMBLE_PROPERTY {enum{WRITE=1,WRITE_ENC=2,WRITE_AUTHEN=4,READ=8,READ_ENC=16,READ_AUTHEN=32,NOTIFY=64};}
struct NimBLEConnInfo{bool encrypted=true;bool isEncrypted(){return encrypted;}bool isAuthenticated(){return true;}bool isBonded(){return false;}int getSecKeySize(){return 16;}uint16_t getConnHandle(){return 1;}};
struct NimBLEServer;struct NimBLECharacteristic;
struct NimBLEServerCallbacks{virtual void onConnect(NimBLEServer*,NimBLEConnInfo&){} virtual uint32_t onPassKeyDisplay(){return 0;}virtual void onAuthenticationComplete(NimBLEConnInfo&){}virtual void onDisconnect(NimBLEServer*,NimBLEConnInfo&,int){}};
struct NimBLECharacteristicCallbacks{virtual void onRead(NimBLECharacteristic*,NimBLEConnInfo&){}virtual void onWrite(NimBLECharacteristic*,NimBLEConnInfo&){}};
struct NimBLECharacteristic{NimBLECharacteristicCallbacks* cb=nullptr;std::string v;void setValue(const uint8_t* b,unsigned n){v.assign((const char*)b,n);}void notify(const uint8_t*,unsigned,uint16_t){}void setCallbacks(NimBLECharacteristicCallbacks* c){cb=c;}std::string getValue(){return v;}};
struct NimBLEService{static inline std::map<std::string,NimBLECharacteristic*> chars;NimBLECharacteristic* createCharacteristic(const char* id,int,int){return chars[id]=new NimBLECharacteristic;}};
struct NimBLEServer{NimBLEServerCallbacks* cb=nullptr;void disconnect(uint16_t){}void setCallbacks(NimBLEServerCallbacks* c,bool){cb=c;}void advertiseOnDisconnect(bool){}NimBLEService* createService(const char*){return new NimBLEService;}bool start(){return true;}};
struct NimBLEAdvertisementData{std::string data;bool setManufacturerData(const std::string& s){data=s;return true;}bool setFlags(int){return true;}bool addServiceUUID(const char*){return true;}bool setName(const char*){return true;}};
struct NimBLEAdvertising{
 NimBLEAdvertisementData value;bool active=false;std::vector<std::string> log;
 void stop(){active=false;}void setMinInterval(int){}void setMaxInterval(int){}void clearData(){}bool setConnectableMode(int){return true;}bool setDiscoverableMode(int){return true;}void enableScanResponse(bool){}
 bool setAdvertisementData(const NimBLEAdvertisementData& d){value=d;return true;}bool setScanResponseData(const NimBLEAdvertisementData&){return true;}
 bool start(){active=true;log.push_back(value.data);return true;}bool isAdvertising(){return active;}
};
struct NimBLEAdvertisedDevice{std::string data;bool haveManufacturerData()const{return !data.empty();}std::string getManufacturerData()const{return data;}};
struct NimBLEScanCallbacks{virtual void onResult(const NimBLEAdvertisedDevice*){}};
struct NimBLEScan{NimBLEScanCallbacks* callbacks=nullptr;bool scanning=false;void setActiveScan(bool){}void setInterval(int){}void setWindow(int){}void setScanCallbacks(NimBLEScanCallbacks* cb,bool){callbacks=cb;}void setMaxResults(int){}bool start(int,bool,bool){scanning=true;return true;}void stop(){scanning=false;}bool isScanning(){return scanning;}void emit(const uint8_t* p,unsigned n){NimBLEAdvertisedDevice d{std::string((const char*)p,n)};callbacks->onResult(&d);}};
struct NimBLEDevice{
 static inline NimBLEAdvertising adv;static inline NimBLEScan scan;static inline NimBLEServer server;
 static void init(const char*){}static void setPower(int){}static void setSecurityPasskey(unsigned){}static void setSecurityAuth(bool,bool,bool){}static void setSecurityIOCap(int){}static void setMTU(int){}static void startSecurity(int){}
 static NimBLEServer* getServer(){return &server;}static NimBLEServer* createServer(){return &server;}static NimBLEAdvertising* getAdvertising(){return &adv;}static NimBLEScan* getScan(){return &scan;}
};
'''
})
headers["esp_ota_ops.h"]=r'''
#pragma once
#include <cstdint>
#include <cstddef>
constexpr int OTA_WITH_SEQUENTIAL_WRITES=-1;
struct esp_partition_t{uint32_t address,size;};
using esp_ota_handle_t=uint32_t;
inline esp_partition_t first{0x10000,0x1f0000},second{0x200000,0x1f0000};
inline bool otaWriting=false,otaSelected=false,otaBootedOther=false;
inline const esp_partition_t* esp_ota_get_running_partition(){return otaBootedOther?&second:&first;}
inline const esp_partition_t* esp_ota_get_boot_partition(){return otaSelected?&second:&first;}
inline const esp_partition_t* esp_ota_get_next_update_partition(void*){return otaBootedOther?&first:&second;}
inline int esp_ota_begin(const esp_partition_t*,size_t,esp_ota_handle_t* h){otaWriting=true;*h=1;return ESP_OK;}
inline int esp_ota_write(esp_ota_handle_t,const void*,size_t){return otaWriting?ESP_OK:-1;}
inline int esp_ota_abort(esp_ota_handle_t){otaWriting=false;return ESP_OK;}
inline int esp_ota_end(esp_ota_handle_t){otaWriting=false;return ESP_OK;}
inline int esp_ota_set_boot_partition(const esp_partition_t* p){otaSelected=p->address==second.address;return ESP_OK;}
'''
headers["mbedtls/sha256.h"]=r'''
#pragma once
#include <cstddef>
#include <cstring>
struct mbedtls_sha256_context{};
inline void mbedtls_sha256_init(mbedtls_sha256_context*){}
inline int mbedtls_sha256_starts(mbedtls_sha256_context*,int){return 0;}
inline int mbedtls_sha256_update(mbedtls_sha256_context*,const unsigned char*,size_t){return 0;}
inline int mbedtls_sha256_finish(mbedtls_sha256_context*,unsigned char* b){memset(b,1,32);return 0;}
inline void mbedtls_sha256_free(mbedtls_sha256_context*){}
'''
with TemporaryDirectory(prefix="pixel-social-") as td:
 d=Path(td)
 for name,body in headers.items():
  path=d/name;path.parent.mkdir(parents=True,exist_ok=True);path.write_text(body)
 (d/"test.cpp").write_text(r'''
#include "pixel.ino"
#include <cassert>
#include <iostream>
void emitLegacy(uint8_t type,uint16_t phrase,uint32_t id,const uint8_t* mac,const uint8_t* target){
 Protocol::Frame f{};memcpy(f.mac,mac,6);f.packet.type=type;f.packet.dialog=phrase;f.packet.id=id;
 if(target)memcpy(f.packet.target,target,6);uint8_t b[28];assert(Protocol::encodeBLE(f,b,sizeof(b)));NimBLEDevice::scan.emit(b,sizeof(b));
}
bool sawLegacy(unsigned type,uint32_t id){
 for(auto& data:NimBLEDevice::adv.log){Protocol::Frame f{};if(Protocol::decodeBLE((const uint8_t*)data.data(),data.size(),f)&&f.packet.type==type&&f.packet.id==id)return true;}
 return false;
}
int main(){
 assert(Profile::begin());Screen::begin();assert(social.begin());
 const uint8_t mac[6]={1,2,3,4,5,6},own[6]={0x9c,0x96,0xd5,0xaf,0xe5,0x54};
 fakeNow=300;emitLegacy(Protocol::Heartbeat,0,0,mac,nullptr);social.update(fakeNow,true);
 assert(social.count()==1);
 auto profile=Profile::settings;strcpy(profile.name,"Local");profile.nameLength=5;Profile::activate(profile);
 assert(!strcmp(social.name(1000),"AFE554")&&!strcmp(social.name(6000),"Local")&&!strcmp(social.name(31000),"AFE554"));
 auto alias=AliasWire::make(mac,"Друг",8,0);uint8_t buf[28];assert(AliasWire::encode(alias,buf,28));NimBLEDevice::scan.emit(buf,28);
 fakeNow=400;social.update(fakeNow,true);
 char peer[70]{};social.formatPeer(peer,sizeof(peer),mac,'>',fakeNow);assert(!strcmp(peer,"> Друг"));
 fakeNow=2000;
 emitLegacy(Protocol::Question,81,301,mac,own);
 social.update(fakeNow,false);
 // Radio answer is already present although the received question is still shown.
 assert(sawLegacy(Protocol::Answer,301));
 assert(social.messagePhrase(fakeNow)==81);
 assert(social.message(fakeNow));
 // Start a phone-confirmed event while the prior question/answer is reserved.
 ConfirmedWire::Frame f{};memcpy(f.sender,mac,6);f.id=42;f.count=1;f.tail=3;f.remaining=2000;f.data[0]=ConfirmedWire::Action;f.data[2]=2;
 fakeNow=2100;assert(ConfirmedWire::encode(f,buf,28,Profile::collectiveKey));NimBLEDevice::scan.emit(buf,28);social.update(fakeNow,false);
 assert(social.collectiveBusy()&&!social.message(fakeNow)&&!social.dialogueOrGroupBusy());
 // Send a delayed old answer: it cannot revive the interrupted transaction.
 fakeNow=2200;emitLegacy(Protocol::Answer,Protocol::answerFor(81),301,mac,own);social.update(fakeNow,false);
 assert(!social.message(fakeNow)&&!social.dialogueOrGroupBusy());
 bool ready=false;
 for(;fakeNow<5000;fakeNow+=100){
  social.update(fakeNow,false);
  for(auto& data:NimBLEDevice::adv.log){ConfirmedWire::Frame q{};if(ConfirmedWire::decode((const uint8_t*)data.data(),data.size(),q,Profile::collectiveKey)&&q.type==ConfirmedWire::Ready&&q.id==42)ready=true;}
 }
 assert(ready);
 ConfirmedWire::Frame commit{};memcpy(commit.sender,mac,6);commit.id=42;commit.type=ConfirmedWire::Commit;commit.remaining=400;
 uint8_t contents[]={ConfirmedWire::Action,0,2};Protocol::write32(commit.data,ConfirmedWire::digest(contents,3));
 assert(ConfirmedWire::encode(commit,buf,28,Profile::collectiveKey));NimBLEDevice::scan.emit(buf,28);social.update(fakeNow,false);
 Action::Intent result{};
 for(;fakeNow<=9500;fakeNow+=100){social.update(fakeNow,false);auto value=social.takeCollectiveActivity(fakeNow,true);if(value.kind!=Action::Kind::None){assert(result.kind==Action::Kind::None);result=value;}}
 assert(result.kind==Action::Kind::Coffee&&result.origin==Action::Origin::Collective);
 // Let the group finish, then wait until the device initiates a new question.
 uint32_t outgoingId=0;
 for(;fakeNow<35000&&!outgoingId;fakeNow+=100){
  social.update(fakeNow,false);
  for(auto& data:NimBLEDevice::adv.log){Protocol::Frame q{};if(Protocol::decodeBLE((const uint8_t*)data.data(),data.size(),q)&&q.packet.type==Protocol::Question)outgoingId=q.packet.id;}
 }
 assert(outgoingId&&social.dialogueOrGroupBusy());
 const uint8_t other[6]={2,3,4,5,6,7};
 GroupSeqWire::Frame otherReady{};memcpy(otherReady.sender,mac,6);memcpy(otherReady.target,other,6);
 otherReady.type=GroupSeqWire::Ready;otherReady.session=51;otherReady.question=81;
 assert(GroupSeqWire::encode(otherReady,buf,28));NimBLEDevice::scan.emit(buf,28);social.update(fakeNow,false);
 assert(!social.dialogueOrGroupBusy()&&!social.message(fakeNow));
 // Later, a targeted autonomous group offer can also cancel an unreturned question.
 uint32_t nextId=0;
 for(;fakeNow<90000&&!nextId;fakeNow+=100){
  if(fakeNow%5000==0)emitLegacy(Protocol::Heartbeat,0,0,mac,nullptr);
  social.update(fakeNow,false);
  for(auto& data:NimBLEDevice::adv.log){Protocol::Frame q{};if(Protocol::decodeBLE((const uint8_t*)data.data(),data.size(),q)&&q.packet.type==Protocol::Question&&q.packet.id!=outgoingId)nextId=q.packet.id;}
 }
 assert(nextId&&social.dialogueOrGroupBusy());
 // A targeted autonomous group offer may cancel an unreturned question.
 GroupSeqWire::Frame offer{};memcpy(offer.sender,mac,6);memcpy(offer.target,own,6);
 offer.type=GroupSeqWire::Prepare;offer.session=52;offer.question=81;
 assert(GroupSeqWire::encode(offer,buf,28));NimBLEDevice::scan.emit(buf,28);social.update(fakeNow,false);
 assert(social.groupBusy()&&!social.message(fakeNow));
 // Full sketch path for custom group assets: radio inbox -> hash -> READY -> COMMIT -> OLED view.
 Confirmed::Session leader;leader.begin(mac);
 RemoteWire::AssetWire::Record drawing{};drawing.used=true;
 for(unsigned i=0;i<sizeof(drawing.bitmap);++i)drawing.bitmap[i]=uint8_t(i*31+7);
 RemoteWire::AssetWire::digest(drawing.bitmap,drawing.id);
 RemoteWire::Command request{};request.op=RemoteWire::ConfirmedAsset;request.id=53;request.ttl=30;request.duration=2;request.length=1;
 uint8_t members[1][6]{};memcpy(members[0],own,6);
 assert(leader.startAsset(request,drawing,53,fakeNow,members,1));
 RemotePresentation view{};unsigned fired=0;bool leaderFired=false;
 uint32_t end=fakeNow+80000,nextTx=fakeNow;
 size_t logPos=NimBLEDevice::adv.log.size();
 for(;fakeNow<end;fakeNow+=100){
  leader.tick(fakeNow);
  if(int32_t(fakeNow-nextTx)>=0){
   ConfirmedWire::Frame g{};AssetMeshWire::Frame a{};
   if(leader.take(fakeNow,g)){
    assert(ConfirmedWire::encode(g,buf,28,Profile::collectiveKey));
    NimBLEDevice::scan.emit(buf,28);nextTx=fakeNow+ConfirmedWire::holdMs+ConfirmedWire::gapMs;
   }else if(leader.takeAsset(fakeNow,a)){
    assert(AssetMeshWire::encode(a,buf,28,Profile::collectiveKey));
    NimBLEDevice::scan.emit(buf,28);nextTx=fakeNow+AssetMeshWire::holdMs+AssetMeshWire::gapMs;
   }
  }
  social.update(fakeNow,false);
  for(;logPos<NimBLEDevice::adv.log.size();++logPos){
   const auto& data=NimBLEDevice::adv.log[logPos];ConfirmedWire::Frame g{};AssetMeshWire::Frame a{};
   if(ConfirmedWire::decode((const uint8_t*)data.data(),data.size(),g,Profile::collectiveKey))leader.receive(g,fakeNow,fakeNow,true);
   if(AssetMeshWire::decode((const uint8_t*)data.data(),data.size(),a,Profile::collectiveKey))leader.receiveAsset(a,fakeNow,fakeNow);
  }
  if(social.takeCollectiveAsset(fakeNow,true,view)){++fired;assert(view.custom()&&!memcmp(view.bitmap,drawing.bitmap,sizeof(drawing.bitmap)));assert(leader.report(fakeNow).ready==1);}
  RemoteWire::Command c{};if(leader.launch(fakeNow,true,RemoteWire::ConfirmedAsset,c)){assert(!leaderFired);leaderFired=true;}
 }
 assert(fired==1&&leaderFired&&leader.report(fakeNow).acked==1);
 std::cout<<"PASS: complete custom drawing radio to display path in sketch\n";
 // GATT OTA is separate and only authenticated writes enter the main loop.
 NimBLEConnInfo conn;
 auto* sv=NimBLEDevice::getServer();assert(sv->cb);
 sv->cb->onConnect(sv,conn);sv->cb->onAuthenticationComplete(conn);
 social.pollRemote(fakeNow);
 auto* input=NimBLEService::chars["a7e10006-7c9d-46c8-b330-6a85734b5000"];
 auto* status=NimBLEService::chars["a7e10007-7c9d-46c8-b330-6a85734b5000"];
 assert(input&&status&&input->cb);
 auto tx=[&](const uint8_t* b,size_t n){input->setValue(b,n);input->cb->onWrite(input,conn);social.pollRemote(++fakeNow);};
 uint8_t begin[44]{1,1};PixelOTA::write32(begin+2,123);PixelOTA::write32(begin+6,288);begin[10]=3;begin[11]=0;memset(begin+12,1,32);
 conn.encrypted=false;tx(begin,44);assert(!social.otaBusy());conn.encrypted=true;
 tx(begin,44);assert(social.otaBusy()&&otaWriting&&!NimBLEDevice::scan.isScanning());
 uint8_t image[288]{};image[0]=0xe9;image[1]=1;image[12]=5;memcpy(image+90,PixelOTA::imageMarker,strlen(PixelOTA::imageMarker));
 for(unsigned off=0;off<sizeof(image);off+=96){uint8_t packet[106]{1,2};PixelOTA::write32(packet+2,123);PixelOTA::write32(packet+6,off);memcpy(packet+10,image+off,96);tx(packet,106);}
 assert(PixelOTA::read32((const uint8_t*)status->v.data()+8)==288);
 uint8_t verify[6]{1,3};PixelOTA::write32(verify+2,123);tx(verify,6);assert(social.otaPhase()==PixelOTA::Verified&&!otaSelected);
 // Disconnect before activation: working partition selected and scanning resumes.
 sv->cb->onDisconnect(sv,conn,0);social.pollRemote(++fakeNow);
 assert(!social.otaBusy()&&!otaSelected&&NimBLEDevice::scan.isScanning());
 // Persistent rollback eligibility can only describe a successfully activated image.
 {PixelOTA::ESPDriver driver;driver.initialize();assert(!(driver.flags()&2));
  assert(driver.begin(288));assert(driver.write(image,288));uint8_t digest[32];assert(driver.digest(digest)&&driver.end());assert(driver.activate());
  assert(otaSelected);otaBootedOther=true;PixelOTA::ESPDriver next;next.initialize();
  assert(next.flags()&2);assert(next.rollback());assert(!otaSelected);
  otaSelected=true;PixelOTA::ESPDriver again;again.initialize();assert(again.flags()&2);assert(again.begin(288));again.abort();
  PixelOTA::ESPDriver afterCancel;afterCancel.initialize();assert(!(afterCancel.flags()&2)&&!afterCancel.rollback());
  otaBootedOther=false;otaSelected=false;
 }
 std::cout<<"PASS: authenticated OTA callback, sequential status, verified image, disconnect before activation resumes network\n";
 // Verify diagnostic extension and unchanged NVS layout with an independent memory fixture.
 auto* diag=NimBLEService::chars["a7e10008-7c9d-46c8-b330-6a85734b5000"];
 auto* info=NimBLEService::chars[RemoteWire::info];assert(diag&&diag->v.size()==80&&info&&info->v.size()==34&&info->v[33]==1);
 assert(uint8_t(diag->v[0])==1&&uint8_t(diag->v[1])==Protocol::version);
 Preferences::disk.erase("pixel-social/memory");
 SocialMemory first;first.begin();uint8_t report[80]{};first.diagnostics(report);assert(!(report[3]&12));
 first.meet(mac);first.dialog(mac,Protocol::answerFor(81));first.update(fakeNow,true);first.diagnostics(report);
 assert((report[3]&7)==5&&report[27]==1&&Protocol::read32(report+40)==1&&Protocol::read32(report+48)==1);
 uint32_t persisted=Protocol::read32(report+32);assert(Preferences::disk["pixel-social/memory"].size()==964);
 SocialMemory restored;restored.begin();restored.diagnostics(report);
 assert((report[3]&15)==13&&report[77]==1&&Protocol::read32(report+36)==persisted);
 Preferences::failWrite=true;restored.duration(mac,10);restored.update(fakeNow,true);restored.diagnostics(report);
 assert(report[3]&2);assert(Protocol::read32(report+32)==persisted&&Protocol::read32(report+52)==1);
 Preferences::failWrite=false;
 std::cout<<"PASS: diagnostic GATT, NVS save/restore checksum, failed write preserves durable snapshot\n";
 std::cout<<"PASS: production sketch compiles with simulated APIs; PN display; early answer before reading; G2 preempts dialogue, rejects delayed answer and launches once; other group acknowledgement and targeted offer interrupt waiting\n";
}
''')
 cmd=["g++","-std=c++17","-O1","-I",str(d),"-I",str(root/"pixel"),str(d/"test.cpp"),"-o",str(d/"test")]
 subprocess.run(cmd,check=True)
 subprocess.run([str(d/"test")],check=True)
