// Host-only tests: authenticated framing, cache, missing requests and G2
// integration, including loss, chains, cache reuse, abort and old peers.
#include "../pixel/protocol.h"
#include <cassert>
#include <iostream>
#include <vector>
#include <algorithm>
constexpr uint8_t key[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
using R=RemoteWire::AssetWire::Record;
R drawing(unsigned salt){
 R r{};r.used=true;
 for(unsigned i=0;i<sizeof(r.bitmap);++i)r.bitmap[i]=uint8_t((i*37+salt*13)^((i/17)*salt));
 RemoteWire::AssetWire::digest(r.bitmap,r.id);return r;
}
struct Result{unsigned data=0,requests=0,first=0,last=0,ready=0,ack=0,launched=0;uint8_t phase=0;};
Result model(Confirmed::Session* g,unsigned n,bool dense,const R& r,uint32_t base,uint32_t id,bool loss=false,bool missing=false,bool old=false,bool loseCommit=false){
 uint8_t mac[25][6]{},members[25][6]{};unsigned count=0;
 for(unsigned i=0;i<n;++i){mac[i][0]=1;mac[i][5]=uint8_t(i+1);g[i].begin(mac[i]);if(i)memcpy(members[count++],mac[i],6);}
 RemoteWire::Command c{};c.id=id;c.op=RemoteWire::ConfirmedAsset;c.ttl=30;c.duration=10;c.length=1;c.payload[0]=3;
 assert(g[0].startAsset(c,r,id,base,members,count));
 struct Air{bool asset;ConfirmedWire::Frame g2{};AssetMeshWire::Frame ga{};unsigned dest,at;};
 std::vector<Air> air;uint32_t next[25]{},launch[25]{};
 Result out{};
 unsigned transmissions=0;
 for(unsigned t=0;t<80000;t+=50){
  for(auto it=air.begin();it!=air.end();){
   if(it->at>t){++it;continue;}
   unsigned j=it->dest;uint32_t local=base+t+j*17;
   if(it->asset){
    if(!(old&&j==n-1))g[j].receiveAsset(it->ga,local,base+it->at+j*17);
   }else g[j].receive(it->g2,local,base+it->at+j*17,!(missing&&j==n-1));
   it=air.erase(it);
  }
  for(unsigned i=0;i<n;++i){
   uint32_t now=base+t+i*17;g[i].tick(now);
   if(t>=next[i]){
    ConfirmedWire::Frame f{};AssetMeshWire::Frame a{};bool isAsset=false;bool tx=g[i].take(now,f);
    if(!tx&&!(old&&i==n-1)){tx=g[i].takeAsset(now,a);isAsset=tx;}
    if(tx){
     uint8_t b[28]{};ConfirmedWire::Frame gd{};AssetMeshWire::Frame ad{};
     if(isAsset){
      assert(AssetMeshWire::encode(a,b,28,key)&&AssetMeshWire::decode(b,28,ad,key));
      assert(!ConfirmedWire::decode(b,28,gd,key));Protocol::Frame v4{};MeshWire::Frame m{};GroupTextWire::Frame gt{};CollectiveWire::Frame cc{};AliasWire::Frame pn{};GroupSeqWire::Frame gs{};
      assert(!Protocol::decodeBLE(b,28,v4)&&!MeshWire::decode(b,28,m)&&!GroupTextWire::decode(b,28,gt,key)&&!CollectiveWire::decode(b,28,cc,key)&&!AliasWire::decode(b,28,pn)&&!GroupSeqWire::decode(b,28,gs));
      b[20]^=1;assert(!AssetMeshWire::decode(b,28,ad,key));
      if(a.type==AssetMeshWire::Data)++out.data;else ++out.requests;
      next[i]=t+AssetMeshWire::holdMs+AssetMeshWire::gapMs;
     }else{assert(ConfirmedWire::encode(f,b,28,key)&&ConfirmedWire::decode(b,28,gd,key));assert(!AssetMeshWire::decode(b,28,ad,key));next[i]=t+ConfirmedWire::holdMs+ConfirmedWire::gapMs;}
     for(unsigned j=0;j<n;++j)if(i!=j&&(dense||i+1==j||j+1==i)){
      if(loseCommit&&!isAsset&&j==n-1&&f.type==ConfirmedWire::Commit)continue;
      // Model a few consistently missing first-wave chunks, plus intermittent packet loss.
      if(loss&&isAsset&&a.type==AssetMeshWire::Data&&a.wave==0&&a.index%7==0&&t<26000)continue;
      if(loss&&++transmissions%11==0)continue;
      air.push_back({isAsset,f,a,j,t+50});
     }
    }
   }
   RemoteWire::Command display{};
   if(g[i].launch(now,true,RemoteWire::ConfirmedAsset,display)){
    assert(!launch[i]);assert(display.length==8&&display.duration==10&&!memcmp(display.payload,r.id,8));
    assert(g[i].assetBitmap()&&!memcmp(g[i].assetBitmap(),r.bitmap,sizeof(r.bitmap)));
    assert(g[0].report(now).ready==count);launch[i]=t;
   }
  }
 }
 auto report=g[0].report(base+80000);out.phase=report.phase;out.ready=report.ready;out.ack=report.acked;out.first=UINT32_MAX;
 for(unsigned i=0;i<n;++i)if(launch[i]){++out.launched;out.first=std::min(out.first,launch[i]);out.last=std::max(out.last,launch[i]);}
 std::cout<<"asset "<<n<<" nodes "<<(dense?"dense":"chain")<<" data="<<out.data<<" requests="<<out.requests<<" READY="<<out.ready<<"/"<<count<<" ACK="<<out.ack<<" launch="<<out.launched<<" phase="<<unsigned(out.phase)<<" start="<<out.last<<" spread="<<(out.launched?out.last-out.first:0)<<"\n";
 return out;
}
int main(){
 static_assert(ConfirmedWire::prepareMs(ConfirmedWire::AssetRef,8,48)+ConfirmedWire::commitMs(48)==ConfirmedWire::maxLeadMs);
 const auto r=drawing(1);
 {
  AssetMesh::Transfer t;uint8_t local[6]={1,0,0,0,0,2},leader[6]={1,0,0,0,0,1};
  t.begin(local,leader,1,r.id,100,false);
  for(unsigned wave=0;wave<2;++wave){
   for(unsigned i=0;i<AssetMeshWire::parts;++i){
    AssetMeshWire::Frame f{};f.id=1;f.index=i;f.wave=wave;memcpy(f.sender,leader,6);memcpy(f.data,r.bitmap+i*AssetMeshWire::chunk,AssetMeshWire::chunk);
    if(!wave&&i==0)f.data[0]^=1;
    assert(t.receive(f,200+wave*1000+i,1));
   }
   assert(t.ready()==bool(wave));
  }
  assert(!memcmp(t.bitmap(),r.bitmap,sizeof(r.bitmap)));
 }

 {
  Confirmed::Session g[4];auto a=model(g,4,false,r,100,1);assert(a.phase==Confirmed::Started&&a.launched==4&&a.ack==3&&a.last-a.first<=1500);
  // All peers have verified the same content: no new 224-byte transfer necessary.
  auto b=model(g,4,false,r,100000,2);assert(b.phase==Confirmed::Started&&b.launched==4&&b.last<20000&&b.data<a.data/3);
 }
 {
  Confirmed::Session g[4];auto a=model(g,4,false,drawing(2),UINT32_MAX-17000,3,true);assert(a.phase==Confirmed::Started&&a.launched==4&&a.ack==3&&a.last-a.first<=1500&&a.requests>0);
 }
 {
  Confirmed::Session g[4];auto a=model(g,4,true,drawing(3),100,4,true);assert(a.phase==Confirmed::Started&&a.launched==4&&a.ack==3);
 }
 {
  Confirmed::Session g[4];auto a=model(g,4,false,drawing(4),100,5,false,true);assert(a.phase==Confirmed::Aborted&&a.launched==0&&a.ready<3);
 }
 {
  Confirmed::Session g[4];auto a=model(g,4,true,drawing(5),100,6,false,false,true);assert(a.phase==Confirmed::Aborted&&a.launched==0&&a.ready<3);
 }
 {
  Confirmed::Session g[4];auto a=model(g,4,false,drawing(6),100,7,false,false,false,true);assert(a.launched==3&&a.ack==2);
 }
 std::cout<<"PASS: bitmap group confirmation/cache/repair/legacy abort/COMMIT loss\n";
}
