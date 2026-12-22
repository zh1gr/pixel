// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <cstring>

// PIXEL wire protocol v4 — stable since v0.6.4.7 (and earlier).
// Firmware releases MUST keep sending and accepting this baseline.
// Do not reuse phrase IDs, change byte offsets or bump this version.
// New incompatible capabilities need a separate opt-in frame + v4 fallback.
namespace Protocol {
constexpr uint8_t version=4;
constexpr uint8_t magic[4]={'P','X','L','D'};
constexpr uint16_t company=0xFFFF;
constexpr size_t packetSize=18, bleSize=28;
enum Type : uint8_t { Heartbeat=0, Question=1, Answer=2, Ack=3 };
constexpr uint16_t questionBase=81, questionCount=50;
constexpr uint16_t answerBase=131, answersPerQuestion=3;
constexpr uint16_t answerCount=questionCount*answersPerQuestion;
constexpr bool isQuestion(uint16_t id){return id>=questionBase&&id<questionBase+questionCount;}
constexpr bool isAnswer(uint16_t id){return id>=answerBase&&id<answerBase+answerCount;}
constexpr uint16_t questionFor(uint16_t id){return isAnswer(id)?questionBase+(id-answerBase)/answersPerQuestion:0;}
constexpr uint16_t answerFor(uint16_t id){return isQuestion(id)?answerBase+(id-questionBase)*answersPerQuestion:0;}

// These are in-memory objects, NOT the wire layout. Encode explicitly.
struct Packet {
 uint8_t type=Heartbeat;
 uint16_t dialog=0;
 uint8_t target[6]{};
 uint32_t id=0;
};
struct Frame {
 uint8_t mac[6]{};
 Packet packet{};
 uint16_t seq=0;
};
constexpr bool valid(const Packet& p){
 return (p.type==Heartbeat&&p.dialog==0)||(p.type==Question&&isQuestion(p.dialog))||
        ((p.type==Answer||p.type==Ack)&&isAnswer(p.dialog));
}
inline void write16(uint8_t* p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
inline void write32(uint8_t* p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));}
inline uint16_t read16(const uint8_t* p){return uint16_t(p[0])|(uint16_t(p[1])<<8);}
inline uint32_t read32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}

// Legacy packet: magic[4], version, type, dialog LE16, target[6], transaction LE32.
inline bool encodePacket(const Packet& p,uint8_t* out,size_t len){
 if(!out||len!=packetSize||!valid(p))return false;
 std::memcpy(out,magic,4);out[4]=version;out[5]=p.type;
 write16(out+6,p.dialog);std::memcpy(out+8,p.target,6);write32(out+14,p.id);
 return true;
}
inline bool decodePacket(const uint8_t* in,size_t len,Packet& p){
 if(!in||len!=packetSize||std::memcmp(in,magic,4)||in[4]!=version)return false;
 Packet decoded{};decoded.type=in[5];decoded.dialog=read16(in+6);
 std::memcpy(decoded.target,in+8,6);decoded.id=read32(in+14);
 if(!valid(decoded))return false;
 p=decoded;return true;
}
// Legacy BLE manufacturer data: company LE16, sender MAC[6], packet[18], seq LE16.
inline bool encodeBLE(const Frame& f,uint8_t* out,size_t len){
 if(!out||len!=bleSize||!encodePacket(f.packet,out+8,packetSize))return false;
 write16(out,company);std::memcpy(out+2,f.mac,6);write16(out+26,f.seq);return true;
}
inline bool decodeBLE(const uint8_t* in,size_t len,Frame& f){
 if(!in||len!=bleSize||read16(in)!=company)return false;
 Frame decoded{};
 if(!decodePacket(in+8,packetSize,decoded.packet))return false;
 std::memcpy(decoded.mac,in+2,6);decoded.seq=read16(in+26);f=decoded;return true;
}
}

// Optional BLE group extension v1. Baseline Protocol::v4 above is frozen.
// Old devices ignore this different magic. Never reuse a v4 type or ID.
namespace GroupWire {
constexpr uint8_t magic[4]={'P','X','L','G'};
constexpr uint8_t version=1;
constexpr size_t size=28;
enum Type : uint8_t { Invite=1, Join=2, Start=3 };
struct Frame {
 uint8_t sender[6]{},leader[6]{};
 uint8_t type=0,question=0,participants=0;
 uint32_t session=0;
 uint16_t remaining=0;
};
constexpr bool invitation(uint8_t q){
 return q==81||q==84||q==95||q==111||q==112||q==115||q==118||q==125||q==126;
}
inline bool equal(const uint8_t* a,const uint8_t* b){return std::memcmp(a,b,6)==0;}
inline bool valid(const Frame& f){
 if(!invitation(f.question)||f.session==0)return false;
 bool lead=equal(f.sender,f.leader);
 if(f.type==Invite)return lead&&f.participants==0&&f.remaining==0;
 if(f.type==Join)return !lead&&f.participants==0&&f.remaining==0;
 if(f.type==Start)return lead&&f.participants>=2&&f.participants<=49&&f.remaining>0&&f.remaining<=5000;
 return false;
}
// company[2], sender[6], magic[4], v1, type, question, participants,
// leader[6], session LE32, time-to-start LE16. Exactly 28 bytes.
inline bool encode(const Frame& f,uint8_t* out,size_t n){
 if(!out||n!=size||!valid(f))return false;
 Protocol::write16(out,Protocol::company);std::memcpy(out+2,f.sender,6);std::memcpy(out+8,magic,4);
 out[12]=version;out[13]=f.type;out[14]=f.question;out[15]=f.participants;
 std::memcpy(out+16,f.leader,6);Protocol::write32(out+22,f.session);Protocol::write16(out+26,f.remaining);
 return true;
}
inline bool decode(const uint8_t* in,size_t n,Frame& f){
 if(!in||n!=size||Protocol::read16(in)!=Protocol::company||std::memcmp(in+8,magic,4)||in[12]!=version)return false;
 Frame d{};std::memcpy(d.sender,in+2,6);d.type=in[13];d.question=in[14];d.participants=in[15];
 std::memcpy(d.leader,in+16,6);d.session=Protocol::read32(in+22);d.remaining=Protocol::read16(in+26);
 if(!valid(d))return false;
 f=d;return true;
}
}

// Optional addressed group extension. Legacy PXLD v4 and PXLG v1 remain unchanged.
// All BLE advertisements are physically broadcast; only the addressed peer responds.
namespace GroupSeqWire {
constexpr uint8_t magic[4]={'P','X','G','S'};
constexpr uint8_t version=1;
constexpr size_t size=28;
enum Type : uint8_t { Prepare=1, Ready=2, Decline=3, Arm=4, Armed=5 };
struct Frame {
 uint8_t sender[6]{},target[6]{};
 uint8_t type=0,question=0,participants=0;
 uint32_t session=0;
 uint16_t remaining=0; // 10 ms units until common start (only Arm)
};
inline bool equal(const uint8_t* a,const uint8_t* b){return std::memcmp(a,b,6)==0;}
inline bool valid(const Frame& f){
 if(!GroupWire::invitation(f.question)||!f.session||equal(f.sender,f.target))return false;
 if(f.type==Arm)return f.participants>=2&&f.participants<=49&&f.remaining>0;
 return f.type>=Prepare&&f.type<=Armed&&f.participants==0&&f.remaining==0;
}
inline bool encode(const Frame& f,uint8_t* out,size_t n){
 if(!out||n!=size||!valid(f))return false;
 Protocol::write16(out,Protocol::company);std::memcpy(out+2,f.sender,6);std::memcpy(out+8,magic,4);
 out[12]=version;out[13]=f.type;out[14]=f.question;out[15]=f.participants;
 std::memcpy(out+16,f.target,6);Protocol::write32(out+22,f.session);Protocol::write16(out+26,f.remaining);
 return true;
}
inline bool decode(const uint8_t* in,size_t n,Frame& f){
 if(!in||n!=size||Protocol::read16(in)!=Protocol::company||std::memcmp(in+8,magic,4)||in[12]!=version)return false;
 Frame d{};std::memcpy(d.sender,in+2,6);d.type=in[13];d.question=in[14];d.participants=in[15];
 std::memcpy(d.target,in+16,6);d.session=Protocol::read32(in+22);d.remaining=Protocol::read16(in+26);
 if(!valid(d))return false;
 f=d;return true;
}
}

// Optional multi-hop transport, separate from the frozen direct protocols.
// 28 bytes: company[2], logical origin[6], "PXM"[3], version/relay count,
// type, sequence, payload LE16, destination[6], transaction LE32, countdown LE16.
// The origin and destination never change at a relay. Only hop/countdown change.
namespace MeshWire {
constexpr uint8_t magic[3]={'P','X','M'},version=1,maxRelays=3;
constexpr size_t size=28;
enum Type:uint8_t { Presence=0,Question=1,Answer=2,Ack=3,Prepare=4,Ready=5,Decline=6,Arm=7,Armed=8 };
struct Frame {
 uint8_t origin[6]{},target[6]{},type=0,sequence=0,hops=0;
 uint16_t value=0,remaining=0;uint32_t id=0;
};
inline bool equal(const uint8_t* a,const uint8_t* b){return std::memcmp(a,b,6)==0;}
inline bool zero(const uint8_t* a){const uint8_t z[6]{};return equal(a,z);}
inline bool group(const Frame& f){return f.type>=Prepare&&f.type<=Armed;}
inline bool same(const Frame& a,const Frame& b){return a.id==b.id&&a.type==b.type&&a.sequence==b.sequence&&equal(a.origin,b.origin);}
inline bool logical(const Frame& a,const Frame& b){return a.id==b.id&&a.type==b.type&&equal(a.origin,b.origin)&&equal(a.target,b.target);}
inline bool toGroup(const Frame& f,GroupSeqWire::Frame& g){
 if(!group(f))return false;
 g={};std::memcpy(g.sender,f.origin,6);std::memcpy(g.target,f.target,6);g.type=f.type-3;g.question=uint8_t(f.value);g.participants=uint8_t(f.value>>8);g.session=f.id;g.remaining=f.remaining;
 return GroupSeqWire::valid(g);
}
inline bool valid(const Frame& f){
 if(f.hops>maxRelays||!f.id||zero(f.origin))return false;
 if(f.type==Presence)return zero(f.target)&&!f.value&&!f.remaining;
 if(zero(f.target)||equal(f.origin,f.target))return false;
 if(f.type>=Question&&f.type<=Ack)return !f.remaining&&(f.type==Question?Protocol::isQuestion(f.value):Protocol::isAnswer(f.value));
 GroupSeqWire::Frame g{};return toGroup(f,g);
}
inline bool encode(const Frame& f,uint8_t* b,size_t n){
 if(!b||n!=size||!valid(f))return false;
 Protocol::write16(b,Protocol::company);std::memcpy(b+2,f.origin,6);std::memcpy(b+8,magic,3);
 b[11]=uint8_t((version<<4)|f.hops);b[12]=f.type;b[13]=f.sequence;Protocol::write16(b+14,f.value);
 std::memcpy(b+16,f.target,6);Protocol::write32(b+22,f.id);Protocol::write16(b+26,f.remaining);return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f){
 if(!b||n!=size||Protocol::read16(b)!=Protocol::company||std::memcmp(b+8,magic,3)||(b[11]>>4)!=version)return false;
 Frame d{};std::memcpy(d.origin,b+2,6);d.hops=b[11]&15;d.type=b[12];d.sequence=b[13];d.value=Protocol::read16(b+14);
 std::memcpy(d.target,b+16,6);d.id=Protocol::read32(b+22);d.remaining=Protocol::read16(b+26);
 if(!valid(d))return false;
 f=d;return true;
}
inline Frame fromPacket(const Protocol::Frame& f,uint8_t seq){
 Frame m{};std::memcpy(m.origin,f.mac,6);std::memcpy(m.target,f.packet.target,6);m.type=f.packet.type;m.value=f.packet.dialog;m.id=f.packet.id;m.sequence=seq;return m;
}
inline Frame fromGroup(const GroupSeqWire::Frame& f,uint8_t seq){
 Frame m{};std::memcpy(m.origin,f.sender,6);std::memcpy(m.target,f.target,6);m.type=f.type+3;m.id=f.session;m.value=uint16_t(f.question)|(uint16_t(f.participants)<<8);m.remaining=f.remaining;m.sequence=seq;return m;
}
inline Protocol::Frame toPacket(const Frame& f){
 Protocol::Frame p{};std::memcpy(p.mac,f.origin,6);std::memcpy(p.packet.target,f.target,6);p.packet.type=f.type;p.packet.dialog=f.value;p.packet.id=f.id;p.seq=f.sequence;return p;
}
}

// Fixed-size, bounded, opportunistic store-and-forward. Not Bluetooth SIG Mesh.
// Deduplicate the same origin/transaction/type/sequence; do not infer identity
// from the physical transmitter. Redundant pending relays are suppressed when another is heard. Presence
// has lower priority and is periodically refreshed by its actual origin.
namespace Mesh {
constexpr uint32_t cacheMs=90000,queueMs=6500,remoteTimeout=75000;
constexpr uint32_t holdMs=1100,gapMs=250;
class Router {
 using F=MeshWire::Frame;
 struct Seen{F f{};uint32_t at=0;bool used=false;};
 struct Pending{F f{};uint32_t at=0,readyAt=0,receivedAt=0;bool own=false,used=false;};
 Seen seen_[192]{};
 Pending queue_[32]{};
 uint8_t local_[6]{};unsigned insert_=0;
 static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
 unsigned delayFor(const F& f) const{
  uint32_t hash=f.id^f.sequence;for(unsigned i=0;i<6;++i)hash=(hash*33u)^local_[i];
  return 120+hash%530; // spread parallel relay transmissions
 }
 void expire(uint32_t now){for(auto& p:queue_)if(p.used&&now-p.at>=queueMs)p.used=false;}
 int priority(const Pending& p,uint32_t now) const{
  if(p.f.type==MeshWire::Presence)return now-p.at>3500?2:0;
  return p.own?3:2;
 }
 bool enqueue(F f,uint32_t now,uint32_t receivedAt,bool own){
  expire(now);
  Pending* slot=nullptr;Pending* victim=nullptr;
  for(auto& p:queue_){
   if(p.used&&((MeshWire::logical(p.f,f))||(own&&p.own&&MeshWire::group(p.f)&&MeshWire::group(f)))){
    // Retain the pending backoff / queue age, but use the latest countdown.
    p.f=f;p.receivedAt=receivedAt;return true;
   }
   if(!p.used&&!slot)slot=&p;
   if(p.used&&(!victim||priority(p,now)<priority(*victim,now)||(priority(p,now)==priority(*victim,now)&&now-p.at>now-victim->at)))victim=&p;
  }
  const int want=f.type==MeshWire::Presence?0:own?3:2;
  if(!slot&&victim&&priority(*victim,now)<want)slot=victim;
  if(!slot)return false;
  *slot={f,now,now+(own?0:delayFor(f)),receivedAt,own,true};return true;
 }
public:
 void begin(const uint8_t* mac){std::memcpy(local_,mac,6);}
 void cancelOwnSocial(){for(auto& p:queue_)if(p.used&&p.own&&p.f.type!=MeshWire::Presence)p.used=false;}
 void cancelSocial(){for(auto& p:queue_)if(p.used&&p.f.type!=MeshWire::Presence)p.used=false;}
 bool submit(const F& f,uint32_t now){return MeshWire::valid(f)&&MeshWire::equal(f.origin,local_)&&f.hops==0&&enqueue(f,now,now,true);}
 // Returns true once for each genuine origin sequence; caller may update
 // reachability and deliver to its own application only if addressed to it.
 bool receive(const F& f,uint32_t now,uint32_t receivedAt){
  using namespace MeshWire;
  if(!valid(f)||equal(f.origin,local_)||int32_t(now-receivedAt)>1500)return false;
  for(const auto& s:seen_)if(s.used&&now-s.at<cacheMs&&same(s.f,f)){
   // Another relay already repeated this sequence. Suppress our pending
   // redundant copy; later origin retries rotate the backoff and can find another path.
   for(auto& p:queue_)if(p.used&&!p.own&&same(p.f,f)&&f.hops>=p.f.hops)p.used=false;
   return false;
  }
  auto& s=seen_[insert_++%192];s={f,now,true};
  if(f.hops<maxRelays&&!equal(f.target,local_)){
   F next=f;++next.hops;enqueue(next,now,receivedAt,false);
  }
  return true;
 }
 bool available(uint32_t now){expire(now);for(const auto& p:queue_)if(p.used&&due(now,p.readyAt))return true;return false;}
 bool take(uint32_t now,F& out){
  expire(now);
  for(;;){
   Pending* best=nullptr;
   for(auto& p:queue_)if(p.used&&due(now,p.readyAt)&&(!best||priority(p,now)>priority(*best,now)||(priority(p,now)==priority(*best,now)&&now-p.at>now-best->at)))best=&p;
   if(!best)return false;
   out=best->f;best->used=false;
   if(out.type==MeshWire::Arm){
    // Discount actual local time spent queued, preserving sender's countdown.
    const uint32_t elapsed=int32_t(now-best->receivedAt)>=0?now-best->receivedAt:0;
    const uint32_t units=(elapsed+9)/10;
    if(units>=out.remaining)continue;
    out.remaining=uint16_t(out.remaining-units);
   }
   return true;
  }
 }
};
}

// Local phone GATT contract, independent of the three frozen radio formats.
// All fields use little endian. Commands are accepted only on an authenticated
// connection; this codec itself has no access to radio or authorization state.
namespace RemoteWire {
constexpr uint8_t version=1;
constexpr char service[]="a7e10000-7c9d-46c8-b330-6a85734b5000";
constexpr char command[]="a7e10001-7c9d-46c8-b330-6a85734b5000";
constexpr char receipt[]="a7e10002-7c9d-46c8-b330-6a85734b5000";
constexpr char info[]="a7e10003-7c9d-46c8-b330-6a85734b5000";
constexpr char profile[]="a7e10004-7c9d-46c8-b330-6a85734b5000";
constexpr char asset[]="a7e10005-7c9d-46c8-b330-6a85734b5000";
constexpr size_t maxText=96,maxGroupText=48,headerSize=9,maxSize=headerSize+maxText,receiptSize=12,infoSize=16,extendedInfoSize=27,profileInfoSize=28,assetInfoSize=30,groupTimingInfoSize=31,groupAssetInfoSize=32;
enum Op:uint8_t { Ping=1,Action=2,Mood=3,Text=4,RGB=5,Clear=6,CollectiveAction=7,CollectiveText=8,ConfirmedAction=9,ConfirmedText=10,ConfirmedMood=11,SetProfile=12,ResetProfile=13,AssetBegin=14,AssetChunk=15,AssetCommit=16,AssetShow=17,AssetDelete=18,AssetRead=19,ConfirmedAsset=20 };
enum Status:uint8_t { Ready=0,Queued=1,Applied=2,Expired=3,Invalid=4,Busy=5,Unsupported=6,Conflict=7,Stale=8,Unavailable=9 };
struct Command{
 uint32_t id=0;
 uint8_t op=0,ttl=0,duration=0,length=0;
 uint8_t payload[maxText]{};
};
struct Receipt {uint32_t id=0;uint8_t op=0,status=Ready,detail=0;};
inline bool equal(const Command& a,const Command& b){
 return a.id==b.id&&a.op==b.op&&a.ttl==b.ttl&&a.duration==b.duration&&a.length==b.length&&!std::memcmp(a.payload,b.payload,a.length);
}
// Reject malformed UTF-8, embedded control characters and surrogate codepoints.
// OLED fonts cover Latin/Cyrillic/Kazakh; not every valid Unicode glyph exists.
inline bool textValid(const uint8_t* b,size_t n){
 if(!b||!n||n>maxText)return false;
 for(size_t i=0;i<n;){
  uint8_t a=b[i++];uint32_t cp=0;unsigned more=0;
  if(a<0x80)cp=a;
  else if(a>=0xC2&&a<=0xDF){cp=a&31;more=1;}
  else if(a>=0xE0&&a<=0xEF){cp=a&15;more=2;}
  else if(a>=0xF0&&a<=0xF4){cp=a&7;more=3;}
  else return false;
  if(i+more>n)return false;
  for(unsigned j=0;j<more;++j){uint8_t c=b[i++];if((c&0xC0)!=0x80)return false;cp=(cp<<6)|(c&63);}
  if((more==1&&cp<0x80)||(more==2&&cp<0x800)||(more==3&&cp<0x10000)||cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF)||cp<0x20||(cp>=0x7F&&cp<=0x9F))return false;
 }
 return true;
}
// Persistent profile stays local (optional PN shares only display name); the v4/mesh identity is never editable.
namespace ProfileWire {
constexpr uint8_t version=1,automaticMood=255,automaticTraits=1;
constexpr size_t maxName=64,maxChars=32,header=11,maxSize=header+maxName;
struct Settings {
 uint8_t language=0,mood=automaticMood,autoTraits=automaticTraits,traits[6]{};
 uint8_t nameLength=0;char name[maxName+1]{};
};
inline bool nameValid(const uint8_t* b,size_t n){
 if(n>maxName||(!b&&n))return false;
 if(!n)return true;
 if(!textValid(b,n))return false;
 unsigned chars=0;for(size_t i=0;i<n;++i)if((b[i]&0xc0)!=0x80)++chars;
 return chars<=maxChars;
}
inline bool valid(const Settings& s){
 if(s.language>3||(s.mood!=automaticMood&&(s.mood>11||s.mood==5))||s.autoTraits>1)return false;
 for(auto t:s.traits)if(t>100)return false;
 return s.nameLength<=maxName&&s.name[s.nameLength]==0&&nameValid(reinterpret_cast<const uint8_t*>(s.name),s.nameLength);
}
inline size_t encode(const Settings& s,uint8_t* b,size_t capacity){
 if(!b||!valid(s)||capacity<header+s.nameLength)return 0;
 b[0]=version;b[1]=s.language;b[2]=s.mood;b[3]=s.autoTraits;std::memcpy(b+4,s.traits,6);b[10]=s.nameLength;
 std::memcpy(b+header,s.name,s.nameLength);return header+s.nameLength;
}
inline bool decode(const uint8_t* b,size_t n,Settings& s){
 if(!b||n<header||n>maxSize||b[0]!=version||n!=header+b[10])return false;
 Settings v{};v.language=b[1];v.mood=b[2];v.autoTraits=b[3];std::memcpy(v.traits,b+4,6);v.nameLength=b[10];
 std::memcpy(v.name,b+header,v.nameLength);if(!valid(v))return false;
 s=v;return true;
}
}
// Local bitmap format v1. Hash identifies pixels, not the slot or label.
namespace AssetWire {
constexpr uint8_t version=1,width=64,height=28,slots=8,parts=4,chunk=56,maxLabel=24;
constexpr size_t bitmapSize=width*height/8,idSize=8,pageHeader=12,pageSize=pageHeader+chunk,recordHeader=10,recordSize=recordHeader+maxLabel+bitmapSize;
constexpr uint32_t uploadTimeout=60000;
static_assert(parts*chunk==bitmapSize,"Asset chunks must cover the bitmap");
struct Record {
 bool used=false;uint8_t id[idSize]{},labelLength=0;char label[maxLabel+1]{};
 uint8_t bitmap[bitmapSize]{};
};
inline void digest(const uint8_t* bitmap,uint8_t* out){
 uint64_t hash=14695981039346656037ULL;
 const uint8_t prefix[3]={version,width,height};for(uint8_t b:prefix)hash=(hash^b)*1099511628211ULL;
 for(size_t i=0;i<bitmapSize;++i)hash=(hash^bitmap[i])*1099511628211ULL;
 for(unsigned i=0;i<idSize;++i)out[i]=uint8_t(hash>>(8*i));
}
inline bool labelValid(const uint8_t* b,size_t n){return n<=maxLabel&&(!n||textValid(b,n));}
inline bool valid(const Record& r){
 uint8_t id[idSize]{};digest(r.bitmap,id);
 return r.used&&r.labelLength<=maxLabel&&r.label[r.labelLength]==0&&labelValid(reinterpret_cast<const uint8_t*>(r.label),r.labelLength)&&!std::memcmp(id,r.id,idSize);
}
inline size_t encode(const Record& r,uint8_t* out,size_t cap){
 const size_t n=recordHeader+r.labelLength+bitmapSize;
 if(!out||cap<n||!valid(r))return 0;
 out[0]=version;std::memcpy(out+1,r.id,idSize);out[9]=r.labelLength;
 std::memcpy(out+recordHeader,r.label,r.labelLength);std::memcpy(out+recordHeader+r.labelLength,r.bitmap,bitmapSize);return n;
}
inline bool decode(const uint8_t* b,size_t n,Record& r){
 if(!b||n<recordHeader+bitmapSize||n>recordSize||b[0]!=version||b[9]>maxLabel||n!=recordHeader+b[9]+bitmapSize)return false;
 Record d{};d.used=true;std::memcpy(d.id,b+1,idSize);d.labelLength=b[9];
 std::memcpy(d.label,b+recordHeader,d.labelLength);std::memcpy(d.bitmap,b+recordHeader+d.labelLength,bitmapSize);
 if(!valid(d))return false;r=d;return true;
}
inline size_t page(const Record& r,uint8_t slot,uint8_t number,uint8_t* out,size_t cap){
 if(!out||slot>=slots||number>parts||cap<pageSize||(number&&!r.used))return 0;
 out[0]=version;out[1]=slot;out[2]=number;out[3]=r.used?1:0;
 if(r.used)std::memcpy(out+4,r.id,idSize);else std::memset(out+4,0,idSize);
 if(number){std::memcpy(out+pageHeader,r.bitmap+(number-1)*chunk,chunk);return pageSize;}
 const uint8_t n=r.used?r.labelLength:0;out[pageHeader]=n;
 if(n)std::memcpy(out+pageHeader+1,r.label,n);return pageHeader+1+n;
}
class Upload {
 Record draft_{};uint8_t slot_=slots,mask_=0;uint32_t at_=0;
public:
 void clear(){slot_=slots;mask_=0;draft_={};}
 void expire(uint32_t now){if(slot_<slots&&now-at_>=uploadTimeout)clear();}
 bool begin(uint8_t slot,const uint8_t* id,const uint8_t* label,size_t n,uint32_t now){
  if(slot>=slots||!id||!labelValid(label,n))return false;
  clear();slot_=slot;at_=now;draft_.used=true;std::memcpy(draft_.id,id,idSize);draft_.labelLength=n;
  if(n)std::memcpy(draft_.label,label,n);return true;
 }
 bool part(uint8_t slot,uint8_t index,const uint8_t* data,uint32_t now){
  expire(now);if(slot>=slots||slot!=slot_||index>=parts||!data)return false;
  uint8_t* out=draft_.bitmap+index*chunk;const uint8_t bit=1u<<index;
  if(mask_&bit)return !std::memcmp(out,data,chunk);
  std::memcpy(out,data,chunk);mask_|=bit;at_=now;return true;
 }
 const Record* complete(uint8_t slot,const uint8_t* id,uint32_t now){
  expire(now);
  if(!id||slot>=slots||slot!=slot_||mask_!=((1u<<parts)-1)||std::memcmp(id,draft_.id,idSize)||!valid(draft_))return nullptr;
  return &draft_;
 }
};
}
inline bool valid(const Command& c){
 if(!c.id||c.ttl<1||c.ttl>60||c.length>maxText)return false;
 switch(c.op){
 case Ping:case Clear:case ResetProfile:return c.length==0&&c.duration==0;
 case SetProfile:{ProfileWire::Settings settings{};return c.duration==0&&ProfileWire::decode(c.payload,c.length,settings);}
 case AssetBegin:return c.duration==0&&c.length>=1+AssetWire::idSize&&c.length<=1+AssetWire::idSize+AssetWire::maxLabel&&c.payload[0]<AssetWire::slots&&AssetWire::labelValid(c.payload+1+AssetWire::idSize,c.length-1-AssetWire::idSize);
 case AssetChunk:return c.duration==0&&c.length==2+AssetWire::chunk&&c.payload[0]<AssetWire::slots&&c.payload[1]<AssetWire::parts;
 case AssetCommit:return c.duration==0&&c.length==1+AssetWire::idSize&&c.payload[0]<AssetWire::slots;
 case AssetShow:case ConfirmedAsset:return c.length==1&&c.payload[0]<AssetWire::slots&&c.duration>=1&&c.duration<=30;
 case AssetDelete:return c.duration==0&&c.length==1&&c.payload[0]<AssetWire::slots;
 case AssetRead:return c.duration==0&&c.length==2&&c.payload[0]<AssetWire::slots&&c.payload[1]<=AssetWire::parts;
 case Action:case CollectiveAction:case ConfirmedAction:return c.length==1&&c.payload[0]>=1&&c.payload[0]<=12&&c.duration==0;
 case Mood:case ConfirmedMood:return c.length==1&&c.payload[0]<=11&&c.duration>=1&&c.duration<=30;
 case CollectiveText:case ConfirmedText:if(c.length>maxGroupText)return false;[[fallthrough]];
 case Text:return (c.duration==0||(c.duration>=10&&c.duration<=60))&&textValid(c.payload,c.length);
 case RGB:return c.length==3&&c.duration>=1&&c.duration<=5&&c.payload[0]<=32&&c.payload[1]<=32&&c.payload[2]<=32;
 default:return false;
 }
}
inline bool decode(const uint8_t* b,size_t n,Command& c){
 if(!b||n<headerSize||n>maxSize||b[0]!=version||n!=headerSize+b[8])return false;
 Command d{};d.op=b[1];d.id=Protocol::read32(b+2);d.ttl=b[6];d.duration=b[7];d.length=b[8];
 std::memcpy(d.payload,b+headerSize,d.length);
 if(!valid(d))return false;
 c=d;return true;
}
inline bool encode(const Command& c,uint8_t* b,size_t n){
 if(!b||!valid(c)||n!=headerSize+c.length)return false;
 b[0]=version;b[1]=c.op;Protocol::write32(b+2,c.id);b[6]=c.ttl;b[7]=c.duration;b[8]=c.length;
 std::memcpy(b+headerSize,c.payload,c.length);return true;
}
// Receipt: version, result, opcode, request LE32, detail, total peers, direct
// peers, capability flags (bit0 RGB/bit1 mesh/bit2 group/bit3 remote), reserved.
inline void encodeReceipt(const Receipt& r,uint8_t* b,uint8_t total,uint8_t direct,uint8_t caps){
 b[0]=version;b[1]=r.status;b[2]=r.op;Protocol::write32(b+3,r.id);b[7]=r.detail;
 b[8]=total;b[9]=direct;b[10]=caps;b[11]=0;
}
// All queue / idempotency operations run on the Arduino main loop, never from
// a NimBLE callback. IDs increase within an authenticated connection; an old ID
// outside the recovery cache is rejected instead of being executed again.
class Queue {
 struct Item{Command c{};uint32_t at=0;};
 struct Record{Command c{};uint8_t status=Ready,detail=0;};
 Item items_[6]{};
 Record history_[24]{};
 uint8_t front_=0,n_=0,pos_=0;
 uint32_t high_=0;
 Record* find(uint32_t id){for(auto& r:history_)if(r.c.id==id)return &r;return nullptr;}
public:
 void reset(){front_=n_=pos_=0;high_=0;for(auto& r:history_)r={};}
 bool pending() const{return n_!=0;}
 const Command* front() const{return n_?&items_[front_].c:nullptr;}
 bool expired(uint32_t now) const{return n_&&int32_t(now-items_[front_].at)>=int32_t(items_[front_].c.ttl)*1000;}
 Receipt offer(const Command& c,uint32_t now){
  Receipt r{c.id,c.op,Invalid,0};
  if(!valid(c))return r;
  if(auto* known=find(c.id)){r.status=equal(known->c,c)?known->status:uint8_t(Conflict);r.detail=known->detail;return r;}
  if(c.id<=high_){r.status=Stale;return r;}
  if(n_>=6&&c.op!=Ping){r.status=Busy;return r;}
  high_=c.id;r.status=c.op==Ping?Applied:Queued;
  // Don't evict records for still-queued IDs (e.g. many Ping commands).
  for(unsigned i=0;i<24;++i){
   auto& old=history_[pos_++%24];
   if(old.status!=Queued){old={c,r.status,0};break;}
  }
  if(c.op!=Ping){items_[(front_+n_)%6]={c,now};++n_;}
  return r;
 }
 Receipt finish(uint8_t status,uint8_t detail=0){
  if(!n_)return {};
  auto c=items_[front_].c;front_=(front_+1)%6;--n_;
  if(auto* record=find(c.id)){record->status=status;record->detail=detail;}
  return {c.id,c.op,status,detail};
 }
 // A younger request may have a shorter TTL than the head. Report its
 // expiry promptly even while an older request waits for the actor.
 bool expireOne(uint32_t now,Receipt& out){
  for(unsigned i=0;i<n_;++i){
   const auto index=(front_+i)%6;
   const auto item=items_[index];
   if(int32_t(now-item.at)<int32_t(item.c.ttl)*1000)continue;
   if(i==0){out=finish(Expired);return true;}
   for(unsigned j=i;j+1<n_;++j)items_[(front_+j)%6]=items_[(front_+j+1)%6];
   --n_;if(auto* record=find(item.c.id)){record->status=Expired;record->detail=0;}
   out={item.c.id,item.c.op,Expired,0};return true;
  }
  return false;
 }
};
}

// Optional phone-initiated collective action extension. All deployed PXLD,
// PXLG, PXGS and PXM layouts/versions above remain byte-for-byte unchanged.
// Legacy nodes simply ignore PXEV. Only harmless numbered animations travel.
namespace CollectiveWire {
constexpr uint8_t magic[4]={'P','X','E','V'},version=1,maxRelays=3,waves=3;
constexpr size_t size=28;
constexpr uint32_t leadMs=20000,waveMs=3500,graceMs=1500,cacheMs=90000,repeatMs=1400,holdMs=650,gapMs=120;
constexpr uint8_t attemptsPerWave=3; // same v1 wire/wave IDs, bounded re-advertisement
struct Frame {
 uint8_t origin[6]{},action=0,wave=0,hops=0;
 uint32_t id=0;
 uint16_t remaining=0; // countdown in units of 10 ms
};
inline bool valid(const Frame& f){
 return f.id&&!MeshWire::zero(f.origin)&&f.action>=1&&f.action<=12&&
  f.wave<waves&&f.hops<=maxRelays&&f.remaining>0&&f.remaining<=leadMs/10;
}
// SipHash-2-4 MAC for the fixed-size packet, low 48 bits serialized LE.
// This fleet key protects against casual foreign advertising; it is not
// hardware-secured and must remain the same on all cooperating firmware.
inline uint64_t read64(const uint8_t* b){
 uint64_t v=0;for(unsigned i=0;i<8;++i)v|=uint64_t(b[i])<<(8*i);return v;
}
inline uint64_t rotate(uint64_t v,unsigned n){return (v<<n)|(v>>(64-n));}
inline uint64_t sipHash(const uint8_t* b,size_t n,const uint8_t* key){
 const uint64_t k0=read64(key),k1=read64(key+8);
 uint64_t a=0x736f6d6570736575ULL^k0,c=0x6c7967656e657261ULL^k0,
          d=0x7465646279746573ULL^k1,z=0x646f72616e646f6dULL^k1;
 auto round=[&](){
  a+=z;z=rotate(z,13);z^=a;a=rotate(a,32);
  c+=d;d=rotate(d,16);d^=c;
  a+=d;d=rotate(d,21);d^=a;
  c+=z;z=rotate(z,17);z^=c;c=rotate(c,32);
 };
 size_t i=0;
 for(;i+8<=n;i+=8){const uint64_t m=read64(b+i);d^=m;round();round();a^=m;}
 uint64_t tail=uint64_t(n&255)<<56;
 for(unsigned j=0;i+j<n;++j)tail|=uint64_t(b[i+j])<<(8*j);
 d^=tail;round();round();a^=tail;c^=0xff;
 round();round();round();round();return a^z^c^d;
}
inline bool encode(const Frame& f,uint8_t* b,size_t n,const uint8_t* key){
 if(!b||!key||n!=size||!valid(f))return false;
 std::memset(b,0,n);Protocol::write16(b,Protocol::company);
 std::memcpy(b+2,f.origin,6);std::memcpy(b+8,magic,4);
 b[12]=version;b[13]=f.action;b[14]=f.wave;b[15]=f.hops;
 Protocol::write32(b+16,f.id);Protocol::write16(b+20,f.remaining);
 const auto tag=sipHash(b,22,key);for(unsigned i=0;i<6;++i)b[22+i]=uint8_t(tag>>(8*i));return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f,const uint8_t* key){
 if(!b||!key||n!=size||Protocol::read16(b)!=Protocol::company||std::memcmp(b+8,magic,4)||b[12]!=version)return false;
 const auto tag=sipHash(b,22,key);uint8_t difference=0;
 for(unsigned i=0;i<6;++i)difference|=uint8_t(b[22+i]^uint8_t(tag>>(8*i)));
 if(difference)return false;
 Frame d{};std::memcpy(d.origin,b+2,6);d.action=b[13];d.wave=b[14];d.hops=b[15];
 d.id=Protocol::read32(b+16);d.remaining=Protocol::read16(b+20);
 if(!valid(d))return false;
 f=d;return true;
}
}

// One in-flight collective event per node. The wave is a repeated broadcast,
// NOT a separate action. A bounded random backoff avoids having every node
// relay at once; relays keep the original ID and compensate elapsed countdown.
// A legacy node is not a PXEV relay. Shared fleet MAC; no delivery ACK or persistent replay protection.
namespace Collective {
class Session {
 using F=CollectiveWire::Frame;
 uint8_t local_[6]{};
 struct Recent {uint8_t origin[6]{};uint32_t id=0,at=0;};
 Recent recent_[32]{};unsigned pos_=0;
 F event_{};
 uint32_t startAt_=0,dueAt_[CollectiveWire::waves]{};
 uint8_t hop_[CollectiveWire::waves]{},attempts_[CollectiveWire::waves]{},pending_=0,forwarded_=0;
 bool active_=false;
 static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
 bool same(const F& f) const{return event_.id==f.id&&MeshWire::equal(event_.origin,f.origin);}
 bool seen(const F& f,uint32_t now) const{
  for(const auto& r:recent_)if(r.id==f.id&&MeshWire::equal(r.origin,f.origin)&&now-r.at<CollectiveWire::cacheMs)return true;
  return false;
 }
 uint32_t backoff(const F& f) const{
  uint32_t h=f.id^uint32_t(f.wave+1)*0x9e3779b9u;
  for(auto b:local_)h=(h^b)*16777619u;
  return 100+h%500;
 }
 void adopt(const F& f,uint32_t start){
  event_=f;startAt_=start;pending_=forwarded_=0;std::memset(attempts_,0,sizeof(attempts_));active_=true;
 }
 void retire(uint32_t now){
  auto& r=recent_[pos_++%32];std::memcpy(r.origin,event_.origin,6);r.id=event_.id;r.at=now;
  active_=false;pending_=0;
 }
public:
 void begin(const uint8_t* mac){std::memcpy(local_,mac,6);}
 bool busy() const{return active_;}
 bool hasPending(uint32_t now) const{return active_&&!due(now,startAt_)&&pending_;}
 void cancel(uint32_t now){if(active_)retire(now);}
 void ignore(const F& f,uint32_t now){
  if(seen(f,now)||(active_&&same(f)))return;
  auto& r=recent_[pos_++%32];std::memcpy(r.origin,f.origin,6);r.id=f.id;r.at=now;
 }
 const F& event() const{return event_;}
 uint32_t startAt() const{return startAt_;}
 bool start(uint8_t action,uint32_t id,uint32_t now){
  F f{};std::memcpy(f.origin,local_,6);f.id=id;f.action=action;f.remaining=CollectiveWire::leadMs/10;
  if(active_||!CollectiveWire::valid(f)||seen(f,now))return false;
  adopt(f,now+CollectiveWire::leadMs);
  for(unsigned i=0;i<CollectiveWire::waves;++i){hop_[i]=0;dueAt_[i]=now+i*CollectiveWire::waveMs;pending_|=uint8_t(1u<<i);}
  return true;
 }
 bool receive(const F& f,uint32_t now,uint32_t receivedAt){
  if(!CollectiveWire::valid(f)||MeshWire::equal(f.origin,local_)||seen(f,now)||int32_t(now-receivedAt)>1500)return false;
  const uint32_t estimate=receivedAt+uint32_t(f.remaining)*10;
  if(due(now,estimate))return false;
  if(active_){
   if(due(now,startAt_))return false;
   if(!same(f)){
    // Deterministic arbitration for overlapping PHONE events, independent of
    // arrival order. Never interrupt an underway collective with a new one.
    int cmp=std::memcmp(f.origin,event_.origin,6);
    if(cmp>0||(cmp==0&&f.id>=event_.id))return false;
    retire(now);adopt(f,estimate);
   }else{
    if(event_.action!=f.action)return false;
    if(int32_t(estimate-startAt_)<0)startAt_=estimate;
   }
  }else adopt(f,estimate);
  if(f.hops<CollectiveWire::maxRelays){
   const uint8_t bit=uint8_t(1u<<f.wave);
   if(!(forwarded_&bit)&&!(pending_&bit)){
    pending_|=bit;hop_[f.wave]=f.hops+1;dueAt_[f.wave]=now+backoff(f);
   }else if((pending_&bit)&&f.hops+1<hop_[f.wave])hop_[f.wave]=f.hops+1;
  }
  return true;
 }
 bool available(uint32_t now) const{
  if(!active_||due(now,startAt_))return false;
  for(unsigned i=0;i<CollectiveWire::waves;++i)if((pending_&(1u<<i))&&due(now,dueAt_[i]))return true;
  return false;
 }
 bool take(uint32_t now,F& f){
  if(!available(now))return false;
  unsigned selected=CollectiveWire::waves;
  for(unsigned i=0;i<CollectiveWire::waves;++i)if((pending_&(1u<<i))&&due(now,dueAt_[i])&&
     (selected==CollectiveWire::waves||int32_t(dueAt_[i]-dueAt_[selected])<0))selected=i;
  if(selected==CollectiveWire::waves)return false;
  const auto bit=uint8_t(1u<<selected);forwarded_|=bit;
  // Re-send the same logical wave with a fresh countdown; receivers
  // still deduplicate by origin + event ID + wave, including v0.6.5.5.
  if(++attempts_[selected]>=CollectiveWire::attemptsPerWave)pending_&=uint8_t(~bit);
  else dueAt_[selected]=now+CollectiveWire::repeatMs;
  f=event_;f.wave=uint8_t(selected);f.hops=hop_[selected];f.remaining=uint16_t((startAt_-now+9)/10);
  return true;
 }
 bool expire(uint32_t now){
  if(active_&&due(now,startAt_+CollectiveWire::graceMs)){retire(now);return true;}return false;
 }
 bool launch(uint32_t now,bool idle,F& out){
  if(expire(now)||!active_||!idle||!due(now,startAt_))return false;
  out=event_;retire(now);return true;
 }
};
}

// Independent T1 advertising format. Existing PXEV/PXLD/PXGS/PXM bytes unchanged.
// 48-byte UTF-8 text plus duration; arbitrary byte boundaries, validation only
// after complete assembly. Each authenticated fragment retains origin and ID.
namespace GroupTextWire {
constexpr size_t size=28,chunk=4,capacity=RemoteWire::maxGroupText+1,maxFragments=(capacity+chunk-1)/chunk;
constexpr uint32_t leadMs=45000,holdMs=500,gapMs=100; // leadMs is the legacy wire ceiling
// Short messages use the same 20s window as actions. Large messages need
// additional slots for their fragments and two passes; older nodes understand
// the transmitted remaining countdown without a protocol/version change.
constexpr unsigned attemptsFor(unsigned fragments){return fragments<=8?3:2;}
constexpr uint32_t plannedLeadMs(unsigned length){
 const unsigned fragments=(length+1+chunk-1)/chunk;
 return 20000+(fragments>8?(fragments-8)*1000:0);
}
struct Frame {
 uint8_t origin[6]{},index=0,count=0,hops=0,tail=0,data[chunk]{};
 uint32_t id=0;uint16_t remaining=0;
};
inline bool valid(const Frame& f){
 if(!f.id||MeshWire::zero(f.origin)||!f.count||f.count>maxFragments||f.index>=f.count||f.hops>CollectiveWire::maxRelays||
    !f.tail||f.tail>chunk||!f.remaining||f.remaining>leadMs/10)return false;
 const size_t length=(f.count-1)*chunk+f.tail;
 if(length<2||length>capacity)return false;
 if(f.index==f.count-1)for(unsigned i=f.tail;i<chunk;++i)if(f.data[i])return false;
 return true;
}
inline bool encode(const Frame& f,uint8_t* b,size_t n,const uint8_t* key){
 if(!b||!key||n!=size||!valid(f))return false;
 Protocol::write16(b,Protocol::company);std::memcpy(b+2,f.origin,6);b[8]='T';b[9]='1';
 Protocol::write32(b+10,f.id);Protocol::write16(b+14,f.remaining);
 b[16]=uint8_t((f.index<<4)|(f.count-1));b[17]=uint8_t(f.hops|((f.tail-1)<<2));
 std::memcpy(b+18,f.data,chunk);const auto tag=CollectiveWire::sipHash(b,22,key);
 for(unsigned i=0;i<6;++i)b[22+i]=uint8_t(tag>>(8*i));return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f,const uint8_t* key){
 if(!b||!key||n!=size||Protocol::read16(b)!=Protocol::company||b[8]!='T'||b[9]!='1'||(b[17]&0xf0))return false;
 const auto tag=CollectiveWire::sipHash(b,22,key);uint8_t difference=0;
 for(unsigned i=0;i<6;++i)difference|=uint8_t(b[22+i]^uint8_t(tag>>(8*i)));
 if(difference)return false;
 Frame d{};std::memcpy(d.origin,b+2,6);d.id=Protocol::read32(b+10);d.remaining=Protocol::read16(b+14);
 d.index=b[16]>>4;d.count=(b[16]&15)+1;d.hops=b[17]&3;d.tail=((b[17]>>2)&3)+1;std::memcpy(d.data,b+18,chunk);
 if(!valid(d))return false;f=d;return true;
}
}
namespace GroupText {
class Session {
 using F=GroupTextWire::Frame;
 static constexpr unsigned N=GroupTextWire::maxFragments,C=GroupTextWire::chunk;
 uint8_t local_[6]{},bytes_[N*C]{},hops_[N]{},attempts_[N]{};
 uint32_t dueAt_[N]{},at_=0;
 uint16_t received_=0,pending_=0;
 F event_{};bool active_=false;
 struct Recent {uint8_t origin[6]{};uint32_t id=0,at=0;};
 Recent recent_[32]{};unsigned pos_=0;
 static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
 bool same(const F& f)const{return f.id==event_.id&&MeshWire::equal(f.origin,event_.origin);}
 bool seen(const F& f,uint32_t now)const{for(const auto& r:recent_)if(r.id==f.id&&MeshWire::equal(r.origin,f.origin)&&now-r.at<CollectiveWire::cacheMs)return true;return false;}
 void adopt(const F& f,uint32_t at){event_=f;at_=at;received_=pending_=0;std::memset(attempts_,0,sizeof(attempts_));std::memset(bytes_,0,sizeof(bytes_));active_=true;}
 void retire(uint32_t now){auto& r=recent_[pos_++%32];std::memcpy(r.origin,event_.origin,6);r.id=event_.id;r.at=now;active_=false;pending_=0;}
public:
 void begin(const uint8_t* mac){std::memcpy(local_,mac,6);}
 bool busy()const{return active_;}
 bool hasPending(uint32_t now)const{return active_&&!due(now,at_)&&pending_;}
 const F& event()const{return event_;}
 uint32_t startAt()const{return at_;}
 bool complete()const{return active_&&received_==uint16_t((1u<<event_.count)-1);}
 void cancel(uint32_t now){if(active_)retire(now);}
 void ignore(const F& f,uint32_t now){
  if(seen(f,now)||(active_&&same(f)))return;
  auto& r=recent_[pos_++%32];std::memcpy(r.origin,f.origin,6);r.id=f.id;r.at=now;
 }
 bool start(const RemoteWire::Command& c,uint32_t id,uint32_t now){
  if(active_||c.op!=RemoteWire::CollectiveText||!RemoteWire::valid(c))return false;
  F f{};std::memcpy(f.origin,local_,6);f.id=id;f.remaining=GroupTextWire::plannedLeadMs(c.length)/10;
  const unsigned len=c.length+1;f.count=(len+C-1)/C;f.tail=(len-1)%C+1;
  if(!GroupTextWire::valid(f)||seen(f,now))return false;
  adopt(f,now+GroupTextWire::plannedLeadMs(c.length));bytes_[0]=c.duration;std::memcpy(bytes_+1,c.payload,c.length);
  for(unsigned i=0;i<f.count;++i){received_|=uint16_t(1u<<i);pending_|=uint16_t(1u<<i);hops_[i]=0;dueAt_[i]=now;}
  return true;
 }
 bool receive(const F& f,uint32_t now,uint32_t rx){
  if(!GroupTextWire::valid(f)||MeshWire::equal(f.origin,local_)||seen(f,now)||int32_t(now-rx)>1500)return false;
  const uint32_t estimate=rx+uint32_t(f.remaining)*10;if(due(now,estimate))return false;
  if(active_){
   if(due(now,at_))return false;
   if(!same(f)){const int cmp=std::memcmp(f.origin,event_.origin,6);if(cmp>0||(cmp==0&&f.id>=event_.id))return false;retire(now);adopt(f,estimate);}
   else if(f.count!=event_.count||f.tail!=event_.tail)return false;
  }else adopt(f,estimate);
  const uint16_t bit=uint16_t(1u<<f.index);
  if(received_&bit){if(std::memcmp(bytes_+f.index*C,f.data,C))return false;}
  else {std::memcpy(bytes_+f.index*C,f.data,C);received_|=bit;}
  if(int32_t(estimate-at_)<0)at_=estimate;
  if(f.hops<CollectiveWire::maxRelays){
   if(!(pending_&bit)&&attempts_[f.index]==0){
    uint32_t h=f.id^(f.index+1u)*0x9e3779b9u;for(auto b:local_)h=(h^b)*16777619u;
    pending_|=bit;hops_[f.index]=f.hops+1;dueAt_[f.index]=now+100+h%500;
   }else if((pending_&bit)&&f.hops+1<hops_[f.index])hops_[f.index]=f.hops+1;
  }
  return true;
 }
 bool take(uint32_t now,F& f){
  if(!active_||due(now,at_))return false;
  unsigned i=N;
  for(unsigned j=0;j<event_.count;++j)if((pending_&(1u<<j))&&due(now,dueAt_[j])&&
    (i==N||attempts_[j]<attempts_[i]||(attempts_[j]==attempts_[i]&&int32_t(dueAt_[j]-dueAt_[i])<0)))i=j;
  if(i==N)return false;
  f=event_;f.index=i;f.hops=hops_[i];f.remaining=uint16_t((at_-now+9)/10);std::memcpy(f.data,bytes_+i*C,C);
  if(++attempts_[i]>=GroupTextWire::attemptsFor(event_.count))pending_&=uint16_t(~(1u<<i));else dueAt_[i]=now+1200;
  return true;
 }
 bool expire(uint32_t now){if(active_&&due(now,at_+CollectiveWire::graceMs)){retire(now);return true;}return false;}
 bool launch(uint32_t now,bool idle,RemoteWire::Command& c){
  if(expire(now)||!active_||!due(now,at_)||!idle||!complete())return false;
  RemoteWire::Command out{};out.op=RemoteWire::CollectiveText;out.id=event_.id;out.ttl=60;out.duration=bytes_[0];out.length=(event_.count-1)*C+event_.tail-1;
  std::memcpy(out.payload,bytes_+1,out.length);retire(now);
  if(!RemoteWire::valid(out))return false;out.op=RemoteWire::Text;c=out;return true;
 }
};
}


// GA/GR: optional authenticated bitmap chunks / missing-chunk requests.
// They are scoped to the already authenticated G2 (leader MAC, event ID,
// content ID) reservation. No flash writes or unsolicited presentation.
namespace AssetMeshWire {
constexpr unsigned size=28,chunk=7,parts=RemoteWire::AssetWire::bitmapSize/chunk;
constexpr uint32_t all=UINT32_MAX,holdMs=400,gapMs=80;
constexpr uint8_t version=1,maxHops=3,maxRequestRound=15;
static_assert(parts==32&&parts*chunk==RemoteWire::AssetWire::bitmapSize,"Bitmap wire geometry");
enum Type:uint8_t { Data=0,Request=1 };
struct Frame{
 uint8_t sender[6]{},type=Data,index=0,hops=0,wave=0,round=0;
 uint8_t data[chunk]{},leaderSuffix[3]{};
 uint32_t id=0,missing=0;
};
inline bool valid(const Frame& f){
 if(!f.id||MeshWire::zero(f.sender))return false;
 if(f.type==Data)return f.index<parts&&f.hops<=maxHops&&f.wave<=1;
 return f.type==Request&&f.hops>=1&&f.hops<=maxHops+1&&f.round<=maxRequestRound&&f.missing!=0;
}
inline bool encode(const Frame& f,uint8_t* b,size_t n,const uint8_t* key){
 if(!b||!key||n!=size||!valid(f))return false;
 memset(b,0,n);Protocol::write16(b,Protocol::company);memcpy(b+2,f.sender,6);b[8]='G';b[9]=f.type==Data?'A':'R';Protocol::write32(b+10,f.id);
 if(f.type==Data){b[14]=uint8_t(f.index|(f.hops<<5)|(f.wave<<7));memcpy(b+15,f.data,chunk);}
 else{b[14]=uint8_t((f.round<<4)|f.hops);Protocol::write32(b+15,f.missing);memcpy(b+19,f.leaderSuffix,3);}
 const uint64_t tag=CollectiveWire::sipHash(b,22,key);for(unsigned i=0;i<6;++i)b[22+i]=uint8_t(tag>>(8*i));return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f,const uint8_t* key){
 if(!b||!key||n!=size||Protocol::read16(b)!=Protocol::company||b[8]!='G'||(b[9]!='A'&&b[9]!='R'))return false;
 uint64_t tag=CollectiveWire::sipHash(b,22,key);uint8_t diff=0;for(unsigned i=0;i<6;++i)diff|=uint8_t(b[22+i]^uint8_t(tag>>(8*i)));if(diff)return false;
 Frame d{};memcpy(d.sender,b+2,6);d.id=Protocol::read32(b+10);
 if(b[9]=='A'){d.index=b[14]&31;d.hops=(b[14]>>5)&3;d.wave=b[14]>>7;memcpy(d.data,b+15,chunk);}
 else{d.type=Request;d.hops=b[14]&15;d.round=b[14]>>4;d.missing=Protocol::read32(b+15);memcpy(d.leaderSuffix,b+19,3);}
 if(!valid(d))return false;f=d;return true;
}
}
namespace AssetMesh {
class Transfer {
 using W=AssetMeshWire::Frame;
 static constexpr unsigned N=AssetMeshWire::parts,C=AssetMeshWire::chunk,B=RemoteWire::AssetWire::bitmapSize,H=RemoteWire::AssetWire::idSize;
 static constexpr uint32_t all=AssetMeshWire::all;
 uint8_t local_[6]{},leader_[6]{},hash_[H]{},bitmap_[B]{};
 bool active_=false,owner_=false,verified_=false;
 uint32_t id_=0,got_=0,pending_=0,sent_=0,requested_=0,first_=0,second_=0,nextRequest_=0;
 uint8_t reqRound_=0,wave_=0,hop_[N]{},lastWave_[N]{},queuedWave_[N]{};
 uint32_t due_[N]{},sentAt_[N]{};
 struct RequestSlot{W f{};uint32_t at=0;bool used=false,pending=false;} requests_[48]{};
 // Two RAM-only, content-addressed cache entries. Neither overwrites NVS slots.
 struct Cached{uint8_t hash[H]{},bitmap[B]{};uint32_t usedAt=0;bool used=false;} cache_[2]{};
 static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
 uint32_t jitter(unsigned i)const{return 60+(id_^uint32_t(i*67)^uint32_t(local_[5]*37))%200;}
 void memCache(uint32_t now){
  Cached* slot=nullptr;
  for(auto& r:cache_)if(r.used&&!memcmp(r.hash,hash_,H)){slot=&r;break;}
  if(!slot)for(auto& r:cache_)if(!r.used){slot=&r;break;}
  if(!slot)slot=now-cache_[0].usedAt>=now-cache_[1].usedAt?&cache_[0]:&cache_[1];
  slot->used=true;slot->usedAt=now;memcpy(slot->hash,hash_,H);memcpy(slot->bitmap,bitmap_,B);
 }
 void queue(unsigned i,uint8_t h,uint8_t w,uint32_t now,bool repair=false){
  if(h>AssetMeshWire::maxHops)return;
  const uint32_t bit=uint32_t(1)<<i;
  if(!repair&&(sent_&bit)&&lastWave_[i]==w&&now-sentAt_[i]<5000)return;
  if(pending_&bit){if(h<hop_[i])hop_[i]=h;queuedWave_[i]=w;return;}
  pending_|=bit;hop_[i]=h;queuedWave_[i]=w;due_[i]=now+jitter(i);
 }
 void data(W& f,unsigned i,uint8_t h,uint8_t w){
  f={};f.id=id_;f.index=i;f.hops=h;f.wave=w;memcpy(f.sender,leader_,6);memcpy(f.data,bitmap_+i*C,C);
 }
 void request(W& f,uint8_t depth){
  f={};f.type=AssetMeshWire::Request;f.id=id_;f.hops=depth;f.round=reqRound_++;f.missing=~got_;
  memcpy(f.sender,local_,6);memcpy(f.leaderSuffix,leader_+3,3);
 }
 bool verify(uint32_t now){
  if(got_!=all)return false;
  uint8_t id[H];RemoteWire::AssetWire::digest(bitmap_,id);
  if(memcmp(id,hash_,H)){got_=pending_=sent_=0;verified_=false;nextRequest_=now;return false;}
  verified_=true;memCache(now);return true;
 }
public:
 void clear(){
  active_=owner_=verified_=false;id_=got_=pending_=sent_=requested_=first_=second_=0;reqRound_=wave_=0;
  for(auto& r:requests_)r={};
 }
 void begin(const uint8_t* local,const uint8_t* leader,uint32_t id,const uint8_t* hash,uint32_t now,bool owner){
  clear();active_=true;owner_=owner;id_=id;memcpy(local_,local,6);memcpy(leader_,leader,6);memcpy(hash_,hash,H);
  nextRequest_=now+8500+jitter(0);
  for(auto& r:cache_)if(r.used&&!memcmp(hash,r.hash,H)){
   memcpy(bitmap_,r.bitmap,B);got_=all;r.usedAt=now;verified_=true;break;
  }
 }
 bool active()const{return active_;}
 bool ready()const{return active_&&verified_;}
 const uint8_t* hash()const{return active_?hash_:nullptr;}
 const uint8_t* bitmap()const{return ready()?bitmap_:nullptr;}
 uint32_t mask()const{return got_;}
 bool provide(const uint8_t* bits,uint32_t now){
  if(!active_||!bits)return false;
  uint8_t h[H];RemoteWire::AssetWire::digest(bits,h);if(memcmp(h,hash_,H))return false;
  memcpy(bitmap_,bits,B);got_=all;verified_=true;memCache(now);return true;
 }
 // Owner receives missing masks; followers relay only upstream requests from
 // deeper hops, repairing cached fragments locally. Rounds suppress duplicates.
 bool receive(const W& f,uint32_t now,uint8_t depth){
  if(!active_||!AssetMeshWire::valid(f)||f.id!=id_)return false;
  if(f.type==AssetMeshWire::Data){
   if(owner_||!MeshWire::equal(f.sender,leader_))return false;
   const uint32_t bit=uint32_t(1)<<f.index;
   uint8_t* dst=bitmap_+f.index*C;
   if(got_&bit){if(memcmp(dst,f.data,C))return false;}
   else{memcpy(dst,f.data,C);got_|=bit;}
   if(f.hops<AssetMeshWire::maxHops&&f.hops+1<=depth)queue(f.index,f.hops+1,f.wave,now);
   if(!verified_&&got_==all)verify(now);
   return true;
  }
  if(MeshWire::equal(f.sender,local_)||memcmp(f.leaderSuffix,leader_+3,3)||(!owner_&&(!depth||depth>=f.hops)))return false;
  RequestSlot* slot=nullptr;
  for(auto& r:requests_){
   if(r.used&&MeshWire::equal(r.f.sender,f.sender)){if(f.round<=r.f.round)return false;slot=&r;break;}
   if(!r.used&&!slot)slot=&r;
  }
  if(!slot)return false;
  slot->used=true;slot->pending=false;slot->f=f;slot->at=now+jitter(f.round);
  if(owner_){requested_|=f.missing;return true;}
  // Only the closer relay answers; never exceed the data hop ceiling.
  if(depth<=AssetMeshWire::maxHops){
   const uint32_t available=f.missing&got_;
   for(unsigned i=0;i<N;++i)if(available&(uint32_t(1)<<i))queue(i,depth,uint8_t(f.round&1),now,true);
   slot->f.missing&=~available;
  }
  if(slot->f.missing){slot->f.hops=depth;slot->pending=true;}
  return true;
 }
 bool hasTx(uint32_t now)const{
  if(!active_)return false;
  if(owner_)return ready()&&(first_!=all||second_!=all||requested_);
  if(pending_||(!verified_&&reqRound_<=AssetMeshWire::maxRequestRound&&due(now,nextRequest_)))return true;
  for(const auto& r:requests_)if(r.pending)return true;return false;
 }
 bool take(uint32_t now,uint8_t depth,W& f){
  if(!active_)return false;
  if(owner_){
   if(!ready())return false;
   uint32_t mask=first_!=all?~first_:second_!=all?~second_:requested_;
   if(!mask)return false;
   unsigned i=0;while(!(mask&(uint32_t(1)<<i)))++i;
   uint32_t bit=uint32_t(1)<<i;
   if(first_!=all){first_|=bit;data(f,i,0,0);}
   else if(second_!=all){second_|=bit;data(f,i,0,1);}
   else{data(f,i,0,wave_);wave_^=1;}
   requested_&=~bit;return true;
  }
  if(depth&&!verified_&&reqRound_<=AssetMeshWire::maxRequestRound&&due(now,nextRequest_)){
   request(f,depth);nextRequest_=now+4300+unsigned(local_[5])*3;return true;
  }
  for(auto& r:requests_)if(r.pending&&due(now,r.at)){f=r.f;r.pending=false;return true;}
  int selected=-1;for(unsigned i=0;i<N;++i)if((pending_&(uint32_t(1)<<i))&&due(now,due_[i])&&(selected<0||int32_t(due_[i]-due_[selected])<0))selected=i;
  if(selected<0)return false;
  const unsigned i=unsigned(selected);const uint32_t bit=uint32_t(1)<<i;
  pending_&=~bit;sent_|=bit;lastWave_[i]=queuedWave_[i];sentAt_[i]=now;data(f,i,hop_[i],queuedWave_[i]);return true;
 }
};
}

// G2: confirmed phone events. Separate magics keep every deployed decoder and
// command unchanged. Payload kind is independent of firmware presentation IDs.
namespace ConfirmedWire {
constexpr size_t size=28,chunk=4,maxPayload=50,maxFragments=13;
constexpr uint32_t maxLeadMs=70000,holdMs=500,gapMs=100;
constexpr uint8_t timingVersion=2,readyWaves=6,ackWaves=4;
constexpr uint32_t responseGapMs=2300;
enum Type:uint8_t { Data=0,Ready=1,Commit=2,Ack=3,Abort=4 };
enum Kind:uint8_t { Action=1,Text=2,Mood=3,AssetRef=4 }; // Optional: READY only after verified bitmap.
struct Frame {
 uint8_t sender[6]{},type=Data,hops=0,round=0,index=0,count=0,tail=0,data[6]{};
 uint32_t id=0;uint16_t remaining=0;
};
inline bool valid(const Frame& f){
 if(!f.id||MeshWire::zero(f.sender)||f.type>Abort)return false;
 if(f.type==Data){
  if(!f.count||f.count>maxFragments||f.index>=f.count||!f.tail||f.tail>chunk||f.hops>3||!f.remaining||f.remaining>maxLeadMs/10)return false;
  unsigned n=(f.count-1)*chunk+f.tail;
  if(n<3||n>maxPayload)return false;
  if(f.index==f.count-1)for(unsigned i=f.tail;i<chunk;++i)if(f.data[i])return false;
  return true;
 }
 if(f.round>15)return false;
 if(f.type==Ready||f.type==Ack)return f.hops>=1&&f.hops<=4&&!MeshWire::zero(f.data)&&!MeshWire::equal(f.data,f.sender)&&!f.remaining;
 if(f.hops>3)return false;
 if(f.type==Commit)return f.remaining>0&&f.remaining<=maxLeadMs/10;
 return !f.remaining&&!Protocol::read32(f.data);
}
inline bool encode(const Frame& f,uint8_t* b,size_t n,const uint8_t* key){
 if(!b||!key||n!=size||!valid(f))return false;
 memset(b,0,n);Protocol::write16(b,Protocol::company);memcpy(b+2,f.sender,6);b[8]='G';b[9]=f.type==Data?'2':'C';
 Protocol::write32(b+10,f.id);
 if(f.type==Data){
  Protocol::write16(b+14,f.remaining);b[16]=uint8_t((f.index<<4)|(f.count-1));b[17]=uint8_t(f.hops|((f.tail-1)<<2));memcpy(b+18,f.data,4);
 }else{
  b[16]=f.type;b[17]=uint8_t((f.round<<4)|f.hops);
  if(f.type==Ready||f.type==Ack){memcpy(b+14,f.data,2);memcpy(b+18,f.data+2,4);}
  else {Protocol::write16(b+14,f.remaining);memcpy(b+18,f.data,4);}
 }
 auto tag=CollectiveWire::sipHash(b,22,key);for(unsigned i=0;i<6;++i)b[22+i]=uint8_t(tag>>(8*i));return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f,const uint8_t* key){
 if(!b||!key||n!=size||Protocol::read16(b)!=Protocol::company||b[8]!='G'||(b[9]!='2'&&b[9]!='C'))return false;
 auto tag=CollectiveWire::sipHash(b,22,key);uint8_t diff=0;for(unsigned i=0;i<6;++i)diff|=uint8_t(b[22+i]^uint8_t(tag>>(8*i)));if(diff)return false;
 Frame d{};memcpy(d.sender,b+2,6);d.id=Protocol::read32(b+10);
 if(b[9]=='2'){
  if(b[17]&0xf0)return false;
  d.remaining=Protocol::read16(b+14);d.index=b[16]>>4;d.count=(b[16]&15)+1;d.hops=b[17]&3;d.tail=((b[17]>>2)&3)+1;memcpy(d.data,b+18,4);
 }else{
  d.type=b[16];if(d.type==Data)return false;
  d.round=b[17]>>4;d.hops=b[17]&15;
  if(d.type==Ready||d.type==Ack){memcpy(d.data,b+14,2);memcpy(d.data+2,b+18,4);}
  else{d.remaining=Protocol::read16(b+14);memcpy(d.data,b+18,4);}
 }
 if(!valid(d))return false;f=d;return true;
}
inline uint32_t digest(const uint8_t* b,unsigned n){uint32_t h=2166136261u;for(unsigned i=0;i<n;++i)h=(h^b[i])*16777619u;return h;}
constexpr uint32_t extra(unsigned n){return n>4?n-4:0;}
constexpr uint32_t prepareMs(uint8_t kind,unsigned length,unsigned peers){
 if(kind==AssetRef)return maxLeadMs-(8000+extra(peers)*250);
 return (kind==Text?24000+((length+2+3)/4>4?((length+2+3)/4-4)*1000:0):20000)+extra(peers)*400;
}
constexpr uint32_t commitMs(unsigned peers){return 8000+extra(peers)*250;}
}
namespace Confirmed {
enum Phase:uint8_t { Idle=0,Preparing=1,Committed=2,Started=3,Aborted=4,Missed=5 };
struct Report{uint32_t request=0;uint8_t phase=Idle,expected=0,ready=0,acked=0;uint16_t seconds=0;};
class Session {
 using F=ConfirmedWire::Frame;
 static constexpr unsigned N=ConfirmedWire::maxFragments,C=ConfirmedWire::chunk;
 uint8_t local_[6]{},leader_[6]{},bytes_[N*C]{},depth_=0,count_=0,tail_=0;
 uint8_t attempts_[N]{},hop_[N]{};
 uint32_t dataDue_[N]{},id_=0,at_=0,cutoff_=0,created_=0,terminalAt_=0,nextControl_=0;
 uint16_t got_=0,pending_=0;
 uint8_t phase_=Idle,round_=0,expected_=0,ready_=0,ack_=0,readyWave_=0,ackWave_=0;
 uint32_t nextReady_=0,nextAck_=0;
 bool owner_=false,readySent_=false,validPayload_=false;
 RemoteWire::Command presentation_{};
 AssetMesh::Transfer asset_;
 uint32_t request_=0;
 struct Peer{uint8_t mac[6]{};bool ready=false,ack=false;} peers_[48]{};
 struct Recent{uint8_t mac[6]{};uint32_t id=0,at=0;} recent_[32]{};unsigned pos_=0;
 struct Control{F f{};uint32_t dueAt=0;uint8_t sent=0;bool used=false;} ctrl_[120]{};
 static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
 bool matches(const F& f)const{return id_==f.id&&MeshWire::equal(leader_,f.sender);}
 bool seen(const F& f,uint32_t now)const{for(const auto& r:recent_)if(r.id==f.id&&MeshWire::equal(r.mac,f.sender)&&now-r.at<90000)return true;return false;}
 void remember(uint32_t now){if(!id_)return;auto& r=recent_[pos_++%32];memcpy(r.mac,leader_,6);r.id=id_;r.at=now;}
 uint32_t delay(const F& f)const{uint32_t h=f.id^uint32_t(f.type+17*f.index+f.round)*0x9e3779b9u;for(auto b:local_)h=(h^b)*16777619u;for(auto b:f.sender)h=(h^b)*16777619u;return 80+h%420;}
 unsigned length()const{return count_?(count_-1)*C+tail_:0;}
 bool complete()const{return count_&&got_==uint16_t((1u<<count_)-1);}
 uint32_t digest()const{return ConfirmedWire::digest(bytes_,length());}
 bool payloadReady()const{return validPayload_&&(bytes_[0]!=ConfirmedWire::AssetRef||asset_.ready());}
 bool parse(uint32_t now){
  if(!complete()||length()<3)return false;
  RemoteWire::Command p{};p.id=id_;p.ttl=60;p.duration=bytes_[1];p.length=length()-2;
  switch(bytes_[0]){
   case ConfirmedWire::Action:p.op=RemoteWire::Action;break;
   case ConfirmedWire::Text:p.op=RemoteWire::Text;break;
   case ConfirmedWire::Mood:p.op=RemoteWire::Mood;break;
   case ConfirmedWire::AssetRef:
    if(p.length!=RemoteWire::AssetWire::idSize||p.duration<1||p.duration>30)return false;
    p.op=RemoteWire::ConfirmedAsset;memcpy(p.payload,bytes_+2,p.length);presentation_=p;
    asset_.begin(local_,leader_,id_,p.payload,now,owner_);return true;
   default:return false;
  }
  memcpy(p.payload,bytes_+2,p.length);if(!RemoteWire::valid(p))return false;presentation_=p;return true;
 }
 void reset(const uint8_t* leader,uint32_t id,uint32_t now,uint32_t start,bool owner){
  remember(now);memcpy(leader_,leader,6);id_=id;at_=start;created_=now;owner_=owner;
  phase_=Preparing;round_=expected_=ready_=ack_=depth_=count_=tail_=readyWave_=ackWave_=0;nextReady_=nextAck_=now;
  got_=pending_=0;readySent_=validPayload_=false;request_=0;presentation_={};asset_.clear();
  memset(bytes_,0,sizeof(bytes_));memset(attempts_,0,sizeof(attempts_));for(auto& s:ctrl_)s={};for(auto& p:peers_)p={};
 }
 void terminate(uint8_t phase,uint32_t now){phase_=phase;terminalAt_=now;pending_=0;}
 void enqueue(F f,uint32_t now,bool own=false){
  // READY/ACK waves replace the previous round per sender/type. This keeps
  // the queue bounded for 48 members and allows a new wave through a relay
  // even when all earlier repetitions were lost. Never requeue older waves.
  Control* slot=nullptr;
  const bool response=f.type==ConfirmedWire::Ready||f.type==ConfirmedWire::Ack;
  for(auto& s:ctrl_){
   if(s.used&&s.f.type==f.type&&MeshWire::equal(s.f.sender,f.sender)){
    if(response){
     if(f.round<=s.f.round)return;
     // Preserve a pending first attempt (earlier dueAt), but update the round.
     const uint32_t first=s.sent?now+(own?delay(f)/2:delay(f)):s.dueAt;
     s.f=f;s.sent=0;s.dueAt=first;return;
    }
    if(s.f.round==f.round)return;
   }
   if(!s.used&&!slot)slot=&s;
  }
  if(!slot)return;slot->used=true;slot->f=f;slot->sent=0;slot->dueAt=now+(own?delay(f)/2:delay(f));
 }
 void response(uint8_t type,uint8_t wave,uint32_t now){
  F f{};memcpy(f.sender,local_,6);memcpy(f.data,leader_,6);f.id=id_;f.type=type;f.hops=depth_;f.round=wave;enqueue(f,now,true);
 }
 void repeatReady(uint32_t now){
  if(!owner_&&phase_==Preparing&&payloadReady()&&readyWave_<ConfirmedWire::readyWaves&&due(now,nextReady_)){
   response(ConfirmedWire::Ready,readyWave_++,now);
   // Independently skew retry waves; avoid lockstep between nearby nodes.
   nextReady_=now+ConfirmedWire::responseGapMs+unsigned(local_[5])*3u;
  }
 }
 void repeatAck(uint32_t now){
  if(!owner_&&(phase_==Committed||phase_==Started)&&ackWave_<ConfirmedWire::ackWaves&&!due(now,at_+3000)&&due(now,nextAck_)){
   response(ConfirmedWire::Ack,ackWave_++,now);nextAck_=now+ConfirmedWire::responseGapMs+unsigned(local_[5])*2u;
  }
 }
 void ownControl(uint8_t type,uint32_t now){
  F f{};memcpy(f.sender,leader_,6);f.id=id_;f.type=type;f.round=round_++;
  if(type==ConfirmedWire::Commit){f.remaining=uint16_t((at_-now+9)/10);Protocol::write32(f.data,digest());}
  enqueue(f,now,true);nextControl_=now+1600;
 }
 void abort(uint32_t now){terminate(Aborted,now);round_=0;nextControl_=now;}
 void advance(uint32_t now){
  if(owner_&&phase_==Preparing){
   if(due(now,cutoff_))abort(now);
   else if(payloadReady()&&ready_==expected_&&now-created_>=500){
    // All mandatory neighbors are ready: shorten the initial conservative
    // deadline, leaving the full commit propagation window from this instant.
    const uint32_t early=now+ConfirmedWire::commitMs(expected_);
    if(int32_t(early-at_)<0)at_=early;
    phase_=Committed;pending_=0;round_=0;nextControl_=now;
   }
  }
  if((phase_==Preparing||phase_==Committed)&&due(now,at_+1500)){terminate(Missed,now);}
  if(phase_==Preparing&&!owner_&&due(now,at_))terminate(Missed,now);
  repeatReady(now);repeatAck(now);
  if(owner_&&phase_==Committed&&!due(now,at_)&&round_<16&&due(now,nextControl_)&&(round_<3||ack_<expected_))ownControl(ConfirmedWire::Commit,now);
  if(owner_&&phase_==Aborted&&round_<3&&due(now,nextControl_)&&now-terminalAt_<5000)ownControl(ConfirmedWire::Abort,now);
 }
 bool controlAllowed(const F& f,uint32_t now)const{
  if(f.type==ConfirmedWire::Abort)return phase_==Aborted&&now-terminalAt_<5000;
  if(f.type==ConfirmedWire::Ready)return phase_==Preparing&&!due(now,at_);
  if(f.type==ConfirmedWire::Commit)return phase_==Committed&&!due(now,at_);
  return f.type==ConfirmedWire::Ack&&(phase_==Committed||phase_==Started)&&!due(now,at_+3000);
 }
public:
 void begin(const uint8_t* mac){memcpy(local_,mac,6);}
 bool busy()const{return phase_==Preparing||phase_==Committed;}
 uint8_t phase()const{return phase_;}
 uint32_t eventId()const{return id_;}
 const uint8_t* leader()const{return leader_;}
 uint32_t startAt()const{return at_;}
 uint32_t phaseDeadline()const{return owner_&&phase_==Preparing?cutoff_:at_;}
 bool isOwner()const{return owner_;}
 uint8_t kind()const{return validPayload_?bytes_[0]:0;}
 unsigned missingReady(uint8_t (*out)[6],unsigned capacity)const{
  unsigned n=0;if(!owner_||!out)return 0;
  for(unsigned i=0;i<expected_&&n<capacity;++i)if(!peers_[i].ready)memcpy(out[n++],peers_[i].mac,6);
  return n;
 }
 void tick(uint32_t now){advance(now);}
 bool hasTx(uint32_t now)const{
  if(phase_==Preparing&&!due(now,at_)&&(pending_||asset_.hasTx(now)))return true;
  if(owner_&&phase_==Aborted&&round_<3&&now-terminalAt_<5000)return true;
  for(const auto& s:ctrl_)if(s.used&&s.sent<2&&controlAllowed(s.f,now))return true;
  return false;
 }
 Report report(uint32_t now)const{
  if(!owner_)return {};
  const uint32_t until=phaseDeadline();
  return {request_,phase_,expected_,ready_,ack_,uint16_t(busy()&&!due(now,until)?(until-now+999)/1000:0)};
 }
private:
 bool beginPayload(const RemoteWire::Command& c,uint8_t k,const uint8_t* payload,unsigned length,uint32_t id,uint32_t now,const uint8_t (*members)[6],unsigned n){
  if(busy()||hasTx(now)||!id||n>48||(!members&&n)||!RemoteWire::valid(c))return false;
  const auto prep=ConfirmedWire::prepareMs(k,length,n),commit=ConfirmedWire::commitMs(n);
  reset(local_,id,now,now+prep+commit,true);cutoff_=now+prep;request_=c.id;
  for(unsigned i=0;i<n;++i){
   if(MeshWire::zero(members[i])||MeshWire::equal(members[i],local_))continue;bool duplicate=false;
   for(unsigned j=0;j<expected_;++j)if(MeshWire::equal(peers_[j].mac,members[i]))duplicate=true;
   if(!duplicate)memcpy(peers_[expected_++].mac,members[i],6);
  }
  unsigned len=length+2;count_=(len+C-1)/C;tail_=(len-1)%C+1;bytes_[0]=k;bytes_[1]=c.duration;memcpy(bytes_+2,payload,length);
  got_=pending_=uint16_t((1u<<count_)-1);for(unsigned i=0;i<count_;++i){hop_[i]=0;dataDue_[i]=now;}
  validPayload_=parse(now);return validPayload_;
 }
public:
 bool start(const RemoteWire::Command& c,uint32_t id,uint32_t now,const uint8_t (*members)[6],unsigned n){
  if(c.op!=RemoteWire::ConfirmedAction&&c.op!=RemoteWire::ConfirmedText&&c.op!=RemoteWire::ConfirmedMood)return false;
  const uint8_t k=c.op==RemoteWire::ConfirmedAction?ConfirmedWire::Action:c.op==RemoteWire::ConfirmedText?ConfirmedWire::Text:ConfirmedWire::Mood;
  return beginPayload(c,k,c.payload,c.length,id,now,members,n);
 }
 bool startAsset(const RemoteWire::Command& c,const RemoteWire::AssetWire::Record& r,uint32_t id,uint32_t now,const uint8_t (*members)[6],unsigned n){
  if(c.op!=RemoteWire::ConfirmedAsset||!RemoteWire::AssetWire::valid(r))return false;
  return beginPayload(c,ConfirmedWire::AssetRef,r.id,sizeof(r.id),id,now,members,n)&&asset_.provide(r.bitmap,now);
 }
 const uint8_t* assetId()const{return kind()==ConfirmedWire::AssetRef?asset_.hash():nullptr;}
 const uint8_t* assetBitmap()const{return asset_.bitmap();}
 bool provideAsset(const uint8_t* bits,uint32_t now){
  if(phase_!=Preparing||!assetId()||!asset_.provide(bits,now))return false;
  repeatReady(now);return true;
 }
 bool receiveAsset(const AssetMeshWire::Frame& f,uint32_t now,uint32_t rx){
  if(phase_!=Preparing||!assetId()||int32_t(now-rx)>1500||f.id!=id_)return false;
  if(owner_&&f.type==AssetMeshWire::Request){
   bool eligible=false;for(unsigned i=0;i<expected_;++i)if(MeshWire::equal(f.sender,peers_[i].mac)&&!peers_[i].ready){eligible=true;break;}
   if(!eligible)return false;
  }
  const bool accepted=asset_.receive(f,now,depth_);
  if(accepted)repeatReady(now);return accepted;
 }
 bool takeAsset(uint32_t now,AssetMeshWire::Frame& f){
  advance(now);return phase_==Preparing&&assetId()&&!due(now,at_)&&asset_.take(now,depth_,f);
 }
 bool receive(const F& f,uint32_t now,uint32_t rx,bool available){
  if(!ConfirmedWire::valid(f)||MeshWire::equal(f.sender,local_)||int32_t(now-rx)>1500)return false;
  advance(now);
  if(f.type==ConfirmedWire::Data){
   if(owner_&&busy())return false;
   if(!busy()){
    if(!available||hasTx(now)||matches(f)||seen(f,now))return false;
    uint32_t estimate=rx+uint32_t(f.remaining)*10;if(due(now,estimate))return false;
    reset(f.sender,f.id,now,estimate,false);count_=f.count;tail_=f.tail;depth_=f.hops+1;
   }
   if(!matches(f)||phase_!=Preparing||f.count!=count_||f.tail!=tail_)return false;
   const auto estimate=rx+uint32_t(f.remaining)*10;if(due(now,estimate)||due(now,at_))return false;
   uint16_t bit=uint16_t(1u<<f.index);
   if(got_&bit){if(memcmp(bytes_+f.index*C,f.data,C))return false;}
   else{memcpy(bytes_+f.index*C,f.data,C);got_|=bit;}
   if(int32_t(estimate-at_)<0)at_=estimate;
   if(f.hops+1<depth_)depth_=f.hops+1;
   if(f.hops<3){
    if(!(pending_&bit)&&!attempts_[f.index]){pending_|=bit;hop_[f.index]=f.hops+1;dataDue_[f.index]=now+delay(f);}
    else if((pending_&bit)&&f.hops+1<hop_[f.index])hop_[f.index]=f.hops+1;
   }
   if(!validPayload_&&complete()){validPayload_=parse(now);if(validPayload_){nextReady_=now;repeatReady(now);}}
   return true;
  }
  if(f.id!=id_)return false;
  if(f.type==ConfirmedWire::Ready||f.type==ConfirmedWire::Ack){
   if(!MeshWire::equal(f.data,leader_))return false;
   if(owner_){
    if((f.type==ConfirmedWire::Ready&&phase_!=Preparing)||(f.type==ConfirmedWire::Ack&&phase_!=Committed&&phase_!=Started)||due(now,at_+3000))return false;
    for(unsigned i=0;i<expected_;++i)if(MeshWire::equal(peers_[i].mac,f.sender)){
     if(f.type==ConfirmedWire::Ready&&!peers_[i].ready){peers_[i].ready=true;++ready_;}
     if(f.type==ConfirmedWire::Ack&&peers_[i].ready&&!peers_[i].ack){peers_[i].ack=true;++ack_;}
     return true;
    }
    return false;
   }
   if(depth_&&depth_<f.hops&&controlAllowed(f,now)){F r=f;r.hops=depth_;enqueue(r,now);return true;}
   return false;
  }
  if(!matches(f)||owner_)return false;
  if(f.type==ConfirmedWire::Abort){
   if(phase_==Preparing)terminate(Aborted,now);
   if(phase_!=Aborted||now-terminalAt_>=5000)return false;
   if(f.hops<3){F r=f;++r.hops;enqueue(r,now);}return true;
  }
  if(f.type!=ConfirmedWire::Commit||(phase_!=Preparing&&phase_!=Committed)||!payloadReady()||!readySent_||Protocol::read32(f.data)!=digest())return false;
  const auto estimate=rx+uint32_t(f.remaining)*10;
  if(due(now,estimate)||due(now,at_))return false;
  if(int32_t(estimate-at_)<0)at_=estimate;
  if(phase_==Preparing){phase_=Committed;pending_=0;nextAck_=now;repeatAck(now);}
  if(f.hops<3){F r=f;++r.hops;enqueue(r,now);}return true;
 }
 bool take(uint32_t now,F& f){
  advance(now);
  int selected=-1;for(unsigned i=0;i<120;++i){auto& s=ctrl_[i];if(s.used&&s.sent<2&&controlAllowed(s.f,now)&&due(now,s.dueAt)){
   if(selected<0||s.sent<ctrl_[selected].sent||(s.sent==ctrl_[selected].sent&&int32_t(s.dueAt-ctrl_[selected].dueAt)<0))selected=i;
  }}
  if(selected>=0){auto& s=ctrl_[selected];f=s.f;if(f.type==ConfirmedWire::Commit)f.remaining=uint16_t((at_-now+9)/10);
   if(f.type==ConfirmedWire::Ready&&MeshWire::equal(f.sender,local_))readySent_=true;
   ++s.sent;s.dueAt=now+1100;return true;
  }
  if(phase_!=Preparing||due(now,at_))return false;
  unsigned i=N;for(unsigned j=0;j<count_;++j)if((pending_&(1u<<j))&&due(now,dataDue_[j])&&(i==N||attempts_[j]<attempts_[i]||(attempts_[j]==attempts_[i]&&int32_t(dataDue_[j]-dataDue_[i])<0)))i=j;
  if(i==N)return false;
  f={};f.id=id_;memcpy(f.sender,leader_,6);f.index=i;f.count=count_;f.tail=tail_;f.hops=hop_[i];f.remaining=uint16_t((at_-now+9)/10);memcpy(f.data,bytes_+i*C,C);
  if(++attempts_[i]>=(kind()==ConfirmedWire::AssetRef?3:count_<=8?5:3))pending_&=uint16_t(~(1u<<i));else dataDue_[i]=now+1000;return true;
 }
 bool launch(uint32_t now,bool idle,uint8_t op,RemoteWire::Command& out){
  advance(now);
  if(phase_!=Committed||!idle||!due(now,at_)||!payloadReady()||presentation_.op!=op)return false;
  out=presentation_;terminate(Started,now);return true;
 }
};
}

// PN: optional display-name metadata. Never interpreted as presence, a command,
// or a network address. Older decoders ignore it. 12-byte chunks, up to 64 UTF-8
// bytes; hash binds the complete name, and a zero-length name restores the ID.
namespace AliasWire {
constexpr unsigned size=28,chunk=12,maxName=RemoteWire::ProfileWire::maxName,maxParts=(maxName+chunk-1)/chunk;
constexpr uint32_t cacheMs=300000,assemblyMs=90000,relayMs=60000;
struct Frame {uint8_t mac[6]{},index=0,hops=0,length=0,data[chunk]{};uint32_t hash=0;};
constexpr unsigned parts(unsigned n){return n?(n+chunk-1)/chunk:1;}
inline uint32_t hash(const uint8_t* b,unsigned n){uint32_t h=2166136261u;for(unsigned i=0;i<n;++i)h=(h^b[i])*16777619u;return h?h:1;}
inline bool valid(const Frame& f){
 if(MeshWire::zero(f.mac)||!f.hash||f.length>maxName||f.index>=parts(f.length)||f.hops>3)return false;
 const unsigned offset=unsigned(f.index)*chunk,n=f.length>offset?f.length-offset:0;
 for(unsigned i=n;i<chunk;++i)if(f.data[i])return false;
 return true;
}
inline Frame make(const uint8_t* mac,const char* name,unsigned length,unsigned index){
 Frame f{};if(length>maxName||index>=parts(length)||!mac||!name)return f;
 memcpy(f.mac,mac,6);f.length=length;f.index=index;f.hash=hash(reinterpret_cast<const uint8_t*>(name),length);
 unsigned off=index*chunk,n=length>off?length-off:0;if(n>chunk)n=chunk;
 if(n)memcpy(f.data,name+off,n);return f;
}
inline bool encode(const Frame& f,uint8_t* b,size_t n){
 if(!b||n!=size||!valid(f))return false;
 Protocol::write16(b,Protocol::company);memcpy(b+2,f.mac,6);b[8]='P';b[9]='N';Protocol::write32(b+10,f.hash);
 b[14]=uint8_t(f.index|(f.hops<<4));b[15]=f.length;memcpy(b+16,f.data,chunk);return true;
}
inline bool decode(const uint8_t* b,size_t n,Frame& f){
 if(!b||n!=size||Protocol::read16(b)!=Protocol::company||b[8]!='P'||b[9]!='N'||(b[14]&0xc0))return false;
 Frame v{};memcpy(v.mac,b+2,6);v.hash=Protocol::read32(b+10);v.index=b[14]&15;v.hops=b[14]>>4;v.length=b[15];memcpy(v.data,b+16,chunk);
 if(!valid(v))return false;f=v;return true;
}
struct Cache {
 char name[maxName+1]{};
 uint8_t staging[maxParts*chunk]{},mask=0,length=0,relayMask=0;
 uint32_t revision=0,published=0,previous=0,updated=0,stageAt=0,relayAt=0,previousAt=0;
 bool ready=false;
 // Reject delayed relayed fragments of the previous name. Direct rename-back
 // remains possible because direct source data takes precedence.
 bool ingest(const Frame& f,uint32_t now,bool& forward){
  forward=false;if(!valid(f))return false;
  if(f.hops&&f.hash==previous&&now-previousAt<30000u)return false;
  if(revision!=f.hash||length!=f.length||now-stageAt>=assemblyMs){
   revision=f.hash;length=f.length;mask=relayMask=0;stageAt=relayAt=now;memset(staging,0,sizeof(staging));
  }
  if(now-relayAt>=relayMs){relayMask=0;relayAt=now;}
  const uint8_t bit=uint8_t(1u<<f.index);
  auto* dest=staging+f.index*chunk;
  if((mask&bit)&&memcmp(dest,f.data,chunk))return false;
  memcpy(dest,f.data,chunk);mask|=bit;
  if(!(relayMask&bit)){relayMask|=bit;forward=f.hops<3;}
  if(ready&&published==f.hash)updated=now;
  if(mask!=uint8_t((1u<<parts(length))-1))return false;
  if(hash(staging,length)!=revision||!RemoteWire::ProfileWire::nameValid(staging,length)){mask=0;forward=false;return false;}
  const bool changed=!ready||published!=revision;
  if(changed){previous=published;previousAt=now;}
  memcpy(name,staging,length);name[length]=0;published=revision;ready=true;updated=now;return changed;
 }
 const char* get(uint32_t now)const{return ready&&now-updated<cacheMs&&name[0]?name:nullptr;}
};
}
