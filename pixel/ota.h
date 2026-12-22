// SPDX-License-Identifier: GPL-3.0-only
// PIXEL OTA transport. Independent of all inter-device wire protocols.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace PixelOTA {
constexpr uint8_t version=1,maxChunk=96,statusSize=24,maxPacket=10+maxChunk;
constexpr uint32_t slotSize=0x1F0000, idleLimit=30000, totalLimit=45*60000;
enum Op:uint8_t {Begin=1,Data=2,Verify=3,Activate=4,Cancel=5,Rollback=6};
enum Phase:uint8_t {Idle=0,Receiving=1,Verified=2,Rebooting=3,Failed=4};
enum Error:uint8_t {OK=0,Invalid=1,NoSlot=2,Busy=3,Offset=4,Flash=5,Hash=6,Image=7,Timeout=8,Disconnected=9,Cancelled=10,Hot=11,WrongTarget=12};
inline uint32_t read32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline void write32(uint8_t* p,uint32_t v){for(int i=0;i<4;i++)p[i]=uint8_t(v>>(i*8));}
inline bool header(const uint8_t* p,size_t n,uint8_t target){
 return n>=24&&p[0]==0xe9&&p[1]>0&&p[1]<=16&&p[12]==(target==3?5:13)&&p[13]==0;
}
// Marker identifies the PIXEL build and hardware profile; NOT a signature.
inline void marker(char out[20],uint8_t target,uint8_t panel){
 const char prefix[]="PIXEL-OTA/1/C";
 memcpy(out,prefix,sizeof(prefix)-1);out[13]=char('0'+target);out[14]='/';out[15]='P';out[16]=char('0'+panel);out[17]=0;
}
template<class Driver> class Session {
 Driver& d;const uint8_t target_,panel_;
 uint8_t phase_=Idle,error_=OK,expected_[32]{},match_=0;
 bool seenMarker_=false;
 char marker_[20]{};
 uint32_t token_=0,received_=0,size_=0,started_=0,last_=0,rebootAt_=0;
 void fail(uint8_t e){d.abort();phase_=Failed;error_=e;}
 void scan(const uint8_t* p,size_t n){
  for(size_t i=0;i<n&&!seenMarker_;++i){
   if(p[i]==uint8_t(marker_[match_])){if(++match_==17)seenMarker_=true;}
   else match_=p[i]==uint8_t(marker_[0])?1:0;
  }
 }
public:
 Session(Driver& driver,uint8_t target,uint8_t panel):d(driver),target_(target),panel_(panel){marker(marker_,target,panel);}
 bool busy()const{return phase_==Receiving||phase_==Verified||phase_==Rebooting;}
 bool rebooting()const{return phase_==Rebooting;}
 uint8_t phase()const{return phase_;}uint8_t error()const{return error_;}
 uint32_t received()const{return received_;}uint32_t size()const{return size_;}
 void tick(uint32_t now,bool authenticated,bool hot){
  if(phase_==Rebooting){if(int32_t(now-rebootAt_)>=0)d.restart();return;}
  if(!busy())return;
  if(!authenticated)fail(Disconnected);
  else if(hot)fail(Hot);
  else if(now-last_>=idleLimit||now-started_>=totalLimit)fail(Timeout);
 }
 void command(const uint8_t* b,size_t n,uint32_t now,bool allowed,bool hot){
  if(!b||n<6||n>maxPacket||b[0]!=version)return;
  const uint8_t op=b[1];const uint32_t token=read32(b+2);
  if(!token||rebooting())return;
  if(op==Begin||op==Rollback){
   if(busy())return; // never replace a transaction or its status
   token_=token;received_=size_=0;error_=OK;phase_=Failed;
   if(hot){error_=Hot;return;}if(!allowed){error_=Busy;return;}
   if(!d.capacity()){error_=NoSlot;return;}
   if(op==Rollback){
    if(n!=6){error_=Invalid;return;}
    if(!d.rollback()){error_=Image;return;}
    phase_=Rebooting;rebootAt_=now+2500;return;
   }
   if(n!=44){error_=Invalid;return;}
   const uint32_t len=read32(b+6);
   if(b[10]!=target_||b[11]!=panel_){error_=WrongTarget;return;}
   if(len<256||len>d.capacity()){error_=Invalid;return;}
   bool nonzero=false;for(unsigned i=12;i<44;i++)nonzero|=b[i]!=0;
   if(!nonzero){error_=Invalid;return;}
   if(!d.begin(len)){error_=Flash;return;}
   memcpy(expected_,b+12,32);size_=len;started_=last_=now;phase_=Receiving;match_=0;seenMarker_=false;return;
  }
  if(token!=token_||!busy())return;
  if(hot){fail(Hot);return;}
  if(op==Cancel&&n==6){fail(Cancelled);return;}
  if(op==Data&&phase_==Receiving){
   if(n<=10){fail(Invalid);return;}
   const uint32_t off=read32(b+6),len=n-10;
   if(off>size_||len>size_-off){fail(Invalid);return;}
   if(off<received_&&len<=received_-off)return; // idempotent duplicate; digest of first write wins
   if(off!=received_){error_=Offset;return;}
   if(!off&&!header(b+10,len,target_)){fail(WrongTarget);return;}
   if(!d.write(b+10,len)){fail(Flash);return;}
   scan(b+10,len);received_+=len;last_=now;error_=OK;return;
  }
  if(op==Verify&&n==6&&phase_==Receiving){
   if(received_!=size_){error_=Offset;return;}
   if(!seenMarker_){fail(WrongTarget);return;}
   uint8_t hash[32]{};
   if(!d.digest(hash)||memcmp(hash,expected_,32)){fail(Hash);return;}
   if(!d.end()){fail(Image);return;}
   phase_=Verified;error_=OK;last_=now;return;
  }
  if(op==Activate&&n==6&&phase_==Verified){
   if(!d.activate()){fail(Flash);return;}
   phase_=Rebooting;error_=OK;rebootAt_=now+2500;return;
  }
  // Permit a repeated Verify after successful verification, but never repeat activation.
  if(op==Verify&&n==6&&phase_==Verified)return;
 }
 void status(uint8_t out[statusSize])const{
  memset(out,0,statusSize);out[0]=version;out[1]=phase_;out[2]=error_;out[3]=d.flags();
  write32(out+4,token_);write32(out+8,received_);write32(out+12,size_);write32(out+16,d.capacity());
  out[20]=target_;out[21]=panel_;out[22]=maxChunk;
 }
};
} // namespace PixelOTA
#ifndef PIXEL_OTA_CORE_ONLY
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <mbedtls/sha256.h>
#include <Preferences.h>
namespace PixelOTA {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
constexpr uint8_t target=3;
#define PIXEL_OTA_CHIP "3"
#else
constexpr uint8_t target=6;
#define PIXEL_OTA_CHIP "6"
#endif
#if PIXEL_PANEL_YELLOW_BLUE
constexpr uint8_t panel=1;
#define PIXEL_OTA_PANEL "1"
#else
constexpr uint8_t panel=0;
#define PIXEL_OTA_PANEL "0"
#endif
// Print it on boot so the compiler keeps the exact hardware marker in the binary.
constexpr char imageMarker[]="PIXEL-OTA/1/C" PIXEL_OTA_CHIP "/P" PIXEL_OTA_PANEL "/V0.6.8." PIXEL_STR(PIXEL_FW_BUILD);
class ESPDriver {
 const esp_partition_t* next_=nullptr;
 esp_ota_handle_t handle_=0;
 bool writing_=false,checked_=false;
 mbedtls_sha256_context sha_{};
 struct RollbackRecord{uint32_t magic,previous,selected;};
 static constexpr uint32_t rollbackMagic=0x504f5441;
 bool rollbackKnown_=false,rollbackLoaded_=false;
 bool saveRollback(const RollbackRecord& record){
  Preferences prefs;if(!prefs.begin("pixel-ota",false))return false;
  bool ok=prefs.putBytes("previous",&record,sizeof(record))==sizeof(record);prefs.end();return ok;
 }
 void loadRollback(){
  if(rollbackLoaded_)return;rollbackLoaded_=true;
  Preferences prefs;RollbackRecord rec{};
  if(prefs.begin("pixel-ota",true)){const auto n=prefs.getBytes("previous",&rec,sizeof(rec));prefs.end();if(n!=sizeof(rec))return;}
  else return;
  const auto* running=esp_ota_get_running_partition();const auto* other=esp_ota_get_next_update_partition(nullptr);
  rollbackKnown_=running&&other&&rec.magic==rollbackMagic&&rec.selected==running->address&&rec.previous==other->address;
 }
public:
 uint32_t capacity()const{
  const auto* running=esp_ota_get_running_partition();
  const auto* next=esp_ota_get_next_update_partition(nullptr);
  // Never write outside the explicit migration layout, even if an old table
  // happens to expose an OTA subtype. Also check the current boot selection.
  if(!running||!next||running->address==next->address||running->size!=slotSize||next->size!=slotSize)return 0;
  if(!((running->address==0x10000&&next->address==0x200000)||(running->address==0x200000&&next->address==0x10000)))return 0;
  const auto* boot=esp_ota_get_boot_partition();
  return boot&&boot->address==running->address?next->size:0;
 }
 uint8_t flags()const{
  const uint8_t previous=rollbackKnown_&&capacity()?2:0;
  // Bit 0 = build configured for rollback; real bootloader must match.
#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) || defined(CONFIG_APP_ROLLBACK_ENABLE)
  return previous|1;
#else
  return previous;
#endif
 }
 void initialize(){loadRollback();}
 bool begin(uint32_t length){
  abort();if(length>capacity()||!length)return false;
  // Starting a new write destroys the old inactive image. Revoke its rollback
  // eligibility durably BEFORE erasing or writing any part of that partition.
  const RollbackRecord cleared{};if(!saveRollback(cleared))return false;rollbackKnown_=false;
  next_=esp_ota_get_next_update_partition(nullptr);
  if(esp_ota_begin(next_,OTA_WITH_SEQUENTIAL_WRITES,&handle_)!=ESP_OK){next_=nullptr;return false;}
  writing_=true;mbedtls_sha256_init(&sha_);
  if(mbedtls_sha256_starts(&sha_,0)!=0){abort();return false;}return true;
 }
 bool write(const uint8_t* b,size_t n){return writing_&&esp_ota_write(handle_,b,n)==ESP_OK&&mbedtls_sha256_update(&sha_,b,n)==0;}
 bool digest(uint8_t* b){return writing_&&mbedtls_sha256_finish(&sha_,b)==0;}
 bool end(){
  if(!writing_)return false;
  const auto result=esp_ota_end(handle_);writing_=false;mbedtls_sha256_free(&sha_);checked_=result==ESP_OK;return checked_;
 }
 bool activate(){
  const auto* running=esp_ota_get_running_partition();
  if(!checked_||!next_||!running)return false;
  if(!saveRollback({rollbackMagic,running->address,next_->address}))return false;
  return esp_ota_set_boot_partition(next_)==ESP_OK;
 }
 bool rollback(){
  if(!capacity()||!rollbackKnown_)return false;
  const auto* previous=esp_ota_get_next_update_partition(nullptr);
  // IDF verifies the previous image before selecting it. Never erase it.
  return previous&&esp_ota_set_boot_partition(previous)==ESP_OK;
 }
 void abort(){if(writing_){esp_ota_abort(handle_);mbedtls_sha256_free(&sha_);}writing_=checked_=false;next_=nullptr;}
 void restart(){esp_restart();}
};
} // namespace PixelOTA
#endif
