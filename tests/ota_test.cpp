// Host tests of actual OTA state machine. Driver and flash are simulated.
#define PIXEL_OTA_CORE_ONLY
#include "../pixel/ota.h"
#include <cassert>
#include <iostream>
#include <vector>
#include <openssl/sha.h>
using namespace PixelOTA;
struct Driver{
 std::vector<uint8_t> bytes;uint32_t cap=slotSize;bool open=false,valid=false,selected=false,restarted=false,failWrite=false,failEnd=false,failActivation=false;
 uint32_t capacity()const{return cap;}uint8_t flags()const{return 0;}
 bool begin(uint32_t){bytes.clear();open=true;valid=false;return true;}
 bool write(const uint8_t*b,size_t n){if(failWrite)return false;bytes.insert(bytes.end(),b,b+n);return open;}
 bool digest(uint8_t* h){SHA256(bytes.data(),bytes.size(),h);return open;}
 bool end(){open=false;return valid=!failEnd;}
 bool activate(){return selected=valid&&!failActivation;}
 bool rollback(){return selected=valid;}
 void abort(){open=false;valid=false;}void restart(){restarted=true;}
};
std::vector<uint8_t> image(uint8_t target=3,uint8_t panel=0){
 std::vector<uint8_t> b(999);for(unsigned i=0;i<b.size();++i)b[i]=i*71;b[0]=0xe9;b[1]=1;b[12]=target==3?5:13;b[13]=0;
 char m[20]{};marker(m,target,panel);memcpy(b.data()+91,m,18);return b;
}
void start(Session<Driver>& s,const std::vector<uint8_t>& b,uint32_t now=100,uint8_t target=3,uint8_t panel=0,uint32_t token=91,bool allowed=true,bool hot=false){
 uint8_t p[44]{1,Begin};write32(p+2,token);write32(p+6,b.size());p[10]=target;p[11]=panel;SHA256(b.data(),b.size(),p+12);s.command(p,44,now,allowed,hot);
}
void data(Session<Driver>& s,const std::vector<uint8_t>& b,unsigned off,unsigned len,uint32_t now,uint32_t token=91){
 uint8_t p[maxPacket]{1,Data};write32(p+2,token);write32(p+6,off);memcpy(p+10,b.data()+off,len);s.command(p,10+len,now,true,false);
}
void op(Session<Driver>& s,uint8_t type,uint32_t now,uint32_t token=91){
 uint8_t p[6]{1,type};write32(p+2,token);s.command(p,6,now,true,false);
}
void all(Session<Driver>& s,const std::vector<uint8_t>& b){
 for(unsigned i=0;i<b.size();i+=maxChunk)data(s,b,i,std::min<unsigned>(maxChunk,b.size()-i),200+i);
}
int main(){
 auto b=image();
 {Driver d;Session<Driver>s(d,3,0);start(s,b);assert(s.phase()==Receiving);data(s,b,96,96,120);assert(s.received()==0&&s.error()==Offset);
 data(s,b,0,96,130);data(s,b,0,96,140);assert(s.received()==96&&d.bytes.size()==96);
 data(s,b,96,96,150,12);assert(s.received()==96);
 all(s,b);assert(s.received()==b.size());assert(d.bytes==b);
 op(s,Activate,1200);assert(!d.selected);op(s,Verify,1201);assert(s.phase()==Verified&&!d.selected);
 op(s,Verify,1202);assert(s.phase()==Verified);op(s,Activate,1203);assert(s.rebooting()&&d.selected);
 s.tick(2000,false,true);assert(!d.restarted);s.tick(4000,false,true);assert(d.restarted);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);auto corrupt=b;corrupt[300]^=1;all(s,corrupt);op(s,Verify,1300);assert(s.phase()==Failed&&s.error()==Hash&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);auto wrong=image(3,1);start(s,wrong);all(s,wrong);op(s,Verify,1300);assert(s.error()==WrongTarget&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);auto wrong=image(6,0);start(s,wrong);data(s,wrong,0,96,200);assert(s.error()==WrongTarget&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b,10,6,0);assert(s.error()==WrongTarget&&!d.open);start(s,b,20,3,0,91,false);assert(s.error()==Busy);start(s,b,30,3,0,91,true,true);assert(s.error()==Hot);}
 {Driver d;Session<Driver>s(d,3,0);d.cap=0;start(s,b);assert(s.error()==NoSlot);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);data(s,b,0,96,200);op(s,Verify,300);assert(s.error()==Offset);s.tick(30201,true,false);assert(s.error()==Timeout&&!d.open&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);all(s,b);op(s,Verify,1300);s.tick(1301,false,false);assert(s.error()==Disconnected&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);d.failWrite=true;data(s,b,0,96,200);assert(s.error()==Flash&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);all(s,b);d.failEnd=true;op(s,Verify,1300);assert(s.error()==Image&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);all(s,b);op(s,Verify,1300);d.failActivation=true;op(s,Activate,1400);assert(s.error()==Flash&&!d.selected);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b,UINT32_MAX-100);s.tick(30000,true,false);assert(s.error()==Timeout);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);s.tick(101,true,true);assert(s.error()==Hot);}
 {Driver d;Session<Driver>s(d,3,0);start(s,b);op(s,Cancel,101);assert(s.error()==Cancelled);start(s,b,200);assert(s.phase()==Receiving);}
 {Driver d;Session<Driver>s(d,3,0);op(s,Rollback,10);assert(s.error()==Image);d.valid=true;op(s,Rollback,20);assert(s.rebooting()&&d.selected);}
 std::cout<<"PASS: OTA offset recovery and duplicate writes, split marker, SHA-256, target/panel, size, token, explicit activate, disconnected/timeout/hot/cancel, flash failures, rollback and rollover\n";
}
