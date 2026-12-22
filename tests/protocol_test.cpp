// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see pixel/README.md and LICENSE.
// Golden wire regression: independent copy of the deployed v0.6.4.7 structs.
#include "../pixel/protocol.h"
#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>
#include <vector>
#include <array>
#include <algorithm>

struct __attribute__((packed)) LegacyPacket {
 uint8_t magic[4],version,type;
 uint16_t dialog;
 uint8_t target[6];
 uint32_t id;
};
struct __attribute__((packed)) LegacyFrame {
 uint8_t company[2],mac[6];
 LegacyPacket packet;
 uint16_t seq;
};
static_assert(sizeof(LegacyPacket)==18);
static_assert(sizeof(LegacyFrame)==28);
static_assert(std::is_trivially_copyable<Protocol::Frame>::value,"FreeRTOS queue copies bytes");
static bool legacyValid(uint8_t type,uint16_t id){
 return (type==0&&id==0)||(type==1&&id>=81&&id<131)||
        ((type==2||type==3)&&id>=131&&id<281);
}
int main(){
 {
  namespace W=RemoteWire::AssetWire;
  W::Record a{};a.used=true;memcpy(a.label,"Joy",4);a.labelLength=3;
  for(unsigned i=0;i<W::bitmapSize;++i)a.bitmap[i]=uint8_t(i);W::digest(a.bitmap,a.id);
  uint8_t buf[W::recordSize]{},page[W::pageSize]{};const size_t n=W::encode(a,buf,sizeof(buf));assert(n==237);
  W::Record b{};assert(W::decode(buf,n,b)&&!memcmp(a.bitmap,b.bitmap,W::bitmapSize));
  buf[n-1]^=1;assert(!W::decode(buf,n,b));buf[n-1]^=1;
  assert(W::page(a,7,0,page,sizeof(page))==16&&page[0]==1&&page[1]==7&&page[2]==0&&page[3]==1&&page[12]==3&&!memcmp(page+4,a.id,8));
  for(unsigned i=0;i<4;++i)assert(W::page(a,7,i+1,page,sizeof(page))==68&&!memcmp(page+12,a.bitmap+56*i,56));
  W::Record empty{};assert(W::page(empty,0,0,page,sizeof(page))==13&&page[3]==0);assert(!W::page(empty,0,1,page,sizeof(page)));
  W::Upload st;uint32_t now=0xfffffff0;assert(st.begin(7,a.id,(uint8_t*)a.label,a.labelLength,now));
  assert(!st.complete(7,a.id,now+1));assert(st.part(7,3,a.bitmap+168,now+10));
  assert(st.part(7,3,a.bitmap+168,now+20));assert(!st.part(7,3,a.bitmap,now+30));
  assert(!st.part(6,0,a.bitmap,now+30));assert(st.part(7,0,a.bitmap,now+40));assert(st.part(7,2,a.bitmap+112,now+50));
  assert(!st.complete(7,a.id,now+60));assert(st.part(7,1,a.bitmap+56,now+70));assert(st.complete(7,a.id,now+80));
  st.expire(now+70000);assert(!st.complete(7,a.id,now+70000));
  RemoteWire::Command c{};c.id=1;c.op=RemoteWire::AssetChunk;c.ttl=30;c.length=58;c.payload[0]=7;c.payload[1]=3;assert(RemoteWire::valid(c));c.payload[1]=4;assert(!RemoteWire::valid(c));c.payload[1]=3;c.length=57;assert(!RemoteWire::valid(c));
  std::cout<<"PASS: asset format, hash, page read, complete-or-reject upload, duplicate/conflict, TTL rollover; golden hash ";
  for(auto n:a.id)std::cout<<std::hex<<unsigned(n)<<" ";std::cout<<std::dec<<"\n";
 }

 {
  namespace W=RemoteWire::ProfileWire;
  W::Settings v{};v.language=3;v.mood=8;v.autoTraits=0;
  uint8_t values[6]={100,0,51,25,90,100};memcpy(v.traits,values,6);
  const char* name="Жігер";v.nameLength=strlen(name);memcpy(v.name,name,v.nameLength+1);
  uint8_t b[W::maxSize]{};auto n=W::encode(v,b,sizeof(b));
  assert(n==21&&b[0]==1&&b[1]==3&&b[2]==8&&b[3]==0&&b[10]==10);
  W::Settings decoded{};assert(W::decode(b,n,decoded)&&!strcmp(decoded.name,name)&&decoded.language==3&&!memcmp(decoded.traits,values,6));
  RemoteWire::Command c{};c.op=RemoteWire::SetProfile;c.id=1;c.ttl=30;c.length=n;memcpy(c.payload,b,n);
  uint8_t frame[RemoteWire::maxSize]{};RemoteWire::Command result{};
  assert(RemoteWire::encode(c,frame,9+n)&&RemoteWire::decode(frame,9+n,result)&&RemoteWire::equal(c,result));
  RemoteWire::Queue queue;assert(queue.offer(c,0).status==RemoteWire::Queued);assert(queue.finish(RemoteWire::Applied).status==RemoteWire::Applied);assert(queue.offer(c,1).status==RemoteWire::Applied);
  for(unsigned i=0;i<n;++i)assert(!W::decode(b,i,decoded));
  for(unsigned i:{0u,1u,2u,3u,4u,10u}){uint8_t old=b[i];b[i]=254;assert(!W::decode(b,n,decoded));b[i]=old;}
  b[2]=5;assert(!W::decode(b,n,decoded));b[2]=8;
  b[11]=0xC0;assert(!W::decode(b,n,decoded));
  v.nameLength=0;v.name[0]=0;v.mood=255;v.autoTraits=1;assert(W::encode(v,b,sizeof(b))==11&&W::decode(b,11,decoded));
  v.nameLength=64;for(unsigned i=0;i<64;i+=2){v.name[i]=char(0xD0);v.name[i+1]=char(0x90);}v.name[64]=0;
  assert(W::encode(v,b,sizeof(b))==75&&W::decode(b,75,decoded));
  memset(v.name,'A',33);v.nameLength=33;v.name[33]=0;assert(!W::valid(v));
  v.nameLength=3;memcpy(v.name,"a\nb",4);assert(!W::valid(v));
  c.op=RemoteWire::ResetProfile;c.length=0;assert(RemoteWire::valid(c));c.length=1;assert(!RemoteWire::valid(c));
  std::cout<<"PASS: profile UTF-8, bounded names / traits / language / mood, legacy independent GATT, queue idempotency\n";
 }

 using namespace Protocol;
 const uint16_t endian=1;
 assert(*reinterpret_cast<const uint8_t*>(&endian)==1); // deployed ESP32 is little endian
 assert(version==4&&packetSize==18&&bleSize==28);
 unsigned cases=0;
 for(unsigned t=0;t<256;++t){
  for(unsigned d=0;d<=65535;++d){
   Packet p{};p.type=t;p.dialog=d;
   assert(valid(p)==legacyValid(t,d));
  }
 }
 for(unsigned t=0;t<4;++t)for(unsigned d=0;d<=280;++d){
  if(!legacyValid(t,d))continue;
  for(uint32_t transaction : {0u,1u,0x12345678u,0xFFFFFFFFu}){
   Frame f{};f.packet.type=t;f.packet.dialog=d;f.packet.id=transaction;
   f.seq=uint16_t(transaction);
   const uint8_t mac[]={0x24,0x5A,0x00,0x12,0x34,0x56};
   const uint8_t target[]={0x10,0xAB,0xCD,0xEF,0x01,0x02};
   std::memcpy(f.mac,mac,6);if(t)std::memcpy(f.packet.target,target,6);
   LegacyFrame old={{255,255},{},{ {'P','X','L','D'},4,uint8_t(t),uint16_t(d),{},transaction },f.seq};
   std::memcpy(old.mac,mac,6);std::memcpy(old.packet.target,f.packet.target,6);
   uint8_t bytes[bleSize]{},packet[packetSize]{};
   assert(encodeBLE(f,bytes,sizeof(bytes)));
   assert(encodePacket(f.packet,packet,sizeof(packet)));
   // New sender -> old receiver: byte-for-byte identical.
   assert(std::memcmp(bytes,&old,sizeof(old))==0);
   assert(std::memcmp(packet,&old.packet,sizeof(old.packet))==0);
   // Old sender -> new receiver.
   Frame decoded{};
   assert(decodeBLE(reinterpret_cast<const uint8_t*>(&old),sizeof(old),decoded));
   assert(decoded.seq==f.seq&&decoded.packet.type==t&&decoded.packet.dialog==d&&decoded.packet.id==transaction);
   assert(std::memcmp(decoded.mac,mac,6)==0&&std::memcmp(decoded.packet.target,f.packet.target,6)==0);
   Packet direct{};assert(decodePacket(reinterpret_cast<const uint8_t*>(&old.packet),sizeof(old.packet),direct));
   assert(direct.type==t&&direct.dialog==d&&direct.id==transaction);
   assert(std::memcmp(direct.target,f.packet.target,6)==0);
   ++cases;
  }
 }
 for(uint16_t q=81;q<=130;++q){
  assert(answerFor(q)==131+(q-81)*3);
  for(int i=0;i<3;++i)assert(questionFor(answerFor(q)+i)==q);
 }
 assert(answerFor(80)==0&&answerFor(131)==0&&questionFor(130)==0&&questionFor(281)==0);
 // A literal capture-style golden fixture, independent of struct packing.
 const uint8_t golden[]={255,255,0x24,0x5A,0,0x12,0x34,0x56,'P','X','L','D',4,1,81,0,
                         0x10,0xAB,0xCD,0xEF,1,2,0x78,0x56,0x34,0x12,0x78,0x56};
 Frame f{};
 assert(decodeBLE(golden,sizeof(golden),f));
 uint8_t out[bleSize];assert(encodeBLE(f,out,sizeof(out)));assert(std::memcmp(out,golden,sizeof(golden))==0);
 for(size_t len=0;len<bleSize;++len)assert(!decodeBLE(golden,len,f));
 assert(!decodeBLE(golden,bleSize+1,f)&&!decodeBLE(nullptr,bleSize,f));
 assert(!encodeBLE(f,nullptr,bleSize)&&!encodeBLE(f,out,bleSize-1));
 for(auto offset:{0,1,8,9,10,11,12,13,14,15}){
  std::memcpy(out,golden,sizeof(out));out[offset]=0xFE;assert(!decodeBLE(out,sizeof(out),f));
 }
 Packet p{};p.type=Question;p.dialog=80;assert(!encodePacket(p,out,packetSize));
 assert(!decodePacket(golden+8,packetSize-1,p));
 // Optional extension frames are independently validated and never decoded as v4.
 GroupWire::Frame group{};
 const uint8_t leader[]={1,2,3,4,5,6};
 std::memcpy(group.sender,leader,6);std::memcpy(group.leader,leader,6);
 group.type=GroupWire::Invite;group.question=81;group.session=0x12345678;
 uint8_t groupBytes[GroupWire::size]{};
 assert(GroupWire::encode(group,groupBytes,sizeof(groupBytes)));
 const uint8_t goldenGroup[]={255,255,1,2,3,4,5,6,'P','X','L','G',1,1,81,0,1,2,3,4,5,6,0x78,0x56,0x34,0x12,0,0};
 assert(std::memcmp(groupBytes,goldenGroup,sizeof(goldenGroup))==0);
 GroupWire::Frame gd{};assert(GroupWire::decode(goldenGroup,sizeof(goldenGroup),gd));
 Protocol::Frame oldDecoder{};assert(!Protocol::decodeBLE(goldenGroup,sizeof(goldenGroup),oldDecoder));
 assert(!GroupWire::decode(golden,sizeof(golden),gd)); // legacy fixture is not a group frame
 for(size_t n=0;n<GroupWire::size;++n)assert(!GroupWire::decode(goldenGroup,n,gd));
 group.type=GroupWire::Start;group.participants=3;group.remaining=4500;
 assert(GroupWire::encode(group,groupBytes,sizeof(groupBytes))&&GroupWire::decode(groupBytes,sizeof(groupBytes),gd));
 assert(gd.participants==3&&gd.remaining==4500);
 group.remaining=5001;assert(!GroupWire::encode(group,groupBytes,sizeof(groupBytes)));
 group.remaining=0;assert(!GroupWire::encode(group,groupBytes,sizeof(groupBytes)));
 group.remaining=300;group.participants=1;assert(!GroupWire::encode(group,groupBytes,sizeof(groupBytes)));
 group.participants=3;group.question=82;assert(!GroupWire::encode(group,groupBytes,sizeof(groupBytes)));
 // New addressed extension stays isolated from both deployed formats.
 GroupSeqWire::Frame seq{};std::memcpy(seq.sender,leader,6);
 const uint8_t target[]={6,5,4,3,2,1};std::memcpy(seq.target,target,6);
 seq.type=GroupSeqWire::Arm;seq.question=81;seq.session=0x12345678;seq.participants=3;seq.remaining=1234;
 uint8_t seqBytes[GroupSeqWire::size]{};
 const uint8_t goldenSeq[]={255,255,1,2,3,4,5,6,'P','X','G','S',1,4,81,3,6,5,4,3,2,1,0x78,0x56,0x34,0x12,0xD2,0x04};
 assert(GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
 assert(std::memcmp(seqBytes,goldenSeq,sizeof(goldenSeq))==0);
 GroupSeqWire::Frame sd{};assert(GroupSeqWire::decode(goldenSeq,sizeof(goldenSeq),sd));
 assert(sd.remaining==1234&&sd.participants==3&&sd.session==seq.session);
 assert(!Protocol::decodeBLE(goldenSeq,sizeof(goldenSeq),oldDecoder));
 assert(!GroupWire::decode(goldenSeq,sizeof(goldenSeq),gd));
 assert(!GroupSeqWire::decode(golden,sizeof(golden),sd));
 assert(!GroupSeqWire::decode(goldenGroup,sizeof(goldenGroup),sd));
 for(size_t n=0;n<GroupSeqWire::size;++n)assert(!GroupSeqWire::decode(goldenSeq,n,sd));
 for(unsigned t=1;t<=5;++t){
  seq.type=t;seq.participants=t==4?49:0;seq.remaining=t==4?65535:0;
  assert(GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
  assert(GroupSeqWire::decode(seqBytes,sizeof(seqBytes),sd)&&sd.type==t);
 }
 seq.type=GroupSeqWire::Arm;seq.participants=1;seq.remaining=100;
 assert(!GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
 seq.participants=3;seq.remaining=0;assert(!GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
 seq.type=GroupSeqWire::Ready;seq.participants=3;assert(!GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
 seq.participants=0;std::memcpy(seq.target,seq.sender,6);assert(!GroupSeqWire::encode(seq,seqBytes,sizeof(seqBytes)));
 std::cout<<"PASS: addressed PXGS golden frame, all five types and strict v4/PXLG isolation\n";
 std::cout<<"PASS: group extension golden frame, invalid frames, strict legacy isolation\n";
 // Mesh v1 is a distinct 28-byte codec; original logical address and ID survive relays.
 MeshWire::Frame mf{};std::memcpy(mf.origin,leader,6);std::memcpy(mf.target,target,6);mf.type=MeshWire::Question;mf.sequence=22;mf.value=81;mf.id=0x12345678;
 const uint8_t meshGolden[]={255,255,1,2,3,4,5,6,'P','X','M',0x10,1,22,81,0,6,5,4,3,2,1,0x78,0x56,0x34,0x12,0,0};
 uint8_t mb[28]{};assert(MeshWire::encode(mf,mb,28)&&!std::memcmp(mb,meshGolden,28));
 MeshWire::Frame md{};assert(MeshWire::decode(mb,28,md));
 assert(!Protocol::decodeBLE(mb,28,oldDecoder)&&!GroupWire::decode(mb,28,gd)&&!GroupSeqWire::decode(mb,28,sd));
 assert(!MeshWire::decode(golden,sizeof(golden),md)&&!MeshWire::decode(goldenSeq,sizeof(goldenSeq),md));
 mf.hops=4;assert(!MeshWire::encode(mf,mb,28));mf.hops=0;
 mf.type=MeshWire::Question;mf.value=2;assert(!MeshWire::encode(mf,mb,28));mf.value=81;
 for(size_t n=0;n<28;++n)assert(!MeshWire::decode(meshGolden,n,md));
 mf.type=MeshWire::Arm;mf.value=uint16_t(81)|(4<<8);mf.remaining=1000;
 assert(MeshWire::encode(mf,mb,28)&&MeshWire::decode(mb,28,md));assert(MeshWire::toGroup(md,sd)&&sd.remaining==1000&&sd.participants==4);
 {
  // A relay accounts for local wait before transmitting a group countdown.
  Mesh::Router r;uint8_t intermediate[6]={9};r.begin(intermediate);
  assert(r.receive(mf,100,100));assert(!r.receive(mf,101,101));
  MeshWire::Frame out{};assert(r.take(1100,out));assert(out.hops==1&&out.remaining==900&&MeshWire::same(mf,out));
  assert(!r.take(1200,out));
  assert(!r.receive(out,1201,1201)); // loop does not enqueue another relay
 }
 // Run a diamond: 1 sees 2 and 3, not 4; both can reach 4.
 // Repeat with one intermediary entirely removed. No direct 1->4 edge.
 auto simulateMesh=[](bool removeSecond,bool loss,bool wrap){
  uint8_t mac[4][6]={{1},{2},{3},{4}};
  Mesh::Router r[4];for(int i=0;i<4;++i)r[i].begin(mac[i]);
  bool seen[4][4]{};uint8_t seq[4]{};uint32_t next[4]{};
  bool question=false,answer=false,ack=false;unsigned hops=0,relays=0,frames=0,delivery[4]{};
  uint32_t answerAt=0,ackAt=0;
  const uint32_t zero=wrap?UINT32_MAX-7000:0;
  auto connected=[&](int a,int b){return a!=b&&!(removeSecond&&(a==1||b==1))&&!((a==0&&b==3)||(a==3&&b==0));};
  auto submit=[&](int a,int b,uint8_t t,uint16_t value,uint32_t id,uint32_t now){
   MeshWire::Frame f{};std::memcpy(f.origin,mac[a],6);if(b>=0)std::memcpy(f.target,mac[b],6);
   f.type=t;f.value=value;f.id=id;f.sequence=++seq[a];assert(r[a].submit(f,now));
  };
  struct Air{MeshWire::Frame f;unsigned dst;uint32_t arrival;};std::vector<Air> air;
  for(uint32_t ms=0;ms<70000;ms+=50){
   uint32_t now=zero+ms;
   for(int i=0;i<4;++i)if(!(removeSecond&&i==1)&&ms%15000==unsigned(i*800))submit(i,-1,0,0,100+i,now);
   if(ms>=12000&&ms%3000==0&&!answer)submit(0,3,MeshWire::Question,81,123,now);
   if(question&&!ack&&ms>=answerAt&&((ms-answerAt)%3000==0))submit(3,0,MeshWire::Answer,131,123,now);
   if(answer&&ms>=ackAt&&((ms-ackAt)%3000==0))submit(0,3,MeshWire::Ack,131,123,now);
   for(auto it=air.begin();it!=air.end();){
    if(ms<it->arrival){++it;continue;}
    const auto f=it->f;unsigned d=it->dst;
    if(r[d].receive(f,now,now)){
     int src=f.origin[0]-1;seen[d][src]=true;
     if(MeshWire::equal(f.target,mac[d])){
      ++delivery[d];hops=std::max(hops,unsigned(f.hops));
      if(f.type==MeshWire::Question&&!question){question=true;answerAt=ms+1000;assert(d==3);}
      if(f.type==MeshWire::Answer&&!answer){answer=true;ackAt=ms+100;assert(d==0);}
      if(f.type==MeshWire::Ack){ack=true;assert(d==3);}
     }
    }
    it=air.erase(it);
   }
   for(int i=0;i<4;++i)if(ms>=next[i]){
    MeshWire::Frame f{};if(!r[i].take(now,f))continue;
    next[i]=ms+1400;if(f.hops)++relays;assert(f.hops<=MeshWire::maxRelays);
    uint8_t bytes[28];assert(MeshWire::encode(f,bytes,28));MeshWire::Frame parsed{};assert(MeshWire::decode(bytes,28,parsed));
    for(int j=0;j<4;++j)if(connected(i,j)){
     ++frames;if(loss&&frames%5==0)continue;
     air.push_back({parsed,unsigned(j),ms+100});air.push_back({parsed,unsigned(j),ms+350}); // advertiser duplicates
    }
   }
   if(ack&&ms>35000)break;
  }
  assert(seen[0][3]&&seen[3][0]&&question&&answer&&ack&&hops>=1&&relays>0);
  assert(delivery[1]==0&&delivery[2]==0);
  std::cout<<"PASS: mesh diamond "<<(removeSecond?"one route removed": "two routes")<<(loss?", loss":"")<<(wrap?", rollover":"")<<", remote discovery + question/answer/ACK, "<<hops<<" relays max\n";
 };
 simulateMesh(false,false,false);simulateMesh(true,false,false);simulateMesh(false,true,true);
 // Four radio links possible, fifth is deliberately beyond the TTL.
 {
  uint8_t mac[6][6]={{1},{2},{3},{4},{5},{6}};Mesh::Router routers[6];for(int i=0;i<6;++i)routers[i].begin(mac[i]);
  MeshWire::Frame f{};std::memcpy(f.origin,mac[0],6);std::memcpy(f.target,mac[5],6);f.type=MeshWire::Question;f.value=81;f.id=42;f.sequence=1;
  assert(routers[0].submit(f,0));
  for(unsigned i=0;i<4;++i){MeshWire::Frame x{};assert(routers[i].take(1000*i,x));assert(x.hops==i);assert(routers[i+1].receive(x,1000*i+10,1000*i+10));}
  MeshWire::Frame blocked{};assert(!routers[4].take(5000,blocked));
 }
 std::cout<<"PASS: PXM wire, relay TTL, loop/dedup, group countdown compensation\n";
 // Local GATT commands must not affect any radio codec and must be idempotent.
 {
  using C=RemoteWire::Command;using namespace RemoteWire;
  C c{};c.id=1;c.op=RemoteWire::Action;c.ttl=30;c.length=1;c.payload[0]=2;
  const uint8_t goldenRemote[]={1,2,1,0,0,0,30,0,1,2};
  uint8_t out[maxSize]{};assert(encode(c,out,sizeof(goldenRemote)));
  assert(!std::memcmp(out,goldenRemote,sizeof(goldenRemote)));
  C d{};assert(decode(goldenRemote,sizeof(goldenRemote),d)&&equal(c,d));
  for(size_t n=0;n<sizeof(goldenRemote);++n)assert(!decode(goldenRemote,n,d));
  for(unsigned i=0;i<sizeof(goldenRemote);++i){auto prev=out[i];out[i]=0xFF;bool ok=decode(out,sizeof(goldenRemote),d);if(i==0||i==1||i==6||i==7||i==8||i==9)assert(!ok);out[i]=prev;}
  C bad=c;bad.id=0;assert(!valid(bad));bad=c;bad.ttl=61;assert(!valid(bad));bad=c;bad.payload[0]=13;assert(!valid(bad));
  C text{};text.id=2;text.op=Text;text.ttl=20;
  const char* kk="Сәлем, PIXEL!";text.length=uint8_t(std::strlen(kk));std::memcpy(text.payload,kk,text.length);
  assert(valid(text)&&encode(text,out,headerSize+text.length)&&decode(out,headerSize+text.length,d)&&equal(text,d));
  const uint8_t malformed[][4]={{0xC0,0x80,0,0},{0xED,0xA0,0x80,0},{0xF4,0x90,0x80,0x80},{0xE2,0x82,0,0},{'A',0,'B',0}};
  for(const auto& bytes:malformed)assert(!textValid(bytes,sizeof(bytes)));
  C color{};color.id=3;color.op=RGB;color.ttl=20;color.duration=5;color.length=3;color.payload[0]=32;assert(valid(color));color.payload[0]=33;assert(!valid(color));
  C mood{};mood.id=4;mood.op=RemoteWire::Mood;mood.ttl=20;mood.duration=20;mood.length=1;mood.payload[0]=11;assert(valid(mood));mood.payload[0]=12;assert(!valid(mood));
  Queue q;uint32_t start=UINT32_MAX-5000;
  assert(q.offer(c,start).status==Queued&&q.pending());
  assert(q.offer(c,start+5).status==Queued);
  C conflict=c;conflict.payload[0]=3;assert(q.offer(conflict,start).status==Conflict);
  assert(q.front()->id==1&&!q.expired(start+29999));
  assert(q.finish(Applied).status==Applied&&!q.pending());
  assert(q.offer(c,start+30000).status==Applied&&!q.pending());
  assert(q.offer(text,start).status==Queued&&q.expired(start+20000));
  assert(q.finish(Expired).status==Expired&&q.offer(text,start+25000).status==Expired);
  for(unsigned id=3;id<=8;++id){C x=c;x.id=id;assert(q.offer(x,start).status==Queued);}
  C x=c;x.id=9;assert(q.offer(x,start).status==Busy);
  // Ping is immediate, but queued entries never lose their replay records.
  for(unsigned id=9;id<=40;++id){C ping{};ping.id=id;ping.op=Ping;ping.ttl=10;assert(q.offer(ping,start).status==Applied);}
  x.id=3;assert(q.offer(x,start).status==Queued);
  for(unsigned id=3;id<=8;++id){assert(q.front()->id==id);q.finish(Applied);}
  assert(!q.pending()&&q.offer(c,start).status==Stale);
  q.reset();assert(q.offer(c,start).status==Queued);q.reset();assert(!q.pending());
  // A callback timestamp slightly after the captured loop tick isn't expired.
  assert(q.offer(c,start+1).status==Queued&&!q.expired(start));
  C fast=c;fast.id=2;fast.ttl=1;assert(q.offer(fast,start+1).status==Queued);
  Receipt expired{};assert(q.expireOne(start+1001,expired)&&expired.id==2&&expired.status==Expired);
  assert(q.front()->id==1&&!q.expireOne(start+1001,expired));
  uint8_t receipt[receiptSize]{};encodeReceipt({0x12345678,RemoteWire::Action,Applied,0},receipt,3,2,14);
  const uint8_t expected[]={1,2,2,0x78,0x56,0x34,0x12,0,3,2,14,0};
  assert(!std::memcmp(receipt,expected,receiptSize));
  assert(!Protocol::decodeBLE(goldenRemote,sizeof(goldenRemote),oldDecoder));
  std::cout<<"PASS: GATT command/receipt golden, UTF-8, validation, bounded FIFO, TTL rollover, dedup/ID conflict and stale replay protection\n";
 }
 const uint8_t testKey[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
 // SipHash-2-4 reference vectors, then independent frame golden fields.
 assert(CollectiveWire::sipHash(testKey,0,testKey)==0x726fdb47dd0e0e31ULL);
 assert(CollectiveWire::sipHash(testKey,15,testKey)==0xa129ca6149be45e5ULL);
 // A new, independently versioned event frame must never decode as legacy data.
 {
  using namespace CollectiveWire;
  CollectiveWire::Frame f{};for(unsigned i=0;i<6;++i)f.origin[i]=uint8_t(i+1);
  f.action=2;f.wave=1;f.hops=2;f.id=0x12345678;f.remaining=1234;
  const uint8_t expected[28]={0xff,0xff,1,2,3,4,5,6,'P','X','E','V',1,2,1,2,0x78,0x56,0x34,0x12,0xd2,4,0,0,0,0,0,0};
  uint8_t b[size]{};assert(encode(f,b,size,testKey)&&!memcmp(b,expected,22));
  CollectiveWire::Frame d{};assert(decode(b,size,d,testKey)&&d.id==f.id&&d.remaining==1234&&d.action==2&&d.hops==2);
  Protocol::Frame direct{};MeshWire::Frame mesh{};GroupWire::Frame group{};GroupSeqWire::Frame seq{};
  assert(!Protocol::decodeBLE(b,size,direct)&&!MeshWire::decode(b,size,mesh)&&!GroupWire::decode(b,size,group)&&!GroupSeqWire::decode(b,size,seq));
  for(unsigned i: {12u,13u,14u,15u,21u,22u,27u}){
   const auto old=b[i];b[i]=0xff;assert(!decode(b,size,d,testKey));b[i]=old;
  }
  uint8_t otherKey[16]{};assert(!decode(b,size,d,otherKey));
  // A validly signed but out-of-range action is still rejected by the codec.
  b[13]=13;const uint64_t tag=sipHash(b,22,testKey);for(unsigned j=0;j<6;++j)b[22+j]=uint8_t(tag>>(8*j));
  assert(!decode(b,size,d,testKey));
  RemoteWire::Command cmd{};cmd.id=1;cmd.ttl=30;cmd.op=RemoteWire::CollectiveAction;cmd.length=1;cmd.payload[0]=2;
  const uint8_t check[]={1,7,1,0,0,0,30,0,1,2};
  assert(RemoteWire::decode(check,sizeof(check),cmd)&&cmd.op==7&&cmd.payload[0]==2);
  cmd.payload[0]=11;assert(RemoteWire::valid(cmd));cmd.payload[0]=12;assert(RemoteWire::valid(cmd));cmd.payload[0]=13;assert(!RemoteWire::valid(cmd));cmd.payload[0]=0;assert(!RemoteWire::valid(cmd));cmd.payload[0]=2;cmd.duration=1;assert(!RemoteWire::valid(cmd));
 }
 // Model a chain or dense/diamond network with all boards using the same
 // single-radio TX dwell, periodic legacy radio slots, duplicates and losses.
 // Independent ticks begin near rollover in one scenario.
 auto simulateCollective=[&](unsigned n,bool diamond,bool loss,bool wrap,bool severe=false){
  constexpr unsigned max=25;
  Collective::Session s[max];uint8_t mac[max][6]{};uint32_t launched[max]{},nextTx[max]{},sent[max]{},waveAttempts[max][CollectiveWire::waves]{};
  for(unsigned i=0;i<n;++i){mac[i][0]=uint8_t(i+1);mac[i][5]=uint8_t(19*i);s[i].begin(mac[i]);}
  const uint32_t origin=wrap?UINT32_MAX-3000:0;
  assert(s[0].start(2,0xAABBCCDD,origin));assert(!s[0].start(3,42,origin));
  auto connected=[&](unsigned a,unsigned b){
   if(a==b)return false;
   if(n==25)return true; // dense production-sized network
   if(diamond)return (a==0&&(b==1||b==2))||(b==0&&(a==1||a==2))||(a==3&&(b==1||b==2))||(b==3&&(a==1||a==2));
   return a+1==b||b+1==a;
  };
  struct Air{CollectiveWire::Frame f;unsigned to,ms;};std::vector<Air> air;
  unsigned frames=0;
  for(unsigned ms=0;ms<50000;ms+=25){
   for(auto it=air.begin();it!=air.end();){
    if(ms<it->ms){++it;continue;}
    const auto now=origin+ms+it->to*79;
    s[it->to].receive(it->f,now,now);
    it=air.erase(it);
   }
   for(unsigned i=0;i<n;++i){
    const uint32_t now=origin+ms+i*79;
    if(ms>=nextTx[i]&&((ms+i*350)%4100>=1000)){
     CollectiveWire::Frame f{};
     if(s[i].take(now,f)){
      ++waveAttempts[i][f.wave];++sent[i];assert(f.id==0xAABBCCDD&&sent[i]<=CollectiveWire::waves*CollectiveWire::attemptsPerWave&&f.hops<=3);
      nextTx[i]=ms+CollectiveWire::holdMs+CollectiveWire::gapMs;
      uint8_t bytes[28];CollectiveWire::Frame decoded{};
      assert(CollectiveWire::encode(f,bytes,28,testKey)&&CollectiveWire::decode(bytes,28,decoded,testKey));
      for(unsigned j=0;j<n;++j)if(connected(i,j)){
       ++frames;if((loss&&frames%5==0)||(severe&&waveAttempts[i][f.wave]<3))continue;
       air.push_back({decoded,j,ms+100});air.push_back({decoded,j,ms+650});
      }
     }
    }
    CollectiveWire::Frame f{};
    if(s[i].launch(now,true,f)){assert(!launched[i]&&f.action==2&&f.id==0xAABBCCDD);launched[i]=ms;}
   }
  }
  unsigned expected=(n==6&&!diamond)?5:n,min=UINT32_MAX,maxTime=0;
  for(unsigned i=0;i<n;++i){
   if(i>=expected){assert(!launched[i]);continue;}
   assert(launched[i]);min=std::min(min,launched[i]);maxTime=std::max(maxTime,launched[i]);
  }
  assert(maxTime-min<=2000);
  std::cout<<"PASS: collective "<<n<<" nodes, "<<expected<<" launched once, spread "<<maxTime-min<<" ms"<<(diamond?" diamond":"")<<(loss?" loss":"")<<(wrap?" rollover":"")<<"\n";
 };
 simulateCollective(4,false,false,false);simulateCollective(4,true,true,true);
 simulateCollective(4,false,false,false,true);simulateCollective(6,false,false,false);simulateCollective(25,false,true,true);
 // Delayed actor, expiry, stale/duplicate rejection and actual hop compensation.
 {
  Collective::Session a,b;uint8_t mac[6]={1},other[6]={2};
  a.begin(mac);b.begin(other);uint32_t now=UINT32_MAX-2000;
  assert(a.start(2,1,now));
  CollectiveWire::Frame f{};assert(a.take(now+500,f)&&f.remaining==1950);
  assert(b.receive(f,now+650,now+600));
  assert(!b.start(3,2,now+650));assert(b.startAt()==now+20100);
  CollectiveWire::Frame relay{};assert(b.take(now+2000,relay)&&relay.hops==1&&relay.remaining==1810);
  assert(b.receive(f,now+2100,now+2100)&&!b.take(now+2500,relay));
  assert(!b.launch(now+20500,false,relay));assert(b.launch(now+21000,true,relay));
  assert(!b.receive(f,now+24001,now+24001)&&!b.launch(now+25000,true,relay));
  assert(a.expire(now+21500)&&!a.launch(now+21501,true,relay));
 }
 // Concurrent initiators converge on lower origin; loser cannot resurrect.
 {
  Collective::Session a,b,c;uint8_t ma[6]={1},mb[6]={2},mc[6]={3};
  a.begin(ma);b.begin(mb);c.begin(mc);
  assert(a.start(2,12,10000)&&b.start(5,99,10000));
  CollectiveWire::Frame fa{},fb{},out{};
  assert(a.take(10000,fa)&&b.take(10000,fb));
  assert(c.receive(fb,10100,10100)&&c.event().action==5);
  assert(!a.receive(fb,10100,10100));
  assert(b.receive(fa,10100,10100)&&c.receive(fa,10100,10100));
  assert(b.event().action==2&&c.event().action==2);
  assert(!c.receive(fb,10200,10200)); // not switched back to rejected event
  assert(a.launch(30000,true,out)&&out.action==2);
  assert(b.launch(30100,true,out)&&out.action==2);
  assert(c.launch(30100,true,out)&&out.action==2);
 }
 // Drop every first origin transmission; repeat of same wave still reaches a listener.
 {
  Collective::Session a,b;uint8_t ma[6]={1},mb[6]={2};a.begin(ma);b.begin(mb);
  assert(a.start(7,555,0));
  CollectiveWire::Frame f{},r{};
  assert(a.take(0,f)&&f.wave==0); // lost
  assert(a.take(CollectiveWire::repeatMs,f)&&f.wave==0&&f.remaining==(CollectiveWire::leadMs-CollectiveWire::repeatMs)/10);
  assert(b.receive(f,CollectiveWire::repeatMs+100,CollectiveWire::repeatMs+100));
  assert(a.launch(20000,true,r)&&r.action==7);
  assert(b.launch(20100,true,r)&&r.action==7);
  assert(!b.receive(f,20101,20101));
 }
 // A node which misses the new bounded deadline never starts late.
 {
  Collective::Session a;uint8_t ma[6]={1};a.begin(ma);CollectiveWire::Frame f{};
  assert(a.start(2,123,0));
  assert(!a.launch(20000,false,f));
  assert(!a.launch(21500,true,f)&&!a.busy());
 }
 // Group text: full length UTF-8 crosses fragment boundaries, is authenticated,
 // relays to an indirect node, and is displayed once only when complete.
 {
  RemoteWire::Command cmd{};cmd.id=1;cmd.ttl=30;cmd.op=RemoteWire::CollectiveText;cmd.duration=20;
  const char* greeting="С Новым годом! Merry Christmas!";cmd.length=std::strlen(greeting);
  std::memcpy(cmd.payload,greeting,cmd.length);assert(RemoteWire::valid(cmd));
  // Pad to exact 48 bytes.
  while(cmd.length<RemoteWire::maxGroupText)cmd.payload[cmd.length++]='!';
  assert(RemoteWire::valid(cmd));auto tooLong=cmd;tooLong.payload[tooLong.length++]='!';assert(!RemoteWire::valid(tooLong));
  uint8_t gatt[RemoteWire::maxSize]{};RemoteWire::Command decoded{};
  assert(RemoteWire::encode(cmd,gatt,RemoteWire::headerSize+cmd.length)&&RemoteWire::decode(gatt,RemoteWire::headerSize+cmd.length,decoded)&&RemoteWire::equal(cmd,decoded));
  auto simulateText=[&](bool drop,bool wrap,bool missing){
   constexpr unsigned n=4;
   GroupText::Session nodes[n];uint8_t mac[n][6]{};uint32_t txAt[n]{};unsigned sent[n][GroupTextWire::maxFragments]{},launched[n]{};
   const uint32_t base=wrap?UINT32_MAX-13000:1000;
   for(unsigned i=0;i<n;++i){mac[i][5]=i+1;nodes[i].begin(mac[i]);}
   assert(nodes[0].start(cmd,1234,base));
   assert(nodes[0].startAt()==base+25000&&nodes[0].hasPending(base));

   struct Air {GroupTextWire::Frame f;unsigned dest,at;};
   std::vector<Air> air;
   for(unsigned t=0;t<48000;t+=50){
    uint32_t now=base+t;
    for(auto it=air.begin();it!=air.end();){
     if(it->at>t){++it;continue;}
     nodes[it->dest].receive(it->f,now,base+it->at);it=air.erase(it);
    }
    for(unsigned i=0;i<n;++i){
     if(t>=txAt[i]){
      GroupTextWire::Frame f{};
      if(nodes[i].take(now,f)){
       const unsigned attempt=++sent[i][f.index];assert(attempt<=GroupTextWire::attemptsFor(f.count)&&f.hops<=3);
       txAt[i]=t+GroupTextWire::holdMs+GroupTextWire::gapMs;
       uint8_t b[28];GroupTextWire::Frame d{};
       assert(GroupTextWire::encode(f,b,sizeof(b),testKey)&&GroupTextWire::decode(b,sizeof(b),d,testKey));
       Protocol::Frame old{};MeshWire::Frame mesh{};CollectiveWire::Frame action{};GroupSeqWire::Frame seq{};
       assert(!Protocol::decodeBLE(b,28,old)&&!MeshWire::decode(b,28,mesh)&&!CollectiveWire::decode(b,28,action,testKey)&&!GroupSeqWire::decode(b,28,seq));
       b[18]^=1;assert(!GroupTextWire::decode(b,sizeof(b),d,testKey));
       for(unsigned j=0;j<n;++j)if((i+1==j||j+1==i)&&!(missing&&j==3&&f.index==2)&&!(drop&&i==0&&j==1&&f.index%3==0&&attempt==1))air.push_back({f,j,t+50});
      }
     }
     RemoteWire::Command out{};
     if(nodes[i].launch(now,true,out)){
      assert(out.op==RemoteWire::Text&&out.duration==cmd.duration&&out.length==cmd.length&&!memcmp(out.payload,cmd.payload,cmd.length));
      assert(++launched[i]==1);
     }
     nodes[i].expire(now);
    }
   }
   for(unsigned i=0;i<n;++i){assert(launched[i]==(missing&&i==3?0u:1u));assert(!nodes[i].busy());}
  };
  simulateText(false,false,false);simulateText(true,true,false);simulateText(false,false,true);
  {GroupText::Session tx,rx;uint8_t a[6]={1},b[6]={2};tx.begin(a);rx.begin(b);
   auto shortText=cmd;shortText.length=3;memcpy(shortText.payload,"HEY",3);
   assert(tx.start(shortText,321,0)&&tx.startAt()==20000);
   GroupTextWire::Frame f{};assert(tx.take(0,f));assert(tx.take(1200,f));assert(tx.take(2400,f));
   assert(!tx.hasPending(2400)&&rx.receive(f,2450,2450));
   RemoteWire::Command out{};assert(rx.launch(20050,true,out)&&out.length==3&&!memcmp(out.payload,"HEY",3));
  }
  assert(GroupTextWire::plannedLeadMs(1)==20000&&GroupTextWire::plannedLeadMs(31)==20000&&GroupTextWire::plannedLeadMs(48)==25000);
  {GroupText::Session oldReceiver;uint8_t mac[6]={3};oldReceiver.begin(mac);
   GroupTextWire::Frame f{};f.origin[0]=1;f.id=500;f.remaining=45000/10;f.count=1;f.tail=2;f.data[1]='A';
   assert(GroupTextWire::valid(f)&&oldReceiver.receive(f,50,50)&&oldReceiver.startAt()==45050);
   RemoteWire::Command c{};assert(oldReceiver.launch(45050,true,c)&&c.payload[0]=='A');
  }
  GroupText::Session a,b;uint8_t ma[6]={1},mb[6]={2};a.begin(ma);b.begin(mb);
  assert(a.start(cmd,99,100)&&b.start(cmd,100,100));GroupTextWire::Frame fa{},fb{};
  assert(a.take(100,fa)&&b.take(100,fb));assert(!a.receive(fb,200,200));assert(b.receive(fa,200,200));
  assert(b.event().id==99);b.cancel(201);assert(!b.receive(fa,202,202));
  std::cout<<"PASS: group text 48-byte UTF-8, 4-node chain, selective loss, rollover, missing fragment cancellation, MAC, conflict, replay\n";
 }
 // Confirmed group: no source/participant launch before COMMIT; known missing
 // participant cancels the group; loss after COMMIT is reported separately.
 {
  auto model=[&](unsigned n,bool dense,uint8_t op,bool missing,bool loseCommit,bool selectiveLoss,bool wrap,bool loseInitialReady=false){
   constexpr unsigned max=25;
   Confirmed::Session g[max];uint8_t mac[max][6]{},members[max][6]{};unsigned count=0;
   uint32_t nextTx[max]{},launched[max]{};unsigned frames=0;
   for(unsigned i=0;i<n;++i){mac[i][0]=1;mac[i][5]=uint8_t(i+1);g[i].begin(mac[i]);if(i)memcpy(members[count++],mac[i],6);}
   RemoteWire::Command c{};c.id=17;c.op=op;c.ttl=30;
   if(op==RemoteWire::ConfirmedText){c.duration=20;const char* s="С Новым годом! Merry Christmas!";c.length=strlen(s);memcpy(c.payload,s,c.length);while(c.length<48)c.payload[c.length++]='!';}
   else {c.length=1;c.payload[0]=op==RemoteWire::ConfirmedMood?8:2;c.duration=op==RemoteWire::ConfirmedMood?10:0;}
   const uint32_t base=wrap?UINT32_MAX-9000:100;
   assert(g[0].start(c,0xaabb1234,base,members,count));
   assert(g[0].report(base).expected==count);
   struct Air{ConfirmedWire::Frame f;unsigned dest,at;};std::vector<Air> air;
   for(unsigned t=0;t<80000;t+=50){
    uint32_t now=base+t;
    for(auto it=air.begin();it!=air.end();){
     if(it->at>t){++it;continue;}
     auto dest=it->dest;g[dest].receive(it->f,now+dest*17,base+it->at+dest*17,!(missing&&dest==n-1));it=air.erase(it);
    }
    for(unsigned i=0;i<n;++i){
     uint32_t local=now+i*17;
     g[i].tick(local);
     if(t>=nextTx[i]){
      ConfirmedWire::Frame f{};
      if(g[i].take(local,f)){
       uint8_t b[28];ConfirmedWire::Frame d{};assert(ConfirmedWire::encode(f,b,sizeof(b),testKey)&&ConfirmedWire::decode(b,sizeof(b),d,testKey));
       CollectiveWire::Frame old{};GroupTextWire::Frame oldText{};MeshWire::Frame mesh{};Protocol::Frame direct{};
       assert(!CollectiveWire::decode(b,28,old,testKey)&&!GroupTextWire::decode(b,28,oldText,testKey)&&!MeshWire::decode(b,28,mesh)&&!Protocol::decodeBLE(b,28,direct));
       b[19]^=1;assert(!ConfirmedWire::decode(b,28,d,testKey));
       nextTx[i]=t+ConfirmedWire::holdMs+ConfirmedWire::gapMs;
       for(unsigned j=0;j<n;++j)if(i!=j&&(dense||i+1==j||j+1==i)){
        if(loseCommit&&j==n-1&&f.type==ConfirmedWire::Commit)continue;
        if(loseInitialReady&&f.type==ConfirmedWire::Ready&&f.round<2)continue;
        if(selectiveLoss&&++frames%9==0)continue;
        air.push_back({f,j,t+50});
       }
      }
     }
     RemoteWire::Command out{};
     uint8_t localOp=op==RemoteWire::ConfirmedAction?RemoteWire::Action:op==RemoteWire::ConfirmedText?RemoteWire::Text:RemoteWire::Mood;
     if(g[i].launch(local,true,localOp,out)){
      assert(!launched[i]&&out.op==localOp&&out.length==c.length&&out.duration==c.duration&&!memcmp(out.payload,c.payload,c.length));
      launched[i]=t;assert(g[0].report(local).ready==count);
     }
    }
   }
   auto r=g[0].report(base+80000);
   if(missing){assert(r.phase==Confirmed::Aborted&&r.ready<count);uint8_t absent[48][6]{};assert(g[0].missingReady(absent,48)==count-r.ready);assert(!memcmp(absent[0],mac[n-1],6));for(unsigned i=0;i<n;++i)assert(!launched[i]);}
   else{
    assert(r.phase==Confirmed::Started&&r.ready==count);
    if(loseCommit)assert(r.acked<count);else assert(r.acked==count);
    uint32_t first=UINT32_MAX,last=0;
    for(unsigned i=0;i<n;++i){if(loseCommit&&i==n-1){assert(!launched[i]);continue;}assert(launched[i]);first=std::min(first,launched[i]);last=std::max(last,launched[i]);}
    assert(last-first<=1500);
    if(!missing&&!loseCommit&&!selectiveLoss&&!wrap&&!loseInitialReady&&n==4&&op==RemoteWire::ConfirmedAction)assert(last<20000);
   }
   std::cout<<"PASS: confirmed "<<n<<" nodes op="<<unsigned(op)<<" ready="<<unsigned(r.ready)<<"/"<<count<<" ack="<<unsigned(r.acked)<<" phase="<<unsigned(r.phase)<<"\n";
  };
  model(4,false,RemoteWire::ConfirmedAction,false,false,false,false);
  model(4,false,RemoteWire::ConfirmedText,false,false,false,true);
  model(4,false,RemoteWire::ConfirmedAction,false,false,false,false,true);
  model(4,true,RemoteWire::ConfirmedAction,false,false,false,false,true);
  static_assert(ConfirmedWire::prepareMs(ConfirmedWire::Text,48,48)+ConfirmedWire::commitMs(48)<=ConfirmedWire::maxLeadMs);
  model(4,false,RemoteWire::ConfirmedMood,false,false,true,false);
  model(4,false,RemoteWire::ConfirmedAction,true,false,false,false);
  model(4,false,RemoteWire::ConfirmedAction,false,true,false,false);
  model(25,true,RemoteWire::ConfirmedAction,false,false,true,false);
  {Confirmed::Session follower;uint8_t mac[6]={2};follower.begin(mac);
   ConfirmedWire::Frame f{};f.sender[0]=1;f.id=42;f.count=1;f.tail=3;f.remaining=2000;f.data[0]=ConfirmedWire::AssetRef;
   assert(follower.receive(f,100,100,true));
   ConfirmedWire::Frame tx{};for(unsigned t=100;t<22000;t+=100)if(follower.take(t,tx))assert(tx.type!=ConfirmedWire::Ready);
   RemoteWire::Command out{};assert(!follower.launch(20200,true,RemoteWire::Mood,out));
  }

 }
 std::cout<<"PASS: collective conflict convergence, lost first advertisement, late-start cancellation\n";
 std::cout<<"PASS: collective wire isolation, bounded repeated waves, short grace, replay window, hop countdown\n";
 std::cout<<"PASS: "<<cases<<" old/new byte-for-byte frames; all 16,777,216 type/ID combinations; 150 answer mappings; malformed frame checks\n";
}
