// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include "config.h"
#if PIXEL_USE_BLE
#include <NimBLEDevice.h>
#endif
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <cstring>
#include <atomic>
#include <Preferences.h>
#include "behavior.h"
#include "protocol.h"
#include "ota.h"

// ── Persistent social memory ──

class SocialMemory {
 struct Record { uint8_t mac[6]; uint16_t reserved; uint32_t meetings, dialogs, seconds; };
 static_assert(sizeof(Record)==20,"Record layout");
 struct Store { uint32_t version; Record records[48]; } data{};
 static_assert(sizeof(Store)==964,"NVS v1 layout must remain unchanged");
 Preferences prefs;
 bool ready=false, dirty=false;
 uint32_t lastSave=0;
 bool loaded=false,durable=false;
 uint8_t savedKnown=0,bootKnown=0;
 uint32_t savedHash=0,bootHash=0,savedDialogs=0,saveOK=0,saveFailed=0;
 void snapshotSaved(){durable=true;savedKnown=count();savedHash=checksum();savedDialogs=dialogues();}
 static void add(uint32_t& v,uint32_t n){v=UINT32_MAX-v<n?UINT32_MAX:v+n;}
 Record* find(const uint8_t* mac){for(auto &r:data.records)if(r.meetings&&!memcmp(r.mac,mac,6))return &r;return nullptr;}
 // Existing v1 record layout and NVS key remain unchanged.
 // reserved=0 means legacy/uninitialized; 1..201 encodes -100..100.
 static int score(const Record& r){return r.reserved>=1&&r.reserved<=201?int(r.reserved)-101:0;}
 static int compatibility(const uint8_t* mac){
  const auto a=Profile::personality; const auto b=Profile::traitsFor(mac);
  int distance=abs(int(a.energy)-b.energy)+abs(int(a.happiness)-b.happiness)+abs(int(a.curiosity)-b.curiosity)+abs(int(a.laziness)-b.laziness)+abs(int(a.sarcasm)-b.sarcasm)+abs(int(a.calmness)-b.calmness);
  return 10-distance/24;
 }
 void change(Record& r,int delta,const char* reason){
  int old=score(r), next=old+delta;
  if(next>100)next=100;if(next< -100)next=-100;
  r.reserved=uint16_t(next+101);dirty=true;
  Serial.printf("[REL] %02X%02X%02X %d -> %d (%s)\n",r.mac[3],r.mac[4],r.mac[5],old,next,reason);
 }
public:
 int affinity(const uint8_t* mac){auto* r=find(mac);return r?score(*r):0;}
 unsigned weight(const uint8_t* mac){return unsigned(100+affinity(mac)/2);}
 // A checksum of the exact NVS bytes makes save/restore observable.
 uint32_t checksum() const {
  uint32_t hash=2166136261u;
  const auto* bytes=reinterpret_cast<const uint8_t*>(&data);
  for(size_t i=0;i<sizeof(data);++i){hash^=bytes[i];hash*=16777619u;}
  return hash;
 }
 void begin(){
  data={};dirty=loaded=durable=false;savedKnown=bootKnown=0;savedHash=bootHash=savedDialogs=saveOK=saveFailed=0;
  data.version=1; ready=prefs.begin("pixel-social",false);
  const char* state=ready?"empty":"unavailable";
  if(ready){
   size_t size=prefs.getBytesLength("memory");
   if(size==sizeof(data)){
    if(prefs.getBytes("memory",&data,sizeof(data))==sizeof(data)&&data.version==1)state="restored";
    else{data={};data.version=1;state="invalid";}
   }else if(size!=0)state="invalid-size";
  }
  if(!strcmp(state,"restored")){loaded=true;snapshotSaved();bootHash=savedHash;bootKnown=savedKnown;}
  lastSave=millis();
  Serial.printf("[MEMORY] load=%s known=%u checksum=%08lX\n",state,count(),(unsigned long)checksum());
  for(const auto& r:data.records)if(r.meetings){
   Serial.printf("[MEMORY] restored %02X%02X%02X meetings=%lu dialogs=%lu seconds=%lu affinity=%d\n",
    r.mac[3],r.mac[4],r.mac[5],(unsigned long)r.meetings,(unsigned long)r.dialogs,(unsigned long)r.seconds,score(r));
  }
 }
 unsigned count() const {unsigned n=0;for(const auto &r:data.records)if(r.meetings)++n;return n;}
 uint32_t dialogues() const {uint32_t n=0;for(const auto& r:data.records)if(r.meetings)add(n,r.dialogs);return n;}
 void diagnostics(uint8_t* b) const {
  b[3]=uint8_t((ready?1:0)|(dirty?2:0)|(durable?4:0)|(loaded?8:0));
  b[26]=count();b[27]=savedKnown;b[77]=bootKnown;
  Protocol::write32(b+28,checksum());Protocol::write32(b+32,savedHash);Protocol::write32(b+36,bootHash);
  Protocol::write32(b+40,savedDialogs);Protocol::write32(b+44,dialogues());
  Protocol::write32(b+48,saveOK);Protocol::write32(b+52,saveFailed);
 }
 bool meet(const uint8_t* mac){
  auto* r=find(mac);bool familiar=r!=nullptr;
  if(!r)for(auto &v:data.records)if(!v.meetings){r=&v;memcpy(r->mac,mac,6);break;}
  if(!r){Serial.println("[MEMORY] full");return false;}
  if(!familiar){int initial=compatibility(mac)+random(-5,6);if(initial>10)initial=10;if(initial< -10)initial=-10;change(*r,initial,"first meeting");}
  else change(*r,1,"reunion");
  add(r->meetings,1);dirty=true;
  Serial.printf("[MEMORY] %02X%02X%02X meetings=%lu dialogs=%lu seconds=%lu\n",mac[3],mac[4],mac[5],(unsigned long)r->meetings,(unsigned long)r->dialogs,(unsigned long)r->seconds);
  return familiar;
 }
 void dialog(const uint8_t* mac,uint16_t answerId){if(auto* r=find(mac)){
  add(r->dialogs,1);dirty=true;
  if(Protocol::isAnswer(answerId)){int tone=(answerId-Protocol::answerBase)%Protocol::answersPerQuestion;if(tone==0)change(*r,2+random(3),"positive dialog");else if(tone==2&&Action::invitation(Protocol::questionFor(answerId))==Action::Kind::None)change(*r,-1,"negative conversation");else Serial.println("[REL] neutral / declined invitation");}
 }}
 void duration(const uint8_t* mac,uint32_t seconds){if(seconds)if(auto* r=find(mac)){uint32_t before=r->seconds/3600;add(r->seconds,seconds);dirty=true;uint32_t hours=r->seconds/3600-before;if(hours)change(*r,int(hours>200?200:hours),"time together");}}
 void update(uint32_t now,bool force=false){
  if(!force&&now-lastSave<60000)return;lastSave=now;
  if(ready&&dirty){if(prefs.putBytes("memory",&data,sizeof(data))==sizeof(data)){dirty=false;snapshotSaved();add(saveOK,1);Serial.printf("[MEMORY] saved known=%u checksum=%08lX\n",count(),(unsigned long)checksum());}else{add(saveFailed,1);Serial.println("[MEMORY] save failed");}}
 }
};

// ── Social radio and dialogue state ──

class Social {
 static constexpr uint8_t channel=6;
 static constexpr uint32_t timeout=Power::peerTimeout;
 static constexpr uint8_t Heartbeat=Protocol::Heartbeat, Question=Protocol::Question, Answer=Protocol::Answer, Ack=Protocol::Ack;
 using Packet=Protocol::Packet;
 using Event=Protocol::Frame;
 struct Peer { uint8_t mac[6]; uint32_t seen,accounted,directSeen,meshSeen; bool used,direct,mesh; uint8_t links; AliasWire::Cache alias; };
 struct Received {Event frame;bool direct,mesh;uint8_t links;};
 static inline QueueHandle_t inbox=nullptr;
 Peer peers[48]{};
 SocialMemory memory;
 uint8_t own[6]{}, partner[6]{};
 bool ready=false, pending=false, waiting=false;
 uint16_t dialog=0, answerId=0;
 Dialogue::History history;
 uint32_t transaction=0, serialId=0, retryAt=0, deadline=0, statsAt=0;
 uint32_t tx=0,rx=0,retries=0,lost=0,completed=0;
 bool deferredAnswer=false,deferredOutgoing=false,replyAcked=false,meshDialogue=false;
 bool answering=false, acking=false, questionShown=false;
 struct Seen { uint8_t mac[6]; uint32_t id; bool used; };
 Seen seen[48]{}; unsigned seenPos=0;
 bool known(const uint8_t* mac,uint32_t id){for(auto &v:seen)if(v.used&&v.id==id&&!memcmp(v.mac,mac,6))return true;return false;}
 void remember(const uint8_t* mac,uint32_t id){auto &v=seen[seenPos++%48];memcpy(v.mac,mac,6);v.id=id;v.used=true;}
 bool active() const{return pending||waiting||answering||acking||deferredAnswer;}

 uint32_t nextSend=0,nextTalk=0,noticeAt=0,noticeDuration=0;
 static constexpr uint32_t receiveWaitMs=12000;
 uint32_t questionWait(uint16_t id,bool mesh){
  // The other device may use another locale; preserve its entire reading time.
  uint32_t read=0;
  for(unsigned i=0;i<4;++i){
   uint32_t t=Screen::readingTime(Catalog::text(id,static_cast<Language>(i)),10000,true);
   if(t>read)read=t;
  }
  // A PN-capable peer answers while displaying the question. Mixed old
  // firmware retains the original full-read + transport allowance.
  const auto* peer=findPeer(partner);
  if(peer&&peer->alias.ready&&millis()-peer->alias.updated<AliasWire::cacheMs){const uint32_t budget=mesh?27000:18000;return read+700>budget?read+700:budget;}
  return read+(mesh?28000:18000);
 }
 bool noticeActive(uint32_t now) const{return notice[0]&&now-noticeAt<noticeDuration;}
 static const char* waitingText(){switch(Profile::language){
  case Language::Russian:return "Жду ответ...";
  case Language::Spanish:return "Esperando...";
  case Language::Kazakh:return "Жауап күтемін";
  default:return "Waiting...";
 }}
 static const char* timeoutText(){switch(Profile::language){
  case Language::Russian:return "Нет ответа";
  case Language::Spanish:return "Sin respuesta";
  case Language::Kazakh:return "Жауап жоқ";
  default:return "No reply";
 }}
 char noticePeer[AliasWire::maxName+3]{};
 uint8_t noticeMac[6]{};
 char notice[128]{},identity[20]="PIXEL",deviceId[7]{};
 uint16_t noticePhrase=0; uint32_t noticeToken=0;
 Action::Intent agreedActivity{},groupActivity{};
 Group::Session group;
 uint32_t nextGroup=0,lastBaseAt=0;
 bool baseSent=false;
 static constexpr bool meshEnabled(){return PIXEL_USE_BLE&&Profile::meshEnabled;}
 static constexpr bool groupsEnabled(){return PIXEL_USE_BLE&&Profile::groupActivities&&Profile::contextualActions&&!Profile::coffeeDialogueTest&&!Profile::actionPreview;}
 void scheduleGroup(uint32_t now){nextGroup=now+(Profile::groupTestActive?random(12000,18001):random(90000,150001));}
 bool willingGroup(const GroupSeqWire::Frame& f,Mood mood){
  if(Profile::groupTestActive)return true;
  int chance=85+(int(Profile::personality.happiness)-50)/10+memory.affinity(f.sender)/20;
  if(mood==Mood::Angry||mood==Mood::Sad||mood==Mood::Bored)chance-=5;
  if(chance<75)chance=75;if(chance>95)chance=95;
  return random(100)<chance;
 }
 void recordAgreement(){
  const auto kind=Action::accepted(answerId);
  if(kind==Action::Kind::None)return;
  agreedActivity={};agreedActivity.kind=kind;agreedActivity.origin=Action::Origin::Dialogue;
  agreedActivity.transaction=transaction;memcpy(agreedActivity.peer,partner,6);
 }
 static bool due(uint32_t now,uint32_t t){return (int32_t)(now-t)>=0;}
 Peer* findPeer(const uint8_t* mac){for(auto& p:peers)if(p.used&&!memcmp(p.mac,mac,6))return &p;return nullptr;}
 bool canMesh(const uint8_t* mac,uint32_t now){auto p=findPeer(mac);return meshEnabled()&&p&&p->mesh&&now-p->meshSeen<Mesh::remoteTimeout;}
 bool directPeer(const uint8_t* mac,uint32_t now){auto p=findPeer(mac);return p&&p->direct&&now-p->directSeen<timeout;}
 Peer* observePeer(const uint8_t* mac,uint32_t now,bool direct,bool mesh,uint8_t links,bool busy){
  if(!memcmp(mac,own,6))return nullptr;
  Peer* p=findPeer(mac);
  if(!p){
   for(auto& v:peers)if(!v.used){p=&v;break;}
   if(!p)return nullptr;
   *p={};p->used=true;memcpy(p->mac,mac,6);p->accounted=now;
   bool familiar=memory.meet(mac);
   if(!busy&&!active()&&!message(now))presence(familiar?history.pick(293,8):history.pick(281,12),mac,now);
   Power::flash(0,10,0);
  }
  p->seen=now;
  if(direct){p->direct=true;p->directSeen=now;}
  if(mesh){p->mesh=true;p->meshSeen=now;p->links=links;}
  return p;
 }
#if PIXEL_USE_BLE
 struct GroupEvent {GroupSeqWire::Frame frame;uint32_t receivedAt;bool viaMesh;};
 struct MeshEvent {MeshWire::Frame frame;uint32_t receivedAt;};
 struct CollectiveEvent {CollectiveWire::Frame frame;uint32_t receivedAt;};
 static inline QueueHandle_t groupInbox=nullptr,meshInbox=nullptr,collectiveInbox=nullptr;
 Collective::Session collective;
 struct GroupTextEvent {GroupTextWire::Frame frame;uint32_t receivedAt;};
 static inline QueueHandle_t textInbox=nullptr;
 GroupText::Session groupText;
 struct ConfirmedEvent {ConfirmedWire::Frame frame;uint32_t receivedAt;};
 static inline QueueHandle_t confirmedInbox=nullptr;
 Confirmed::Session confirmed;
 struct AssetMeshEvent{AssetMeshWire::Frame frame;uint32_t receivedAt;};
 static inline QueueHandle_t assetMeshInbox=nullptr;
 struct AliasEvent {AliasWire::Frame frame;uint32_t at;};
 static inline QueueHandle_t aliasInbox=nullptr;
 struct AliasRelay {AliasWire::Frame frame{};uint32_t at=0,readyAt=0;bool used=false;};
 AliasRelay aliasRelay[24]{};
 uint32_t nextAliasAt=0,nextAliasRelayAt=0,aliasHash=0;
 uint8_t aliasPart=0,aliasBurst=0;
 bool collectivePlaying=false;uint32_t collectiveReleaseAt=0;
 Mesh::Router router;
 uint32_t meshBoot=1,nextMeshPresence=0,meshHoldUntil=0,meshNextAt=0,lastGroupAt=0;
 bool meshOnAir=false,meshClock=false;
 uint8_t meshSequence=0;
 uint32_t meshTx=0,meshRelay=0,meshRx=0;
 uint32_t lastTxId=0,groupTxSession=0,groupNextMesh=0;
 uint8_t lastTxType=255,lastTxCount=0,groupTxType=0,groupTxTarget[6]{};
 // GATT connection state is shared with NimBLE's host task through atomics.
 // All application state and request execution remain in the Arduino loop.
 static constexpr uint16_t noConnection=0xFFFF;
 struct RemoteEvent {RemoteWire::Command command;uint32_t epoch,receivedAt;uint16_t handle;bool valid;};
 static inline QueueHandle_t remoteInbox=nullptr;
 static inline std::atomic<uint16_t> remoteHandle{noConnection};
 static inline std::atomic<uint32_t> remoteEpoch{0},remotePin{0},remoteLastUse{0},remoteStarted{0},remoteSnapshot{0};
 static inline std::atomic<bool> remoteAuthorized{false},remoteSecurityPending{false};
 static inline NimBLECharacteristic* remoteReceipt=nullptr;
 NimBLEServer* remoteServer=nullptr;
 NimBLECharacteristic* remoteInfo=nullptr;
 NimBLECharacteristic* remoteDiagnostics=nullptr;
 uint32_t diagnosticBoot=0;
 NimBLECharacteristic* remoteProfile=nullptr;
 NimBLECharacteristic* remoteAsset=nullptr;
 struct OTAEvent {uint32_t epoch;uint16_t handle;uint8_t length;uint8_t bytes[PixelOTA::maxPacket];};
 static inline QueueHandle_t otaInbox=nullptr;
 NimBLECharacteristic *otaStatus=nullptr;
 PixelOTA::ESPDriver otaDriver;
 PixelOTA::Session<PixelOTA::ESPDriver> ota{otaDriver,PixelOTA::target,PixelOTA::panel};
 uint32_t otaEpoch=0;
 bool otaPaused=false;
 RemoteWire::Queue remoteQueue;
 uint32_t handledEpoch=0,nextRemoteAt=0,remoteUntil=0,infoAt=0;
 bool remoteAvailable=false,remoteOnAir=false;
 bool advertisedConnectable=false,advertModeKnown=false,lastPhonePolicy=false;
 char remoteName[9]{};
 static bool authenticated(NimBLEConnInfo& c){return c.isEncrypted()&&c.isAuthenticated()&&!c.isBonded()&&c.getSecKeySize()>=16;}
 static bool remoteSession(uint32_t epoch,uint16_t handle){
  return remoteAuthorized.load()&&remoteEpoch.load()==epoch&&remoteHandle.load()==handle&&handle!=noConnection;
 }
 static void sendReceipt(RemoteWire::Receipt r,uint32_t epoch,uint16_t handle){
  if(!remoteReceipt||!remoteSession(epoch,handle))return;
  const auto snapshot=remoteSnapshot.load();
  uint8_t bytes[RemoteWire::receiptSize];
  RemoteWire::encodeReceipt(r,bytes,uint8_t(snapshot),uint8_t(snapshot>>8),uint8_t(snapshot>>16));
  remoteReceipt->setValue(bytes,sizeof(bytes));
  remoteReceipt->notify(bytes,sizeof(bytes),handle);
 }
 class RemoteServerCallbacks:public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server,NimBLEConnInfo& c) override {
   uint16_t expected=noConnection;
   if(!remoteHandle.compare_exchange_strong(expected,c.getConnHandle())){server->disconnect(c.getConnHandle());return;}
   remoteAuthorized.store(false);
   remoteEpoch.fetch_add(1);
   const uint32_t pin=100000u+esp_random()%900000u;
   remotePin.store(pin);
   // Set a fresh random display passkey before initiating security.
   NimBLEDevice::setSecurityPasskey(pin);
   remoteStarted.store(millis());remoteLastUse.store(millis());
   remoteSecurityPending.store(true);
  }
  uint32_t onPassKeyDisplay() override {return remotePin.load();}
  void onAuthenticationComplete(NimBLEConnInfo& c) override {
   if(c.getConnHandle()!=remoteHandle.load())return;
   if(!authenticated(c)){remoteAuthorized.store(false);NimBLEDevice::getServer()->disconnect(c.getConnHandle());return;}
   remoteLastUse.store(millis());remoteAuthorized.store(true);remoteSecurityPending.store(false);
  }
  void onDisconnect(NimBLEServer*,NimBLEConnInfo& c,int) override {
   if(c.getConnHandle()!=remoteHandle.load())return;
   remoteAuthorized.store(false);remoteSecurityPending.store(false);remotePin.store(0);
   remoteEpoch.fetch_add(1);remoteHandle.store(noConnection);
  }
 };
 class RemoteCharacteristicCallbacks:public NimBLECharacteristicCallbacks {
  void onRead(NimBLECharacteristic*,NimBLEConnInfo& c) override {
   if(authenticated(c)&&remoteSession(remoteEpoch.load(),c.getConnHandle()))remoteLastUse.store(millis());
  }
  void onWrite(NimBLECharacteristic* ch,NimBLEConnInfo& c) override {
   const uint32_t epoch=remoteEpoch.load();const uint16_t handle=c.getConnHandle();
   if(!remoteInbox||!authenticated(c)||!remoteSession(epoch,handle))return;
   remoteLastUse.store(millis());
   auto value=ch->getValue();
   const auto* bytes=reinterpret_cast<const uint8_t*>(value.data());const size_t n=value.size();
   RemoteEvent event{};event.epoch=epoch;event.handle=handle;event.receivedAt=millis();
   event.valid=RemoteWire::decode(bytes,n,event.command);
   if(!event.valid&&n>=6){event.command.id=Protocol::read32(bytes+2);event.command.op=bytes[1];}
   if(xQueueSend(remoteInbox,&event,0)!=pdTRUE){
    sendReceipt({event.command.id,event.command.op,RemoteWire::Busy,0},epoch,handle);
   }
  }
 };
 static inline RemoteServerCallbacks remoteServerCallbacks;
 static inline RemoteCharacteristicCallbacks remoteCharacteristicCallbacks;
 class OTACharacteristicCallbacks:public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* ch,NimBLEConnInfo& c) override {
   const auto epoch=remoteEpoch.load();const auto handle=c.getConnHandle();
   if(!otaInbox||!authenticated(c)||!remoteSession(epoch,handle))return;
   auto value=ch->getValue();if(value.size()<6||value.size()>PixelOTA::maxPacket)return;
   remoteLastUse.store(millis());
   OTAEvent e{};e.epoch=epoch;e.handle=handle;e.length=uint8_t(value.size());
   memcpy(e.bytes,value.data(),e.length);
   // If the bounded queue fills, the status offset lets the client repair.
   xQueueSend(otaInbox,&e,0);
  }
 };
 static inline OTACharacteristicCallbacks otaCallbacks;
 void setOTAStatus(){
  if(!otaStatus)return;
  uint8_t bytes[PixelOTA::statusSize];ota.status(bytes);otaStatus->setValue(bytes,sizeof(bytes));
 }
 template<class T> static void dropQueue(QueueHandle_t q){if(!q)return;T x{};while(xQueueReceive(q,&x,0)==pdTRUE){}}
 void tickOTA(uint32_t now,uint32_t epoch,uint16_t handle){
  if(!otaStatus||!otaInbox)return;
  bool auth=remoteSession(epoch,handle);
  const uint8_t oldPhase=ota.phase(),oldError=ota.error();
  ota.tick(now,auth&&otaEpoch==epoch,Power::thermal==Power::Thermal::Hot);
  OTAEvent e{};
  bool updated=false;
  for(unsigned i=0;i<12&&xQueueReceive(otaInbox,&e,0)==pdTRUE;++i){
   if(e.epoch!=epoch||e.handle!=handle||!remoteSession(epoch,handle))continue;
   const bool was=ota.busy();
   // Do not cancel an already confirmed group. Normal autonomous dialogue can yield.
   const bool allowed=!collectiveBusy()&&!confirmed.hasTx(now)&&!remoteQueue.pending();
   if(e.bytes[1]==PixelOTA::Activate||e.bytes[1]==PixelOTA::Rollback)memory.update(now,true);
   ota.command(e.bytes,e.length,now,allowed,Power::thermal==Power::Thermal::Hot);
   if(!was&&ota.busy()){otaEpoch=epoch;preemptSocialForCollective(now);Assets::upload.clear();memory.update(now,true);}
   updated=true;
  }
  bool busy=ota.busy();
  if(busy&&!otaPaused){
   otaPaused=true;NimBLEDevice::getScan()->stop();NimBLEDevice::getAdvertising()->stop();
   meshOnAir=remoteOnAir=groupAdvertised=false;
  }else if(!busy&&otaPaused){
   otaPaused=false;
   dropQueue<Received>(inbox);dropQueue<GroupEvent>(groupInbox);dropQueue<MeshEvent>(meshInbox);
   dropQueue<CollectiveEvent>(collectiveInbox);dropQueue<GroupTextEvent>(textInbox);dropQueue<ConfirmedEvent>(confirmedInbox);dropQueue<AssetMeshEvent>(assetMeshInbox);dropQueue<AliasEvent>(aliasInbox);
   scanWindow=0;updateGroupScan(now);nextSend=retryAt=now;
  }
  if(updated||oldPhase!=ota.phase()||oldError!=ota.error())setOTAStatus();
 }
 bool radioFree(uint32_t now) const{
  return (!meshOnAir||due(now,meshHoldUntil))&&(!remoteOnAir||due(now,remoteUntil));
 }
 uint8_t remoteCaps() const{return uint8_t((Board::hasRGB?1:0)|(meshInbox?2:0)|(groupInbox?4:0)|(remoteAvailable?8:0)|(collectiveInbox?16:0)|(Profile::contextualActions?32:0)|(textInbox?64:0)|(collectiveInbox?128:0));}
 void refreshRemoteInfo(){
  if(!remoteInfo)return;
  const uint8_t caps=remoteCaps(),total=uint8_t(count()),direct=uint8_t(directCount());
  remoteSnapshot.store(uint32_t(total)|(uint32_t(direct)<<8)|(uint32_t(caps)<<16));
  uint8_t bytes[RemoteWire::groupAssetInfoSize+2]{RemoteWire::version,Firmware::major,Firmware::minor,Firmware::patch,Firmware::build};
  memcpy(bytes+5,own,6);bytes[11]=total;bytes[12]=direct;bytes[13]=caps;bytes[14]=uint8_t(Profile::language);
  bytes[15]=uint8_t(Power::thermal);
  if(confirmedInbox){
   const auto r=confirmed.report(millis());
   bytes[16]=1;bytes[17]=r.phase;bytes[18]=r.expected;bytes[19]=r.ready;bytes[20]=r.acked;
   Protocol::write16(bytes+21,r.seconds);Protocol::write32(bytes+23,r.request);
  }
  if(remoteProfile)bytes[27]=1;
  if(remoteAsset&&Assets::ready){bytes[28]=RemoteWire::AssetWire::slots;bytes[29]=Assets::occupied();}
  if(confirmedInbox){bytes[30]=ConfirmedWire::timingVersion;bytes[31]=assetMeshInbox&&remoteAsset&&Assets::ready?AssetMeshWire::version:0;bytes[32]=otaStatus&&otaInbox?1:0;bytes[33]=remoteDiagnostics?1:0;remoteInfo->setValue(bytes,sizeof(bytes));}
  else remoteInfo->setValue(bytes,remoteAsset&&Assets::ready?RemoteWire::assetInfoSize:remoteProfile?RemoteWire::profileInfoSize:RemoteWire::infoSize);
 }
 // Read-only, authenticated diagnostic extension; no radio or NVS writes.
 void refreshRemoteDiagnostics(){
  if(!remoteDiagnostics)return;
  uint8_t b[80]{1,Protocol::version,uint8_t(esp_reset_reason())};
  memory.diagnostics(b);
  auto temperature=[&](float c,uint8_t flag,uint8_t offset){
   if(isfinite(c)&&c>=-40&&c<=125){b[3]|=flag;Protocol::write16(b+offset,uint16_t(int16_t(lroundf(c*10))));}
  };
  temperature(Power::dieC,16,20);temperature(Power::peakDieC,32,22);
  if(Profile::profileReady)b[3]|=64;if(Assets::ready)b[3]|=128;
  Protocol::write32(b+4,diagnosticBoot);Protocol::write32(b+8,uint32_t(esp_timer_get_time()/1000000ULL));
  Protocol::write32(b+12,esp_get_free_heap_size());Protocol::write32(b+16,esp_get_minimum_free_heap_size());
  b[24]=count();b[25]=directCount();b[76]=uint8_t(Power::thermal);b[78]=ota.phase();
  Protocol::write32(b+56,completed);Protocol::write32(b+60,lost);Protocol::write32(b+64,tx);
  Protocol::write32(b+68,rx);Protocol::write32(b+72,meshRelay);
  remoteDiagnostics->setValue(b,sizeof(b));
 }
 void refreshRemoteProfile(){
  if(!remoteProfile)return;
  uint8_t bytes[RemoteWire::ProfileWire::maxSize]{};const size_t n=RemoteWire::ProfileWire::encode(Profile::settings,bytes,sizeof(bytes));
  if(n)remoteProfile->setValue(bytes,n);
 }
 bool refreshAssetPage(uint8_t slot,uint8_t page){
  namespace W=RemoteWire::AssetWire;
  if(!remoteAsset||!Assets::ready||slot>=W::slots)return false;
  uint8_t bytes[W::pageSize]{};const size_t n=W::page(Assets::records[slot],slot,page,bytes,sizeof(bytes));
  if(!n)return false;remoteAsset->setValue(bytes,n);return true;
 }
 bool beginRemote(){
  if(!Profile::remoteControl)return false;
  remoteInbox=xQueueCreate(8,sizeof(RemoteEvent));if(!remoteInbox)return false;
  snprintf(remoteName,sizeof(remoteName),"PX%02X%02X%02X",own[3],own[4],own[5]);
  // No persistent bonding: each connection requires seeing its new PIN.
  NimBLEDevice::setSecurityAuth(false,true,true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setMTU(128);
  remoteServer=NimBLEDevice::createServer();if(!remoteServer)return false;
  remoteServer->setCallbacks(&remoteServerCallbacks,false);
  remoteServer->advertiseOnDisconnect(false);
  auto* service=remoteServer->createService(RemoteWire::service);if(!service)return false;
  auto* cmd=service->createCharacteristic(RemoteWire::command,NIMBLE_PROPERTY::WRITE|NIMBLE_PROPERTY::WRITE_ENC|NIMBLE_PROPERTY::WRITE_AUTHEN,RemoteWire::maxSize);
  remoteReceipt=service->createCharacteristic(RemoteWire::receipt,NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN|NIMBLE_PROPERTY::NOTIFY,RemoteWire::receiptSize);
  remoteInfo=service->createCharacteristic(RemoteWire::info,NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN,RemoteWire::groupAssetInfoSize+2);
  remoteProfile=service->createCharacteristic(RemoteWire::profile,NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN,RemoteWire::ProfileWire::maxSize);
  if(Assets::ready)remoteAsset=service->createCharacteristic(RemoteWire::asset,NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN,RemoteWire::AssetWire::pageSize);
  remoteDiagnostics=service->createCharacteristic("a7e10008-7c9d-46c8-b330-6a85734b5000",NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN,80);
  if(remoteDiagnostics)remoteDiagnostics->setCallbacks(&remoteCharacteristicCallbacks);
  diagnosticBoot=esp_random();if(!diagnosticBoot)diagnosticBoot=1;
  if(!cmd||!remoteReceipt||!remoteInfo)return false;
  cmd->setCallbacks(&remoteCharacteristicCallbacks);
  remoteReceipt->setCallbacks(&remoteCharacteristicCallbacks);
  remoteInfo->setCallbacks(&remoteCharacteristicCallbacks);
  if(remoteProfile)remoteProfile->setCallbacks(&remoteCharacteristicCallbacks);
  if(remoteAsset)remoteAsset->setCallbacks(&remoteCharacteristicCallbacks);
  otaDriver.initialize();
  otaInbox=xQueueCreate(12,sizeof(OTAEvent));
  if(otaInbox){
   auto* input=service->createCharacteristic("a7e10006-7c9d-46c8-b330-6a85734b5000",NIMBLE_PROPERTY::WRITE|NIMBLE_PROPERTY::WRITE_ENC|NIMBLE_PROPERTY::WRITE_AUTHEN,PixelOTA::maxPacket);
   otaStatus=service->createCharacteristic("a7e10007-7c9d-46c8-b330-6a85734b5000",NIMBLE_PROPERTY::READ|NIMBLE_PROPERTY::READ_ENC|NIMBLE_PROPERTY::READ_AUTHEN,PixelOTA::statusSize);
   if(input&&otaStatus){input->setCallbacks(&otaCallbacks);otaStatus->setCallbacks(&remoteCharacteristicCallbacks);setOTAStatus();}
   else otaStatus=nullptr;
  }
  if(!remoteServer->start())return false; // NimBLE-Arduino 2.4+
  remoteAvailable=true;refreshRemoteInfo();refreshRemoteDiagnostics();refreshRemoteProfile();refreshAssetPage(0,0);
  uint8_t initial[RemoteWire::receiptSize];RemoteWire::encodeReceipt({},initial,0,0,remoteCaps());remoteReceipt->setValue(initial,sizeof(initial));
  nextRemoteAt=millis()+random(1800,4501);
  Serial.printf("[REMOTE] GATT ready name=%s (PIN on OLED only)\n",remoteName);
  return true;
 }
 // All network packets keep the original 28-byte manufacturer data in ADV.
 // A free GATT server uses ADV_IND, never just a short discoverable window.
 bool canPhoneConnect() const{
  return remoteAvailable&&remoteHandle.load()==noConnection&&Power::thermal!=Power::Thermal::Hot;
 }
 bool startBLE(const NimBLEAdvertisementData& data,bool connectable,bool discovery,bool textBurst=false){
  advertising->stop();
  const bool fast=textBurst&&Power::thermal!=Power::Thermal::Hot;
  advertising->setMinInterval(fast?48:160);advertising->setMaxInterval(fast?80:240);
  // Set the GAP modes before replacing the payload. Flags + 28-byte manufacturer
  // data would overflow 31 bytes; general discovery uses its own short packet.
  advertising->clearData();
  if(!advertising->setConnectableMode(connectable?BLE_GAP_CONN_MODE_UND:BLE_GAP_CONN_MODE_NON)||
     !advertising->setDiscoverableMode(discovery?BLE_GAP_DISC_MODE_GEN:BLE_GAP_DISC_MODE_NON))return false;
  advertising->enableScanResponse(connectable);
  if(!advertising->setAdvertisementData(data))return false;
  if(connectable){
   NimBLEAdvertisementData response;
   if(!response.addServiceUUID(RemoteWire::service)||!response.setName(remoteName)||
      !advertising->setScanResponseData(response)){
    // The primary packet remains valid; don't lose social radio because of
    // an optional scan response. The next TX will retry setting it.
    advertising->enableScanResponse(false);
    Serial.println("[REMOTE] scan response failed");
   }
  }
  if(!advertising->start())return false;
  if(!advertModeKnown||advertisedConnectable!=connectable)
   Serial.printf("[RADIO] advertising=%s\n",connectable?"connectable":"nonconnectable");
  advertisedConnectable=connectable;advertModeKnown=true;
  return true;
 }
 bool publishBLE(const NimBLEAdvertisementData& data,bool discovery=false,bool textBurst=false){
  const bool connectable=canPhoneConnect();lastPhonePolicy=connectable;
  if(discovery&&!connectable)return false;
  if(startBLE(data,connectable,discovery,textBurst))return true;
  // If the controller rejects connectable advertising, preserve the network.
  // Retry connectability at the next normal TX rather than every loop tick.
  if(connectable&&!discovery){
   Serial.println("[REMOTE] connectable TX failed; legacy network fallback");
   return startBLE(data,false,false,textBurst);
  }
  return false;
 }
 bool publishDiscovery(){
  NimBLEAdvertisementData data;
  return data.setFlags(0x06)&&data.addServiceUUID(RemoteWire::service)&&
         data.setName(remoteName)&&publishBLE(data,true);
 }
 void finishRemoteAdvertising(uint32_t now){
  if(!remoteOnAir)return;
  if(!due(now,remoteUntil)&&canPhoneConnect())return;
  remoteOnAir=false;
  // Do not turn off connectability when returning to network packets.
  groupAdvertised=false;nextSend=now;
 }
 void updateRemoteAdvertising(uint32_t now){
  if(!canPhoneConnect()||remoteOnAir||collective.busy()||groupText.busy()||confirmed.busy()||confirmed.hasTx(now)||!due(now,nextRemoteAt)||!radioFree(now))return;
  if(waiting||answering||acking||group.busy()||(baseSent&&now-lastBaseAt<1000))return;
  // General-discoverable fallback for phone scanners; network frames are
  // themselves connectable and advertise the same service via scan response.
  groupAdvertised=false;
  nextRemoteAt=now+random(7500,12501);
  if(publishDiscovery()){remoteOnAir=true;remoteUntil=now+1700;}
  else{nextSend=now;Serial.println("[REMOTE] discovery advertisement failed");}
 }
 void tickRemote(uint32_t now){
  if(!remoteAvailable)return;
  const auto epoch=remoteEpoch.load();const auto handle=remoteHandle.load();
  if(epoch!=handledEpoch){
   remoteQueue.reset();Assets::upload.clear();refreshAssetPage(0,0);handledEpoch=epoch;
   // A successful connection stops ADV_IND in the controller. Resume the
   // current dialogue/heartbeat promptly; never reuse a cached group packet.
   remoteOnAir=false;groupAdvertised=false;nextSend=now;retryAt=now;
   uint8_t initial[RemoteWire::receiptSize];RemoteWire::encodeReceipt({},initial,uint8_t(count()),uint8_t(directCount()),remoteCaps());remoteReceipt->setValue(initial,sizeof(initial));
   if(handle==noConnection){nextRemoteAt=now+1000;Serial.println("[REMOTE] disconnected; pending commands discarded");}
   else Serial.println("[REMOTE] connected; authentication required");
  }
  if(handle!=noConnection){
   if(remoteSecurityPending.exchange(false))NimBLEDevice::startSecurity(handle);
   if((!remoteAuthorized.load()&&int32_t(now-remoteStarted.load())>=45000)||(remoteAuthorized.load()&&int32_t(now-remoteLastUse.load())>=180000)){
    remoteAuthorized.store(false);remoteQueue.reset();remoteServer->disconnect(handle);
   }
  }
  tickOTA(now,epoch,handle);
  Assets::upload.expire(now);
  if(now-infoAt>=1000){infoAt=now;refreshRemoteInfo();if(remoteAuthorized.load())refreshRemoteDiagnostics();}
  RemoteEvent event{};
  for(unsigned i=0;i<8&&xQueueReceive(remoteInbox,&event,0)==pdTRUE;++i){
   if(!remoteSession(event.epoch,event.handle)||event.epoch!=handledEpoch)continue;
   if(ota.busy()){sendReceipt({event.command.id,event.command.op,RemoteWire::Busy,0},event.epoch,event.handle);continue;}
   auto r=event.valid?remoteQueue.offer(event.command,event.receivedAt):RemoteWire::Receipt{event.command.id,event.command.op,RemoteWire::Invalid,0};
   sendReceipt(r,event.epoch,event.handle);
   Serial.printf("[REMOTE] request=%lu op=%u status=%u\n",(unsigned long)r.id,r.op,r.status);
  }
  RemoteWire::Receipt expired{};
  while(remoteSession(handledEpoch,handle)&&remoteQueue.expireOne(now,expired))sendReceipt(expired,handledEpoch,handle);
 }


 // Reconfigure the passive scanner only when the priority state changes.
 // Keep 20% outside G2; use 50% during a bounded handshake if thermally normal.
 uint16_t scanWindow=20;uint32_t scanRetryAt=0;
 void updateGroupScan(uint32_t now){
  const bool ackGrace=confirmed.phase()==Confirmed::Started&&int32_t(now-confirmed.startAt())<3000;
  const uint16_t want=(confirmed.busy()||confirmed.hasTx(now)||ackGrace)&&Power::thermal==Power::Thermal::Normal?50:20;
  auto* scan=NimBLEDevice::getScan();if(!scan)return;
  if(scanRetryAt&&!due(now,scanRetryAt))return;
  scanRetryAt=now+2000;
  if(scanWindow==want&&scan->isScanning())return;
  scan->setWindow(want);
  if(scan->start(0,false,true)){scanWindow=want;Serial.printf("[CONFIRMED] scan=%u%%\n",unsigned(want));return;}
  Serial.println("[CONFIRMED] scan reconfigure failed; restore 20%");
  scan->setWindow(20);
  if(scan->start(0,false,true))scanWindow=20;
  else Serial.println("[RADIO] scan restart failed; retry scheduled");
 }
 uint16_t sequence=0;
 NimBLEAdvertising* advertising=nullptr;
 bool groupAdvertised=false;
 uint8_t lastGroupBytes[GroupSeqWire::size]{};
 class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* device) override {
   if(!inbox || !device->haveManufacturerData())return;
   auto data=device->getManufacturerData();
   Event e{};
   const auto* bytes=reinterpret_cast<const uint8_t*>(data.data());
   if(Protocol::decodeBLE(bytes,data.size(),e)){Received item{e,true,false,1};xQueueSend(inbox,&item,0);return;}
   GroupEvent g{};g.receivedAt=millis();
   if(groupInbox&&GroupSeqWire::decode(bytes,data.size(),g.frame)){xQueueSend(groupInbox,&g,0);return;}
   MeshEvent m{};m.receivedAt=g.receivedAt;
   if(meshInbox&&MeshWire::decode(bytes,data.size(),m.frame)){xQueueSend(meshInbox,&m,0);return;}
   CollectiveEvent c{};c.receivedAt=g.receivedAt;
   if(collectiveInbox&&CollectiveWire::decode(bytes,data.size(),c.frame,Profile::collectiveKey)){xQueueSend(collectiveInbox,&c,0);return;}
   GroupTextEvent t{};t.receivedAt=g.receivedAt;
   if(textInbox&&GroupTextWire::decode(bytes,data.size(),t.frame,Profile::collectiveKey)){xQueueSend(textInbox,&t,0);return;}
   ConfirmedEvent g2{};g2.receivedAt=millis();
   if(confirmedInbox&&ConfirmedWire::decode(bytes,data.size(),g2.frame,Profile::collectiveKey)){xQueueSend(confirmedInbox,&g2,0);return;}
   AssetMeshEvent ga{};ga.receivedAt=g.receivedAt;
   if(assetMeshInbox&&AssetMeshWire::decode(bytes,data.size(),ga.frame,Profile::collectiveKey)){xQueueSend(assetMeshInbox,&ga,0);return;}
   AliasEvent a{};a.at=g.receivedAt;
   if(aliasInbox&&AliasWire::decode(bytes,data.size(),a.frame))xQueueSend(aliasInbox,&a,0);
  }
 };
 static inline ScanCallbacks scanCallbacks;
 bool sendGroup(const GroupSeqWire::Frame& g,uint32_t now){
  if(meshInbox&&canMesh(g.target,now)){
   bool remote=!directPeer(g.target,now);
   if(groupTxSession!=g.session||groupTxType!=g.type||memcmp(groupTxTarget,g.target,6)){
    groupTxSession=g.session;groupTxType=g.type;memcpy(groupTxTarget,g.target,6);groupNextMesh=now+2200;
   }
   if(remote||due(now,groupNextMesh)){
    const bool queued=router.submit(MeshWire::fromGroup(g,++meshSequence),now);
    groupNextMesh=now+3000;
    if(remote)return queued;
   }
  }
  uint8_t bytes[GroupSeqWire::size];
  if(!GroupSeqWire::encode(g,bytes,sizeof(bytes)))return false;
  // BLE already repeats the current advertisement; do not restart for identical retries.
  if(groupAdvertised&&advertisedConnectable==canPhoneConnect()&&advertising->isAdvertising()&&!memcmp(bytes,lastGroupBytes,sizeof(bytes)))return true;
  NimBLEAdvertisementData data;
  if(!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return false;
  groupAdvertised=publishBLE(data);
  if(groupAdvertised){memcpy(lastGroupBytes,bytes,sizeof(bytes));lastGroupAt=now;}
  return groupAdvertised;
 }
 void finishMesh(uint32_t now){
  if(meshOnAir&&due(now,meshHoldUntil)){
   // Especially important for Arm: never leave an old countdown on air.
   advertising->stop();meshOnAir=false;groupAdvertised=false;
   // Fill the old silent interval with a connectable service advertisement,
   // not an expired mesh countdown. No slot is reserved: next network TX
   // can overwrite it immediately according to the unchanged scheduler.
   if(!urgentPending(now)&&canPhoneConnect()&&!publishDiscovery())Serial.println("[REMOTE] gap discovery failed");
  }
 }
 void receiveMesh(uint32_t now,bool busy){
  if(!meshInbox)return;
  MeshEvent me{};
  for(int n=0;n<24&&xQueueReceive(meshInbox,&me,0)==pdTRUE;++n){
   const auto& f=me.frame;
   if(collectiveBusy()&&f.type!=MeshWire::Presence)continue;
   if(!router.receive(f,now,me.receivedAt))continue;
   ++meshRx;observePeer(f.origin,now,f.hops==0,true,uint8_t(f.hops+1),busy);
   if(MeshWire::group(f)){
    GroupEvent ge{};ge.receivedAt=me.receivedAt;ge.viaMesh=true;
    if(groupInbox&&MeshWire::toGroup(f,ge.frame))xQueueSend(groupInbox,&ge,0);
   }else if(f.type!=MeshWire::Presence&&MeshWire::equal(f.target,own)){
    Received event{MeshWire::toPacket(f),f.hops==0,true,uint8_t(f.hops+1)};
    xQueueSend(inbox,&event,0);
    Serial.printf("[MESH] delivery type=%u links=%u origin=%02X%02X%02X id=%lu\n",f.type,unsigned(f.hops+1),f.origin[3],f.origin[4],f.origin[5],(unsigned long)f.id);
   }
  }
 }
 void cancelDialogue(uint32_t now){
  if(active()&&transaction)remember(partner,transaction);
  pending=waiting=answering=acking=deferredAnswer=deferredOutgoing=replyAcked=questionShown=false;
  notice[0]=noticePeer[0]=0;noticePhrase=0;noticeDuration=0;
  agreedActivity={};nextSend=now;router.cancelOwnSocial();
 }
 void preemptSocialForCollective(uint32_t now){
  if(active()||group.busy()||noticeActive(now))Serial.println("[COLLECTIVE] interrupted previous social event");
  cancelDialogue(now);groupActivity={};group.cancel();
  // Do not overwrite an in-flight mesh radio dwell; stale local advertising
  // will be replaced by the high-priority collective or next heartbeat.
  groupAdvertised=false;baseSent=false;
  // The incoming/user event has priority over an existing routine dwell or
  // a discovery packet. Preserve the GATT connection; stop advertising only.
  if(meshOnAir||remoteOnAir)advertising->stop();
  meshOnAir=false;remoteOnAir=false;meshClock=false;
  router.cancelSocial();nextSend=now;
 }
 static bool earlierEvent(const uint8_t* a,uint32_t aid,const uint8_t* b,uint32_t bid){
  const int cmp=memcmp(a,b,6);return cmp<0||(cmp==0&&aid<bid);
 }
 void receiveCollective(uint32_t now){
  if(!collectiveInbox)return;
  if(collectivePlaying&&due(now,collectiveReleaseAt)){
   collectivePlaying=false;resumeAfterCollective(now);
   Serial.println("[COLLECTIVE] lock released");
  }
  if(collective.expire(now)){resumeAfterCollective(now);Serial.println("[COLLECTIVE] missed start; cancelled");}
  if(groupText.expire(now)){resumeAfterCollective(now);Serial.println("[GROUP TEXT] missed or incomplete; cancelled");}
  const bool wasConfirmed=confirmed.busy();const auto prior=confirmed.phase();
  confirmed.tick(now);
  if(wasConfirmed&&!confirmed.busy()){resumeAfterCollective(now);Serial.println("[CONFIRMED] timeout/abort");}
  if(prior!=confirmed.phase()){
   refreshRemoteInfo();
   const auto r=confirmed.report(now);Serial.printf("[CONFIRMED] phase=%u ready=%u/%u ack=%u\n",r.phase,r.ready,r.expected,r.acked);
   if(r.phase==Confirmed::Aborted){
    uint8_t missing[48][6]{};const unsigned n=confirmed.missingReady(missing,48);
    for(unsigned i=0;i<n;++i)Serial.printf("[CONFIRMED] missing READY: %02X%02X%02X\n",missing[i][3],missing[i][4],missing[i][5]);
   }
  }
  ConfirmedEvent g2{};
  for(unsigned i=0;confirmedInbox&&i<64&&xQueueReceive(confirmedInbox,&g2,0)==pdTRUE;++i){
   const bool before=confirmed.busy();const auto reportBefore=confirmed.report(now);
   // We may hear a partner's READY/ACK even when the corresponding PREPARE
   // was lost locally. Do not keep waiting for a peer that is now in another
   // group. This does not claim participation or manufacture READY.
   if(waiting&&int32_t(now-g2.receivedAt)<=1500&&MeshWire::equal(g2.frame.sender,partner)&&
      (g2.frame.type==ConfirmedWire::Ready||g2.frame.type==ConfirmedWire::Ack||g2.frame.type==ConfirmedWire::Commit)){
    cancelDialogue(now);schedule(now);Serial.println("[DIALOG] partner joined confirmed group; stop waiting");
   }
   const bool allow=!collectivePlaying&&!collective.busy()&&!groupText.busy()&&Power::thermal!=Power::Thermal::Hot;
   // Even if autonomous dialogue/actor is occupied, the first valid PREPARE reserves it.
   if(confirmed.receive(g2.frame,now,g2.receivedAt,allow)&&!before&&confirmed.busy()){
    preemptSocialForCollective(now);
    Serial.printf("[CONFIRMED] prepare id=%lu\n",(unsigned long)g2.frame.id);
   }
   if(before&&!confirmed.busy()){resumeAfterCollective(now);Serial.println("[CONFIRMED] cancelled");}
   const auto reportAfter=confirmed.report(now);
   if(reportAfter.request&&(reportAfter.ready!=reportBefore.ready||reportAfter.acked!=reportBefore.acked||reportAfter.phase!=reportBefore.phase)){
    Serial.printf("[CONFIRMED] phase=%u READY=%u/%u ACK=%u\n",reportAfter.phase,reportAfter.ready,reportAfter.expected,reportAfter.acked);
    refreshRemoteInfo();
   }
  }
  // If this drawing already exists in a local persistent slot, verify its
  // hash and reuse it. The remote RAM cache is managed inside Confirmed.
  if(confirmed.phase()==Confirmed::Preparing&&!confirmed.assetBitmap()&&confirmed.assetId()){
   for(const auto& r:Assets::records)if(r.used&&!memcmp(r.id,confirmed.assetId(),RemoteWire::AssetWire::idSize)){
    if(confirmed.provideAsset(r.bitmap,now))Serial.println("[ASSET GROUP] reused local slot");break;
   }
  }
  AssetMeshEvent ga{};
  for(unsigned i=0;assetMeshInbox&&i<64&&xQueueReceive(assetMeshInbox,&ga,0)==pdTRUE;++i){
   const bool had=confirmed.assetBitmap()!=nullptr;
   if(confirmed.receiveAsset(ga.frame,now,ga.receivedAt)&&!had&&confirmed.assetBitmap())
    Serial.println("[ASSET GROUP] complete bitmap verified");
  }
  CollectiveEvent c{};
  for(unsigned i=0;i<24&&xQueueReceive(collectiveInbox,&c,0)==pdTRUE;++i){
   if(confirmed.busy()||collectivePlaying||(groupText.busy()&&(due(now,groupText.startAt())||!earlierEvent(c.frame.origin,c.frame.id,groupText.event().origin,groupText.event().id)))){collective.ignore(c.frame,now);continue;}
   const bool changed=!collective.busy()||collective.event().id!=c.frame.id||!MeshWire::equal(collective.event().origin,c.frame.origin);
   if(collective.receive(c.frame,now,c.receivedAt)&&changed){
    groupText.cancel(now);
    preemptSocialForCollective(now);
    Serial.printf("[COLLECTIVE] RX id=%lu action=%u hops=%u start in %lu ms\n",(unsigned long)c.frame.id,c.frame.action,c.frame.hops,(unsigned long)(collective.startAt()-now));
   }
  }
  GroupTextEvent t{};
  for(unsigned i=0;textInbox&&i<48&&xQueueReceive(textInbox,&t,0)==pdTRUE;++i){
   if(confirmed.busy()||collectivePlaying||(collective.busy()&&(due(now,collective.startAt())||!earlierEvent(t.frame.origin,t.frame.id,collective.event().origin,collective.event().id)))){groupText.ignore(t.frame,now);continue;}
   const bool changed=!groupText.busy()||groupText.event().id!=t.frame.id||!MeshWire::equal(groupText.event().origin,t.frame.origin);
   if(groupText.receive(t.frame,now,t.receivedAt)&&changed){
    collective.cancel(now);preemptSocialForCollective(now);
    Serial.printf("[GROUP TEXT] RX id=%lu fragments=%u\n",(unsigned long)t.frame.id,t.frame.count);
   }
  }
 }
 bool urgentPending(uint32_t now) const{return confirmed.hasTx(now)||collective.hasPending(now)||groupText.hasPending(now);}
 void updateCollective(uint32_t now){
  if(!collectiveInbox||!radioFree(now)||(meshClock&&!due(now,meshNextAt)))return;
  if(confirmed.busy()||confirmed.hasTx(now)){
   ConfirmedWire::Frame g2{};
   if(confirmed.take(now,g2)){
    uint8_t bytes[ConfirmedWire::size];NimBLEAdvertisementData data;
    if(!ConfirmedWire::encode(g2,bytes,sizeof(bytes),Profile::collectiveKey)||!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return;
    groupAdvertised=false;if(!publishBLE(data,false,true)){Serial.printf("[CONFIRMED] TX failed type=%u round=%u\n",g2.type,g2.round);return;}
    meshOnAir=true;meshClock=true;
    const uint32_t remaining=uint32_t(g2.remaining)*10;
    meshHoldUntil=now+(remaining&&remaining<ConfirmedWire::holdMs?remaining:ConfirmedWire::holdMs);
    meshNextAt=meshHoldUntil+ConfirmedWire::gapMs;return;
   }
   AssetMeshWire::Frame ga{};
   if(!assetMeshInbox||!confirmed.takeAsset(now,ga))return;
   uint8_t bytes[AssetMeshWire::size];NimBLEAdvertisementData data;
   if(!AssetMeshWire::encode(ga,bytes,sizeof(bytes),Profile::collectiveKey)||!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return;
   groupAdvertised=false;if(!publishBLE(data,false,true)){Serial.println("[ASSET GROUP] TX failed; next wave/request may repair");return;}
   meshOnAir=true;meshClock=true;meshHoldUntil=now+AssetMeshWire::holdMs;meshNextAt=meshHoldUntil+AssetMeshWire::gapMs;return;
  }
  if(groupText.busy()){
   GroupTextWire::Frame t{};
   if(!groupText.take(now,t))return;
   uint8_t bytes[GroupTextWire::size];NimBLEAdvertisementData data;
   if(!GroupTextWire::encode(t,bytes,sizeof(bytes),Profile::collectiveKey)||!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return;
   groupAdvertised=false;
   if(!publishBLE(data,false,true))return;
   meshOnAir=true;meshClock=true;
   const uint32_t remaining=uint32_t(t.remaining)*10;
   meshHoldUntil=now+(remaining<GroupTextWire::holdMs?remaining:GroupTextWire::holdMs);
   meshNextAt=meshHoldUntil+GroupTextWire::gapMs;
   Serial.printf("[GROUP TEXT] %s id=%lu fragment=%u/%u hops=%u\n",t.hops?"relay":"TX",(unsigned long)t.id,t.index+1,t.count,t.hops);
   return;
  }
  CollectiveWire::Frame f{};
  if(!collective.take(now,f))return;
  uint8_t bytes[CollectiveWire::size];NimBLEAdvertisementData data;
  if(!CollectiveWire::encode(f,bytes,sizeof(bytes),Profile::collectiveKey)||!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return;
  groupAdvertised=false;
  if(!publishBLE(data,false,true)){Serial.println("[COLLECTIVE] TX failed; next wave may retry");return;}
  // Reuse the same nonblocking radio dwell/guard as PXM. Never advertise a stale countdown.
  meshOnAir=true;meshClock=true;
  const uint32_t remainingMs=uint32_t(f.remaining)*10;
  meshHoldUntil=now+(remainingMs<CollectiveWire::holdMs?remainingMs:CollectiveWire::holdMs);
  meshNextAt=meshHoldUntil+CollectiveWire::gapMs;
  Serial.printf("[COLLECTIVE] %s id=%lu wave=%u hops=%u remaining=%u\n",f.hops?"relay":"TX",(unsigned long)f.id,f.wave,f.hops,f.remaining);
 }
 void receiveAliases(uint32_t now){
  AliasEvent e{};for(unsigned i=0;aliasInbox&&i<32&&xQueueReceive(aliasInbox,&e,0)==pdTRUE;++i){
   auto& f=e.frame;if(int32_t(now-e.at)>4000||MeshWire::equal(f.mac,own))continue;
   // Suppress a pending duplicate when another node has already relayed it.
   for(auto& r:aliasRelay)if(r.used&&MeshWire::equal(r.frame.mac,f.mac)&&r.frame.hash==f.hash&&r.frame.index==f.index&&f.hops>=r.frame.hops)r.used=false;
   auto* peer=findPeer(f.mac);if(!peer||(f.hops&&peer->direct))continue;
   bool forward=false;
   if(peer->alias.ingest(f,now,forward))Serial.printf("[NAME] %02X%02X%02X = %s\n",f.mac[3],f.mac[4],f.mac[5],peer->alias.name);
   if(!forward||!meshInbox)continue;
   // Bounded best-effort forwarding; never create a neighbor from metadata.
   AliasRelay* slot=nullptr;
   for(auto& r:aliasRelay){
    if(r.used&&MeshWire::equal(r.frame.mac,f.mac)){
     if(r.frame.hash!=f.hash)r.used=false;
     else if(r.frame.index==f.index){slot=&r;break;}
    }
    if((!r.used||now-r.at>30000)&&!slot)slot=&r;
   }
   if(slot){++f.hops;*slot={f,now,now+uint32_t(random(400,1801)),true};}
  }
 }
 void updateAliases(uint32_t now){
  if(!aliasInbox||Power::thermal!=Power::Thermal::Normal||active()||group.busy()||collectiveBusy()||urgentPending(now)
   ||!radioFree(now)||meshWantsRadio(now)||(meshClock&&!due(now,meshNextAt))||(baseSent&&now-lastBaseAt<1200))return;
  const auto& profile=Profile::settings;
  const uint32_t h=AliasWire::hash(reinterpret_cast<const uint8_t*>(profile.name),profile.nameLength);
  if(h!=aliasHash){aliasHash=h;aliasPart=0;aliasBurst=2;nextAliasAt=now;}
  AliasWire::Frame f{};AliasRelay* relay=nullptr;bool local=due(now,nextAliasAt);
  if(local)f=AliasWire::make(own,profile.name,profile.nameLength,aliasPart);
  else if(due(now,nextAliasRelayAt)){
   for(auto& r:aliasRelay)if(r.used){
    if(now-r.at>30000){r.used=false;continue;}
    if(due(now,r.readyAt)&&(!relay||int32_t(r.at-relay->at)<0))relay=&r;
   }
   if(relay)f=relay->frame;
  }
  if(!local&&!relay)return;
  uint8_t bytes[AliasWire::size];NimBLEAdvertisementData data;
  if(!AliasWire::encode(f,bytes,sizeof(bytes))||!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes))))return;
  groupAdvertised=false;
  if(!publishBLE(data,false,true)){if(local)nextAliasAt=now+2000;else nextAliasRelayAt=now+3000;return;}
  meshOnAir=true;meshClock=true;meshHoldUntil=now+1000;meshNextAt=now+1150;
  if(local){
   if(++aliasPart>=AliasWire::parts(profile.nameLength)){
    aliasPart=0;if(aliasBurst)--aliasBurst;
    nextAliasAt=now+(aliasBurst?random(5000,9001):random(25000,40001));
   }else nextAliasAt=now+random(1800,2601);
  }else{relay->used=false;nextAliasRelayAt=now+3500;}
 }
 bool meshWantsRadio(uint32_t now){
  return meshInbox&&radioFree(now)&&(!meshClock||due(now,meshNextAt))&&router.available(now);
 }
 void updateMesh(uint32_t now){
  if(!meshInbox||urgentPending(now))return;
  if(due(now,nextMeshPresence)){
   MeshWire::Frame p{};memcpy(p.origin,own,6);p.id=meshBoot;p.sequence=++meshSequence;
   router.submit(p,now);nextMeshPresence=now+random(12000,18001);
  }
  if(!meshWantsRadio(now)||(baseSent&&now-lastBaseAt<1000)||(groupAdvertised&&now-lastGroupAt<650))return;
  MeshWire::Frame f{};if(!router.take(now,f))return;
  uint8_t bytes[MeshWire::size];if(!MeshWire::encode(f,bytes,sizeof(bytes)))return;
  NimBLEAdvertisementData data;groupAdvertised=false;
  if(!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes)))||!publishBLE(data)){Serial.println("[MESH] TX failed");return;}
  meshOnAir=true;meshClock=true;meshHoldUntil=now+(f.type==MeshWire::Arm&&uint32_t(f.remaining)*10<Mesh::holdMs?uint32_t(f.remaining)*10:Mesh::holdMs);meshNextAt=meshHoldUntil+Mesh::gapMs;
  if(f.hops){
   ++meshRelay;
   if(f.type!=MeshWire::Presence)Serial.printf("[MESH] relay type=%u hop=%u %02X%02X%02X -> %02X%02X%02X id=%lu\n",f.type,f.hops,f.origin[3],f.origin[4],f.origin[5],f.target[3],f.target[4],f.target[5],(unsigned long)f.id);
  }else ++meshTx;
 }
#endif
 static void receive(const esp_now_recv_info_t* info,const uint8_t* data,int len){
  if(!info || !data || len<0 || !inbox) return;
  Event e{};
  if(!Protocol::decodePacket(data,size_t(len),e.packet))return;
  memcpy(e.mac,info->src_addr,6); Received item{e,true,false,1};xQueueSend(inbox,&item,0);
 }
 void show(uint16_t phraseId,uint32_t now,uint32_t duration=0){const char* text=Catalog::text(phraseId);noticePhrase=phraseId;++noticeToken;noticePeer[0]=0;snprintf(notice,sizeof(notice),"%s",text);noticeAt=now;noticeDuration=duration?duration:Screen::readingTime(notice);Serial.println(notice);}
 void showDialog(uint16_t phraseId,const uint8_t* mac,bool outgoing,uint32_t now,uint32_t duration=0){
  show(phraseId,now,duration);memcpy(noticeMac,mac,6);formatPeer(noticePeer,sizeof(noticePeer),mac,outgoing?'>':'<',now);
 }
 void presence(uint16_t phraseId,const uint8_t* mac,uint32_t now){showDialog(phraseId,mac,false,now);}
 bool send(uint8_t type,uint16_t d=0,const uint8_t* target=nullptr,uint32_t id=0){
  Packet p{};p.type=type;p.dialog=d;p.id=id;if(target)memcpy(p.target,target,6);
#if PIXEL_USE_BLE
  Event f{};memcpy(f.mac,own,6);f.packet=p;f.seq=++sequence;
  const auto now=millis();
  if(target&&meshInbox&&canMesh(target,now)){
   if(lastTxId!=id||lastTxType!=type){lastTxId=id;lastTxType=type;lastTxCount=0;}
   ++lastTxCount;
   // Direct v4 is always transmitted. Add mesh fallback on retries, or immediately for indirect peers.
   if(!directPeer(target,now)||meshDialogue||(type==Question?lastTxCount%2==0:lastTxCount%3==0))
    router.submit(MeshWire::fromPacket(f,++meshSequence),now);
  }
  uint8_t bytes[Protocol::bleSize];
  if(!Protocol::encodeBLE(f,bytes,sizeof(bytes)))return false;
  NimBLEAdvertisementData data;
  groupAdvertised=false;
  if(!data.setManufacturerData(std::string(reinterpret_cast<const char*>(bytes),sizeof(bytes)))||!publishBLE(data))return false;
  baseSent=true;lastBaseAt=millis();
  if(type!=Heartbeat){++tx;Serial.printf("[RADIO] TX type=%u id=%lu phrase=%u\n",type,(unsigned long)id,(unsigned)d);}
  return true;
#else
  const uint8_t broadcast[6]={255,255,255,255,255,255};
  uint8_t bytes[Protocol::packetSize];if(!Protocol::encodePacket(p,bytes,sizeof(bytes)))return false;
  bool ok=esp_now_send(broadcast,bytes,sizeof(bytes))==ESP_OK; if(ok&&type!=Heartbeat)++tx; return ok;
#endif
 }
 void schedule(uint32_t now){long base=Profile::scale(22000,8000,Profile::personality.energy);nextTalk=now+random(base,base*2+1);}
 void resumeAfterCollective(uint32_t now){nextTalk=now+random(2500,6501);scheduleGroup(now);nextSend=now;}
public:
 bool begin(){
  esp_read_mac(own,ESP_MAC_WIFI_STA);snprintf(deviceId,sizeof(deviceId),"%02X%02X%02X",own[3],own[4],own[5]);snprintf(identity,sizeof(identity),"PIXEL %02X%02X%02X",own[3],own[4],own[5]);Serial.printf("ID: %s\n",identity);
  inbox=xQueueCreate(64,sizeof(Received));if(!inbox)return false;
#if PIXEL_USE_BLE
  aliasInbox=xQueueCreate(32,sizeof(AliasEvent));if(!aliasInbox)Serial.println("[NAME] queue unavailable");
  if(meshEnabled()){meshInbox=xQueueCreate(64,sizeof(MeshEvent));if(meshInbox){router.begin(own);meshBoot=esp_random();if(!meshBoot)meshBoot=1;nextMeshPresence=millis()+random(1000,4001);}else Serial.println("[MESH] queue unavailable; direct only");}
  if(Profile::collectiveEvents&&Profile::contextualActions&&meshInbox){
   collectiveInbox=xQueueCreate(24,sizeof(CollectiveEvent));
   if(collectiveInbox){
    collective.begin(own);textInbox=xQueueCreate(48,sizeof(GroupTextEvent));
    if(textInbox)groupText.begin(own);else Serial.println("[GROUP TEXT] queue unavailable");
    confirmedInbox=xQueueCreate(64,sizeof(ConfirmedEvent));
    if(confirmedInbox){
     confirmed.begin(own);assetMeshInbox=xQueueCreate(64,sizeof(AssetMeshEvent));
     if(!assetMeshInbox)Serial.println("[ASSET GROUP] queue unavailable");
    }else Serial.println("[CONFIRMED] queue unavailable");
   }else Serial.println("[COLLECTIVE] queue unavailable");
  }
  if(groupsEnabled()){groupInbox=xQueueCreate(32,sizeof(GroupEvent));if(!groupInbox)Serial.println("[GROUP] queue unavailable; legacy-only");}
  WiFi.mode(WIFI_OFF);
  snprintf(remoteName,sizeof(remoteName),"PX%02X%02X%02X",own[3],own[4],own[5]);
  NimBLEDevice::init(Profile::remoteControl?remoteName:"");
  NimBLEDevice::setPower(0);
  advertising=NimBLEDevice::getAdvertising();
  if(Profile::remoteControl&&!beginRemote())Serial.println("[REMOTE] unavailable; normal radio continues");
  advertising->setMinInterval(160);advertising->setMaxInterval(240);
  auto* scan=NimBLEDevice::getScan();
  scan->setActiveScan(false);scan->setInterval(100);scan->setWindow(20);
  scan->setScanCallbacks(&scanCallbacks,true);scan->setMaxResults(0);
  if(!scan->start(0,false,true))return false;
  Serial.printf("[RADIO] BLE passive scan 20%%, TX 0 dBm requested, mesh=%s\n",meshInbox?"on":"off");
  if(canPhoneConnect()&&!publishDiscovery())Serial.println("[REMOTE] initial discovery failed");
#else
  if(!WiFi.mode(WIFI_STA)) return false; WiFi.setAutoReconnect(false);WiFi.disconnect();
  if(esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK) return false;
  Power::radio();
  if(esp_now_init()!=ESP_OK) return false;
  esp_now_peer_info_t broadcast{};memset(broadcast.peer_addr,0xff,6);broadcast.channel=channel;broadcast.ifidx=WIFI_IF_STA;
  if(esp_now_add_peer(&broadcast)!=ESP_OK || esp_now_register_recv_cb(receive)!=ESP_OK) return false;
#endif
  memory.begin();
#if PIXEL_USE_BLE
  refreshRemoteDiagnostics();
#endif
  serialId=esp_random();nextSend=millis()+random(100,1000);nextTalk=millis()+random(10000,20001);group.begin(own);nextGroup=millis()+(Profile::groupTestActive?random(2500,6001):random(30000,60001));ready=true;return true;
 }
 bool dialogueOrGroupBusy() const{return active()||group.busy();}
 bool collectiveBusy() const{
#if PIXEL_USE_BLE
  return collectiveInbox&&(confirmed.busy()||collective.busy()||groupText.busy()||collectivePlaying);
#else
  return false;
#endif
 }
 unsigned collectiveCountdown(uint32_t now) const{
#if PIXEL_USE_BLE
  if(confirmed.busy()){
   // Follower does not know the owner's PREPARE cutoff: display WAIT
   // until COMMIT, then show the actual common launch countdown.
   if(confirmed.phase()==Confirmed::Preparing&&!confirmed.isOwner())return 0;
   uint32_t end=confirmed.phaseDeadline();
   if(int32_t(end-now)>0)return unsigned((end-now+999)/1000);
  }
  if(textInbox&&groupText.busy()&&int32_t(groupText.startAt()-now)>0)return unsigned((groupText.startAt()-now+999)/1000);
  if(collectiveInbox&&collective.busy()&&int32_t(collective.startAt()-now)>0)
   return unsigned((collective.startAt()-now+999)/1000);
#else
  (void)now;
#endif
  return 0;
 }
 const char* collectiveTitle() const{
  #if PIXEL_USE_BLE
  if(confirmed.busy()){
   if(confirmed.phase()==Confirmed::Preparing){
    switch(Profile::language){
     case Language::Russian:return "Ожидание готовности";
     case Language::Spanish:return "Preparando grupo";
     case Language::Kazakh:return "Топ дайындалуда";
     default:return "Group preparing";
    }
   }
   switch(Profile::language){
    case Language::Russian:return "Группа готова";
    case Language::Spanish:return "Grupo listo";
    case Language::Kazakh:return "Топ дайын";
    default:return "Group committed";
   }
  }
  if(textInbox&&groupText.busy()){
   switch(Profile::language){
    case Language::Russian:return "Общий текст";
    case Language::Spanish:return "Mensaje grupal";
    case Language::Kazakh:return "Ортақ мәтін";
    default:return "Group message";
   }
  }
  if(!collectiveInbox||!collective.busy())return nullptr;
#else
  return nullptr;
#endif
  switch(Profile::language){
   case Language::Russian:return "Общее событие";
   case Language::Spanish:return "Evento grupal";
   case Language::Kazakh:return "Ортақ әрекет";
   default:return "Group event";
  }
 }
 bool reserved() const{return dialogueOrGroupBusy()||collectiveBusy();}
 // Called exclusively for an authenticated, decoded GATT command in loop().
 uint8_t startConfirmed(const RemoteWire::Command& c,uint32_t now){
#if PIXEL_USE_BLE
  if(!confirmedInbox)return RemoteWire::Unsupported;
  if(!remoteSession(handledEpoch,remoteHandle.load())||Power::thermal==Power::Thermal::Hot)return RemoteWire::Unavailable;
  if(collectiveBusy()||confirmed.hasTx(now))return RemoteWire::Busy;
  uint8_t members[48][6];unsigned n=0;
  for(const auto& p:peers)if(p.used&&(p.direct||p.mesh)){memcpy(members[n++],p.mac,6);}
  uint32_t id=++serialId;if(!id)id=++serialId;
  if(c.op==RemoteWire::ConfirmedAsset){
   if(!assetMeshInbox||!assetAvailable())return RemoteWire::Unsupported;
   if(!RemoteWire::valid(c))return RemoteWire::Invalid;
   const auto& record=Assets::records[c.payload[0]];
   if(!record.used)return RemoteWire::Unavailable;
   if(!confirmed.startAsset(c,record,id,now,members,n))return RemoteWire::Invalid;
  }else if(!confirmed.start(c,id,now,members,n))return RemoteWire::Invalid;
  preemptSocialForCollective(now);refreshRemoteInfo();
  Serial.printf("[CONFIRMED] started id=%lu required=%u\n",(unsigned long)id,n);
  return RemoteWire::Applied;
#else
  (void)c;(void)now;return RemoteWire::Unsupported;
#endif
 }
 uint8_t startCollective(uint8_t action,uint32_t now){
#if PIXEL_USE_BLE
  if(!collectiveInbox)return RemoteWire::Unsupported;
  if(!remoteSession(handledEpoch,remoteHandle.load()))return RemoteWire::Unavailable;
  if(Power::thermal==Power::Thermal::Hot)return RemoteWire::Unavailable;
  if(collectiveBusy())return RemoteWire::Busy;
  uint32_t id=++serialId;if(!id)id=++serialId;
  if(!collective.start(action,id,now))return RemoteWire::Invalid;
  preemptSocialForCollective(now);
  Serial.printf("[COLLECTIVE] scheduled id=%lu action=%u known-neighbors=%u\n",(unsigned long)id,action,count());
  return RemoteWire::Applied;
#else
  (void)action;(void)now;return RemoteWire::Unsupported;
#endif
 }
 uint8_t startCollectiveText(const RemoteWire::Command& c,uint32_t now){
#if PIXEL_USE_BLE
  if(!textInbox)return RemoteWire::Unsupported;
  if(!remoteSession(handledEpoch,remoteHandle.load())||Power::thermal==Power::Thermal::Hot)return RemoteWire::Unavailable;
  if(collectiveBusy())return RemoteWire::Busy;
  uint32_t id=++serialId;if(!id)id=++serialId;
  if(!groupText.start(c,id,now))return RemoteWire::Invalid;
  preemptSocialForCollective(now);
  Serial.printf("[GROUP TEXT] scheduled id=%lu bytes=%u lead=%lu ms\n",(unsigned long)id,c.length,(unsigned long)GroupTextWire::plannedLeadMs(c.length));
  return RemoteWire::Applied;
#else
  (void)c;(void)now;return RemoteWire::Unsupported;
#endif
 }
 bool takeCollectiveAsset(uint32_t now,bool idle,RemotePresentation& view){
#if PIXEL_USE_BLE
  RemoteWire::Command c{};
  if(confirmed.assetBitmap()&&confirmed.launch(now,idle,RemoteWire::ConfirmedAsset,c)){
   view.showAssetBitmap(confirmed.assetBitmap(),c.duration,now);
   collectivePlaying=true;collectiveReleaseAt=now+uint32_t(c.duration)*1000+1000;
   Serial.printf("[ASSET GROUP] display id=%lu seconds=%u\n",(unsigned long)c.id,c.duration);
   return true;
  }
#else
  (void)now;(void)idle;(void)view;
#endif
  return false;
 }
 bool takeCollectiveText(uint32_t now,bool idle,RemoteWire::Command& c){
#if PIXEL_USE_BLE
  const bool available=idle;
  if(confirmed.launch(now,available,RemoteWire::Mood,c)){
   collectivePlaying=true;collectiveReleaseAt=now+uint32_t(c.duration)*1000+1000;
   return true;
  }
  if(confirmed.launch(now,available,RemoteWire::Text,c)||(textInbox&&groupText.launch(now,available,c))){
   char text[RemoteWire::maxGroupText+1]{};
   memcpy(text,c.payload,c.length);
   collectivePlaying=true;collectiveReleaseAt=now+Screen::readingTime(text,c.duration?uint32_t(c.duration)*1000:10000,true)+1000;
   Serial.printf("[GROUP TEXT] display id=%lu bytes=%u\n",(unsigned long)c.id,c.length);
   return true;
  }
#else
  (void)now;(void)idle;(void)c;
#endif
  return false;
 }
 Action::Intent takeCollectiveActivity(uint32_t now,bool idle){
#if PIXEL_USE_BLE
  RemoteWire::Command g2{};
  if(confirmed.launch(now,idle,RemoteWire::Action,g2)){
   Action::Intent intent{};intent.kind=static_cast<Action::Kind>(g2.payload[0]);intent.origin=Action::Origin::Collective;intent.transaction=g2.id;
   memcpy(intent.peer,confirmed.leader(),6);collectivePlaying=true;collectiveReleaseAt=now+Action::lifetime(intent.kind)+1000;return intent;
  }
  CollectiveWire::Frame f{};
  if(collectiveInbox&&collective.launch(now,idle,f)){
   Action::Intent intent{};intent.kind=static_cast<Action::Kind>(f.action);intent.origin=Action::Origin::Collective;intent.transaction=f.id;
   memcpy(intent.peer,f.origin,6);
   collectivePlaying=true;collectiveReleaseAt=now+Action::lifetime(intent.kind)+1000;
   Serial.printf("[COLLECTIVE] lock until %lu\n",(unsigned long)collectiveReleaseAt);
   return intent;
  }
#else
  (void)now;(void)idle;
#endif
  return {};
 }
 bool groupBusy() const{return group.busy();}
 uint8_t groupCount() const{return group.participants();}
 const char* groupTitle() const{return group.busy()?Catalog::text(group.question()):nullptr;}
 Action::Intent takeGroupActivity(){auto value=groupActivity;groupActivity={};return value;}
 const char* name(uint32_t now) const{
  // Named devices periodically show their unchanged six-character ID.
  return Profile::settings.nameLength?(now%30000<5000?deviceId:Profile::settings.name):identity;
 }
 const char* id() const{return deviceId;}
 void formatPeer(char* out,size_t n,const uint8_t* mac,char arrow,uint32_t now)const{
  for(const auto& p:peers)if(p.used&&MeshWire::equal(p.mac,mac)){
   if(const char* alias=p.alias.get(now)){snprintf(out,n,"%c %s",arrow,alias);return;}break;
  }
  snprintf(out,n,"%c %02X%02X%02X",arrow,mac[3],mac[4],mac[5]);
 }
 const char* message(uint32_t now) const{return noticeActive(now)?notice:(waiting?waitingText():nullptr);}
 uint16_t messagePhrase(uint32_t now) const{return noticeActive(now)?noticePhrase:0;}
 uint32_t messageToken() const{return noticeToken;}
 Action::Intent takeAgreement(){auto value=agreedActivity;agreedActivity={};return value;}
 int peerAffinity(const uint8_t* mac){return memory.affinity(mac);}
 const char* messagePeer(uint32_t now) const{return message(now)&&noticePeer[0]?noticePeer:nullptr;}
 int messageAffinity(uint32_t now){return messagePeer(now)?memory.affinity(noticeMac):0;}
 unsigned count() const{unsigned n=0;for(const auto &p:peers) if(p.used) ++n;return n;}
 unsigned directCount() const{unsigned n=0;for(const auto& p:peers)if(p.used&&p.direct)++n;return n;}
 // Called once per loop before social arbitration. A request is never executed
 // by the radio callback, and a disconnect invalidates not-yet-applied commands.
 void pollRemote(uint32_t now){
#if PIXEL_USE_BLE
  if(ready)tickRemote(now);
#endif
 }
 bool otaReady()const{
#if PIXEL_USE_BLE
  return remoteAvailable&&otaStatus&&otaInbox;
#else
  return false;
#endif
 }
 bool otaBusy()const{
#if PIXEL_USE_BLE
  return ota.busy();
#else
  return false;
#endif
 }
 unsigned otaPercent()const{
#if PIXEL_USE_BLE
  return ota.size()?unsigned(uint64_t(ota.received())*100/ota.size()):0;
#else
  return 0;
#endif
 }
 uint8_t otaPhase()const{
#if PIXEL_USE_BLE
  return ota.phase();
#else
  return 0;
#endif
 }
 bool remotePending() const{
#if PIXEL_USE_BLE
  return remoteAvailable&&remoteSession(handledEpoch,remoteHandle.load())&&remoteQueue.pending();
#else
  return false;
#endif
 }
 const RemoteWire::Command* remoteCommand() const{
#if PIXEL_USE_BLE
  return remotePending()?remoteQueue.front():nullptr;
#else
  return nullptr;
#endif
 }
 uint32_t remotePinCode() const{
#if PIXEL_USE_BLE
  const uint32_t pin=remotePin.load();
  if(remoteAvailable&&remoteHandle.load()!=noConnection&&!remoteAuthorized.load())return pin;
#endif
  return 0;
 }
 bool assetAvailable() const{
#if PIXEL_USE_BLE
  return remoteAsset&&Assets::ready;
#else
  return false;
#endif
 }
 uint8_t assetCommand(const RemoteWire::Command& c,uint32_t now){
#if PIXEL_USE_BLE
  using namespace RemoteWire;namespace W=AssetWire;
  if(!assetAvailable())return Unsupported;
  if(!valid(c))return Invalid;
  const uint8_t slot=c.payload[0];
  if(c.op==AssetRead)return refreshAssetPage(slot,c.payload[1])?Applied:Unavailable;
  if(collectiveBusy())return Busy;
  if(c.op==AssetBegin)return Assets::upload.begin(slot,c.payload+1,c.payload+1+W::idSize,c.length-1-W::idSize,now)?Applied:Invalid;
  if(c.op==AssetChunk)return Assets::upload.part(slot,c.payload[1],c.payload+2,now)?Applied:Conflict;
  if(c.op==AssetCommit){
   const auto* r=Assets::upload.complete(slot,c.payload+1,now);
   if(!r)return Invalid;
   if(!Assets::save(slot,*r))return Unavailable;
   Assets::upload.clear();refreshAssetPage(slot,0);refreshRemoteInfo();return Applied;
  }
  if(c.op==AssetDelete){
   if(!Assets::erase(slot))return Unavailable;
   Assets::upload.clear();refreshAssetPage(slot,0);refreshRemoteInfo();return Applied;
  }
#else
  (void)c;(void)now;
#endif
  return RemoteWire::Unsupported;
 }
 void profileChanged(){
#if PIXEL_USE_BLE
  refreshRemoteProfile();refreshRemoteInfo();
#endif
 }
 void finishRemoteCommand(uint8_t status,uint8_t detail=0){
#if PIXEL_USE_BLE
  if(!remotePending())return;
  auto r=remoteQueue.finish(status,detail);sendReceipt(r,handledEpoch,remoteHandle.load());
  Serial.printf("[REMOTE] result=%lu op=%u status=%u\n",(unsigned long)r.id,r.op,r.status);
#else
  (void)status;(void)detail;
#endif
 }
 void update(uint32_t now,bool busy=false,Mood mood=Mood::Normal){
  if(!ready)return;
  const bool externalBusy=busy;busy=busy||group.busy();
#if PIXEL_USE_BLE
  finishMesh(now);finishRemoteAdvertising(now);receiveCollective(now);
  if(collectiveBusy()&&(active()||noticeActive(now)||group.busy()))preemptSocialForCollective(now);
  updateGroupScan(now);
  // A due collective wave wins over routine heartbeat, discovery, mesh and
  // autonomous group traffic. The radioFree snapshot is taken AFTER it.
  updateCollective(now);receiveMesh(now,busy||collectiveBusy());
  const bool freeRadio=radioFree(now)&&!urgentPending(now);
  // Apply Hot/recovery or connection mode transitions on the next normal
  // transmission; never extend an already-advertised mesh Arm countdown.
  if(freeRadio&&lastPhonePolicy!=canPhoneConnect()){
   groupAdvertised=false;nextSend=now;retryAt=now;
  }
#else
  const bool freeRadio=true;
#endif
  Received received{};
  for(int n=0;n<24&&xQueueReceive(inbox,&received,0)==pdTRUE;n++){
   const auto& e=received.frame;
   Peer* found=observePeer(e.mac,now,received.direct,received.mesh,received.links,busy||collectiveBusy());
   if(!found||e.packet.type==Heartbeat||memcmp(e.packet.target,own,6))continue;
   if(collectiveBusy()){if(e.packet.type==Question&&!known(e.mac,e.packet.id))remember(e.mac,e.packet.id);continue;}
   bool match=!memcmp(partner,e.mac,6)&&transaction==e.packet.id;
   if(e.packet.type==Question){
    if(known(e.mac,e.packet.id)||group.busy()||collectiveBusy())continue;
    if(waiting && !memcmp(partner,e.mac,6) && memcmp(own,e.mac,6)>0){waiting=false;notice[0]=noticePeer[0]=0;noticeDuration=0;Serial.println("[DIALOG] simultaneous question; yielding");}
    if(active())continue;
    memcpy(partner,e.mac,6);transaction=e.packet.id;dialog=e.packet.dialog;answerId=0;
    meshDialogue=received.mesh||(!directPeer(e.mac,now)&&canMesh(e.mac,now));pending=true;questionShown=false;deferredOutgoing=replyAcked=false;deadline=now+receiveWaitMs;++rx;
    Power::flash(0,0,10);Serial.printf("[RADIO] RX question id=%lu\n",(unsigned long)transaction);
   }else if(e.packet.type==Answer&&match&&Catalog::questionFor(e.packet.dialog)==dialog&&((waiting&&!due(now,deadline))||(acking&&answerId==e.packet.dialog))){
    if(waiting){answerId=e.packet.dialog;waiting=false;acking=true;meshDialogue=meshDialogue||received.mesh;deadline=now+(meshDialogue?18000:6500);retryAt=now;++rx;++completed;memory.dialog(partner,answerId);Power::flash(0,0,10);Serial.printf("[RADIO] RX answer: %s (after %lu ms)\n",Catalog::text(answerId),(unsigned long)(now-noticeAt));deferredAnswer=true;deferredOutgoing=false;}
   }else if(e.packet.type==Ack&&match&&answering&&answerId==e.packet.dialog){
    answering=false;++rx;++completed;memory.dialog(partner,answerId);replyAcked=true;if(!deferredAnswer)recordAgreement();remember(partner,transaction);nextSend=now;schedule(now);Serial.println("[RADIO] Answer acknowledged");
   }
  }
  #if PIXEL_USE_BLE
  receiveAliases(now);
  #endif
  for(auto &p:peers)if(p.used){
   uint32_t elapsed=p.seen-p.accounted;
   if(elapsed>=1000){memory.duration(p.mac,elapsed/1000);p.accounted+=(elapsed/1000)*1000;}
   // A short priority burst temporarily displaces heartbeat advertisements.
   if(p.direct&&now-p.directSeen>=timeout+(collectiveBusy()?70000u:0u))p.direct=false;
   if(p.mesh&&now-p.meshSeen>=Mesh::remoteTimeout+(collectiveBusy()?70000u:0u))p.mesh=false;
   if(!p.direct&&!p.mesh){p.used=false;if(!busy&&!active()&&!collectiveBusy()&&!message(now))presence(history.pick(301,20),p.mac,now);}
  }
  memory.update(now);
#if PIXEL_USE_BLE
  if(groupInbox){
   GroupEvent ge{};
   for(int n=0;n<16&&xQueueReceive(groupInbox,&ge,0)==pdTRUE;++n){
    const auto& g=ge.frame;
    if(collectiveBusy()){group.ignore(g);continue;}
    // A partner may be invited to a different autonomous group while this
    // device was waiting. Ready/Armed and Arm show that it has moved on.
    // Only cancel a dialogue involving that partner, not unrelated traffic.
    if(waiting&&int32_t(now-ge.receivedAt)<=1500&&
       ((MeshWire::equal(g.sender,partner)&&(g.type==GroupSeqWire::Ready||g.type==GroupSeqWire::Armed||g.type==GroupSeqWire::Arm))||
        (MeshWire::equal(g.target,partner)&&g.type==GroupSeqWire::Arm))){
     cancelDialogue(now);schedule(now);Serial.println("[DIALOG] partner joined autonomous group; stop waiting");
    }
    const auto previous=group.state();const auto previousId=group.sessionId();const auto previousCount=group.participants();const auto previousConfirmed=group.confirmed();
    const bool waitingOnly=waiting&&!pending&&!answering&&!acking&&!deferredAnswer;
    const bool available=!externalBusy&&!collectiveBusy()&&((!active()&&!message(now))||waitingOnly);
    group.receive(g,ge.receivedAt,now,available,!group.consider(g,available)||willingGroup(g,mood),ge.viaMesh);
    if(waitingOnly&&group.state()==Group::State::Following&&(previous!=Group::State::Following||group.sessionId()!=previousId)){
     cancelDialogue(now);Serial.println("[GROUP] accepted; previous dialogue cancelled");
    }
    if(group.state()!=previous||group.sessionId()!=previousId||group.participants()!=previousCount||group.confirmed()!=previousConfirmed)
     Serial.printf("[GROUP] state=%u session=%lu q=%u ready/total=%u armed=%u\n",(unsigned)group.state(),(unsigned long)group.sessionId(),(unsigned)group.question(),(unsigned)group.participants(),(unsigned)group.confirmed());
   }
   if(radioFree(now)&&!group.busy()&&!externalBusy&&!collectiveBusy()&&!active()&&!message(now)&&count()>=(Profile::groupTestActive?1u:2u)&&due(now,nextGroup)){
    constexpr uint8_t events[]={81,112,111,125,95,115,118};
    uint8_t question=Profile::groupTestActive?81:events[random(sizeof(events))];
    uint32_t id=++serialId;if(!id)id=++serialId;
    uint8_t candidates[48][6],links[48];unsigned candidateCount=0;
    for(const auto& p:peers)if(p.used){memcpy(candidates[candidateCount],p.mac,6);links[candidateCount++]=p.direct?1:(p.links<2?2:p.links);}
    if(group.startOffer(question,id,now,candidates,candidateCount,links))Serial.printf("[GROUP] offered q=%u session=%lu\n",(unsigned)question,(unsigned long)id);
   }
   busy=busy||group.busy();
  }
#endif
  if(pending&&due(now,deadline)){pending=false;remember(partner,transaction);++lost;schedule(now);Serial.println("[DIALOG] question expired before reply");}
  // Network response and OLED reading are independently timed. The recipient
  // sends immediately when it can present the question, then shows its answer
  // only after the question has remained on screen for the full reading time.
  if(pending&&!busy&&!questionShown&&!message(now)&&!collectiveBusy()){
   questionShown=true;
   showDialog(dialog,partner,false,now);
   pending=false;answerId=Dialogue::answer(dialog,mood,history,memory.affinity(partner));
   answering=true;deferredAnswer=true;deferredOutgoing=true;replyAcked=false;
   deadline=now+(meshDialogue?18000:9000);retryAt=now;
  }
  if(deferredAnswer&&!noticeActive(now)&&!collectiveBusy()){
   const bool outgoing=deferredOutgoing;deferredAnswer=deferredOutgoing=false;
   showDialog(answerId,partner,outgoing,now);
   if(!outgoing||replyAcked)recordAgreement();
  }
  if((waiting||answering||acking)&&due(now,deadline)){
   if(!acking){++lost;Serial.println("[RADIO] Dialog timeout");}
   if(waiting){
    // End the visible transaction as well. Late answers cannot resurrect it.
    snprintf(notice,sizeof(notice),"%s",timeoutText());noticeAt=now;noticeDuration=5000;noticePhrase=0;++noticeToken;
   }
   if(answering)remember(partner,transaction);
   waiting=answering=acking=false;nextSend=now;schedule(now);
  }
  if(freeRadio&&(waiting||answering||acking)&&due(now,retryAt)){
   if(!send(waiting?Question:answering?Answer:Ack,waiting?dialog:answerId,partner,transaction))Serial.println("[RADIO] TX failed");
   ++retries;retryAt=now+(meshDialogue?2400:1800);
  }
  // Never overwrite a dialog advertisement with a heartbeat.
  if(freeRadio&&!waiting&&!answering&&!acking&&due(now,nextSend)){const bool sent=send(Heartbeat);nextSend=now+(sent?random(Power::heartbeatMin,Power::heartbeatMax+1):1000);}
#if PIXEL_USE_BLE
  updateRemoteAdvertising(now);
  updateMesh(now);updateAliases(now);
  if(groupInbox&&!collectiveBusy()){
   const bool wasGroup=group.busy();const auto confirmed=group.confirmed();
   const bool transportFree=!waiting&&!answering&&!acking&&radioFree(now)&&!meshWantsRadio(now)&&(!baseSent||int32_t(now-lastBaseAt)>=1000);
   const auto result=group.update(now,transportFree);
   if(result.send){
    if(!sendGroup(result.frame,now))Serial.println("[GROUP] TX failed");
    else if(result.frame.type==GroupSeqWire::Prepare||result.frame.type==GroupSeqWire::Arm){
     static uint32_t loggedSession=0;static uint8_t loggedType=0,loggedTarget[6]{};
     if(loggedSession!=result.frame.session||loggedType!=result.frame.type||memcmp(loggedTarget,result.frame.target,6)){
      loggedSession=result.frame.session;loggedType=result.frame.type;memcpy(loggedTarget,result.frame.target,6);
      Serial.printf("[GROUP] %s -> %02X%02X%02X session=%lu\n",loggedType==GroupSeqWire::Prepare?"prepare":"arm",loggedTarget[3],loggedTarget[4],loggedTarget[5],(unsigned long)loggedSession);
     }
    }
   }
   if(result.launch.kind!=Action::Kind::None){
    groupActivity=result.launch;busy=true;
    Serial.printf("[GROUP] start session=%lu participants=%u armed-acks=%u\n",(unsigned long)result.launch.transaction,(unsigned)result.launch.participants,(unsigned)confirmed);
   }
   if(wasGroup&&!group.busy()){
    scheduleGroup(now);nextSend=now;
    if(result.abandoned)Serial.println("[GROUP] no agreement / timeout; return to legacy");
   }
  }
#endif
  if(freeRadio
#if PIXEL_USE_BLE
   &&radioFree(now)
#endif
   &&!busy&&!active()&&!collectiveBusy()&&!message(now)&&count()&&due(now,nextTalk)&&!(Profile::groupTestActive&&groupsEnabled())){
   const bool preferRemote=Profile::meshPreferRemote&&count()>directCount();
   unsigned total=0;for(auto &p:peers)if(p.used&&(!preferRemote||!p.direct))total+=memory.weight(p.mac);
   unsigned pick=random(total);for(auto &p:peers)if(p.used&&(!preferRemote||!p.direct)){unsigned w=memory.weight(p.mac);if(pick<w){memcpy(partner,p.mac,6);break;}pick-=w;}
   Serial.printf("[REL] selected %02X%02X%02X affinity=%d path=%s\n",partner[3],partner[4],partner[5],memory.affinity(partner),directPeer(partner,now)?"direct":"mesh");
   dialog=Profile::coffeeDialogueTest?81:history.pick(Protocol::questionBase,Protocol::questionCount);answerId=0;transaction=++serialId;if(!transaction)transaction=++serialId;meshDialogue=canMesh(partner,now)&&!directPeer(partner,now);waiting=true;deadline=now+questionWait(dialog,meshDialogue);retryAt=now+(meshDialogue?2400:1800);
   if(!send(Question,dialog,partner,transaction))Serial.println("[RADIO] TX failed");
   showDialog(dialog,partner,true,now);Power::flash(8,0,10);
  }
  if(now-statsAt>=30000){statsAt=now;
#if PIXEL_USE_BLE
   if(meshInbox)Serial.printf("[MESH] neighbors=%u direct=%u indirect=%u tx=%lu relay=%lu rx=%lu\n",count(),directCount(),count()-directCount(),(unsigned long)meshTx,(unsigned long)meshRelay,(unsigned long)meshRx);
#endif
Serial.printf("[STATS] TX=%lu RX=%lu repeats=%lu lost=%lu completed=%lu\n",(unsigned long)tx,(unsigned long)rx,(unsigned long)retries,(unsigned long)lost,(unsigned long)completed);}
 }
};
