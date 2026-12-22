// Host test for the optional PN metadata codec, complete UTF-8 names and caching.
#include "../pixel/protocol.h"
#include <cassert>
#include <iostream>
#include <cstring>
int main(){
 using namespace AliasWire;
 const uint8_t mac[6]={1,2,3,4,5,6},key[16]={};
 uint8_t b[size]{};
 const char* label="Жігер Español Кириллица 123";
 const unsigned n=strlen(label);
 Cache c;bool forward=false;
 // Out of order, missing and repeated chunks. Until complete, show stable ID.
 uint32_t at=100;
 for(unsigned i=parts(n);i-->1;){
  auto f=make(mac,label,n,i);assert(encode(f,b,size));
  Frame d{};assert(decode(b,size,d));
  assert(!c.ingest(d,at++,forward)&&forward);
  assert(!c.get(at));
  assert(!c.ingest(d,at++,forward)&&!forward);
 }
 auto f=make(mac,label,n,0);assert(encode(f,b,size));
 Frame d{};assert(decode(b,size,d));assert(c.ingest(d,500,forward));
 assert(c.get(500)&&!strcmp(c.get(500),label));
 Protocol::Frame legacy{};MeshWire::Frame mesh{};GroupSeqWire::Frame group{};CollectiveWire::Frame old{};GroupTextWire::Frame t{};ConfirmedWire::Frame g{};
 assert(!Protocol::decodeBLE(b,size,legacy)&&!MeshWire::decode(b,size,mesh)&&!GroupSeqWire::decode(b,size,group));
 assert(!CollectiveWire::decode(b,size,old,key)&&!GroupTextWire::decode(b,size,t,key)&&!ConfirmedWire::decode(b,size,g,key));
 assert(!c.ingest(d,700,forward)&&!forward);
 // Rename and reset, including reassembled indirect metadata.
 const char* longName="АБВГДЕЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ";
 const unsigned ln=strlen(longName);assert(ln==64&&parts(ln)==6);
 Cache relay;
 for(unsigned i=0;i<parts(ln);++i){
  auto z=make(mac,longName,ln,i);z.hops=1;assert(encode(z,b,size));Frame q{};assert(decode(b,size,q));
  const bool complete=relay.ingest(q,1000+i,forward);assert(forward);assert(complete==(i+1==parts(ln)));
 }
 assert(relay.get(2000)&&!strcmp(relay.get(2000),longName));
 // A broken fragment cannot replace the previously complete name.
 auto broken=make(mac,"test",4,0);broken.data[0]='X';assert(!relay.ingest(broken,2100,forward));
 assert(!strcmp(relay.get(2100),longName));
 auto cleared=make(mac,"",0,0);cleared.hops=1;assert(relay.ingest(cleared,2200,forward));assert(!relay.get(2200));
 auto stale=make(mac,longName,ln,0);stale.hops=1;assert(!relay.ingest(stale,2300,forward)&&!forward);
 // Direct user rename-back allowed even immediately after reset.
 for(unsigned i=0;i<parts(ln);++i)relay.ingest(make(mac,longName,ln,i),2400+i,forward);
 assert(relay.get(2500)&&!strcmp(relay.get(2500),longName));
 assert(!relay.get(2500+cacheMs));
 // Wire validation: no oversized name, invalid reserved bits, corrupt trailing.
 assert(!valid(make(mac,label,65,0)));
 auto x=make(mac,"A",1,0);x.data[9]=42;assert(!valid(x));
 x=make(mac,"A",1,0);assert(encode(x,b,size));b[14]|=0x80;assert(!decode(b,size,d));
 Cache rollover;const uint32_t base=UINT32_MAX-20;assert(rollover.ingest(make(mac,"A",1,0),base,forward));
 assert(rollover.get(35));assert(!rollover.get(base+cacheMs));
 std::cout<<"PASS: PN legacy isolation, 64-byte UTF-8, out-of-order chunks, partial/corrupt rename, relay, reset, rename-back and expiry/rollover\n";
}
