// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see pixel/README.md and LICENSE.
// Host-only test (no Arduino libraries required).
#include "../pixel/graphics.h"
#include <cassert>
#include <iostream>
#include <algorithm>
#include <vector>
using namespace DisplayLayout;
struct Bounds {
 int minX=128,minY=64,maxX=-1,maxY=-1;
 int color=1;bool peerOverlap=false;
 void region(int x1,int y1,int x2,int y2){if(x1<=124&&x2>=116&&y1<=53&&y2>=45)peerOverlap=true;}
 void point(int x,int y){
  region(x,y,x,y);
  minX=std::min(minX,x);minY=std::min(minY,y);
  maxX=std::max(maxX,x);maxY=std::max(maxY,y);
 }
 void rect(int x,int y,int w,int h){assert(w>0&&h>0);region(x,y,x+w-1,y+h-1);point(x,y);point(x+w-1,y+h-1);}
 void drawRBox(int x,int y,int w,int h,int r){assert(r>=0 && 2*r<=w && 2*r<=h);rect(x,y,w,h);}
 void drawBox(int x,int y,int w,int h){rect(x,y,w,h);}
 void drawHLine(int x,int y,int w){rect(x,y,w,1);}
 void drawLine(int a,int b,int c,int d){region(std::min(a,c),std::min(b,d),std::max(a,c),std::max(b,d));point(a,b);point(c,d);}
 void drawTriangle(int a,int b,int c,int d,int e,int f){point(a,b);point(c,d);point(e,f);}
 void drawCircle(int x,int y,int r,uint8_t opt=15){
  // Upper quadrants are flagged as 3 in this test.
  region(x-r,y-r,x+r,opt==3?y:y+r);point(x-r,y-r);point(x+r,opt==3?y:y+r);
 }
 void drawDisc(int x,int y,int r){drawCircle(x,y,r);}
 void drawEllipse(int x,int y,int rx,int ry){region(x-rx,y-ry,x+rx,y+ry);point(x-rx,y-ry);point(x+rx,y+ry);}
 void setDrawColor(uint8_t v){color=v;}
};
int main(){
 for(unsigned pin:{100000u,123456u,888888u,987654u,999999u}){
  Bounds b;Pairing::drawDigits(b,pin);assert(b.minX>=0&&b.maxX<128&&b.minY>=16&&b.maxY<56);
 }
 std::cout<<"PASS: six-digit PIN, three-plus-three layout within display bounds\n";
 {
  uint8_t pixels[RemoteWire::AssetWire::bitmapSize]{};pixels[0]=0x80;pixels[sizeof(pixels)-1]=1;
  Bounds fullDraw;CustomFace::draw(fullDraw,Geometry{1000},pixels);
  assert(fullDraw.minX==0&&fullDraw.maxX==127&&fullDraw.minY==0&&fullDraw.maxY==55);
  for(unsigned i=0;i<sizeof(pixels);++i)pixels[i]=255;
  for(int blend=0;blend<=1000;blend+=10){Geometry g{blend};Bounds b;CustomFace::draw(b,g,pixels);assert(b.minX>=0&&b.maxX<128&&b.minY==g.top()&&b.maxY==55);}
  std::cout<<"PASS: custom bitmap MSB orientation, full 128x56, compact/transition bounds and footer isolation\n";
 }

 Transition t(true);t.begin(1000);assert(t.geometry().expansion==full);
 assert(!t.titleReady());
 t.update(1010,true);assert(t.geometry().expansion==full);
 int previous=full;
 for(uint32_t now=1011;now<=1410;++now){
  t.update(now,true);assert(t.geometry().expansion<=previous);
  previous=t.geometry().expansion;
  if(now<1410) assert(!t.titleReady());
 }
 assert(t.titleReady());assert(!t.moving());assert(t.geometry().top()==16);
 t.update(1500,false);assert(t.geometry().expansion==0);
 for(uint32_t now=1501;now<=1900;++now){
  t.update(now,false);assert(t.geometry().expansion>=previous);
  previous=t.geometry().expansion;
 }
 assert(t.geometry().expansion==full);
 // Mid-transition reversal is continuous.
 t.update(2000,true);t.update(2150,true);
 int mid=t.geometry().expansion;t.update(2150,false);assert(t.geometry().expansion==mid);
 t.update(2550,false);assert(t.geometry().expansion==full);
 // Tick wrap-around and legacy dual-color mode.
 t.begin(UINT32_MAX-100);t.update(UINT32_MAX-50,true);t.update(349,true);assert(t.titleReady());
 Transition dual(false);dual.begin(0);dual.update(1000,true);dual.update(2000,false);
 assert(dual.titleReady() && dual.geometry().top()==16 && dual.geometry().expansion==0);
 assert(readingAllowanceMs==(adaptive?600u:0u));
 Geometry compact{0},large{full};
 assert(compact.x(28)==28 && compact.y(20)==20 && compact.length(24)==24);
 assert(large.length(24)==30 && large.top()==0 && large.bottom()==56);
 // All moods, blink phases, animation extrema and mouth cycles across blend.
 unsigned long cases=0;
 for(int blend=0;blend<=full;blend+=10)
 for(int mood=0;mood<12;++mood)
 for(int dx=-10;dx<=10;dx+=5)
 for(int dy=-6;dy<=-4;++dy)
 for(int openness=0;openness<=100;openness+=10)
 for(uint32_t now=0;now<2400;now+=90){
  Bounds b;
  const auto m=static_cast<Mood>(mood);
  const bool sleeping=m==Mood::Sleep;
  const bool talking=blend==0 && (now%180==0);
  Face::drawTo(b,Geometry{blend},m,sleeping?0:dx,sleeping?-5:dy,openness,now,talking,3);
  if(!(b.minX>=0 && b.maxX<128 && b.minY>=Geometry{blend}.top() && b.maxY<56 && b.color==1)){
   std::cerr<<"Bounds failed: blend="<<blend<<" mood="<<mood<<" dx="<<dx<<" dy="<<dy<<" openness="<<openness<<" time="<<now<<" ["<<b.minX<<","<<b.minY<<","<<b.maxX<<","<<b.maxY<<"]\n";
   return 1;
  }
  // Peer relationship x116..124 is only visible in compact mode.
  if(!blend) assert(b.maxX<116);
  ++cases;
 }

 // Contextual actions: every millisecond phase across all ten actions.
 unsigned actionCases=0;
 bool previewKinds[unsigned(Action::Kind::Count)]{};
 for(auto id:Action::previewIds){
  const auto kind=Action::forPhrase(id);
  assert(kind!=Action::Kind::None && !previewKinds[unsigned(kind)]);
  previewKinds[unsigned(kind)]=true;
 }
 for(unsigned k=1;k<unsigned(Action::Kind::Count);++k){
  if(k<=unsigned(Action::Kind::Encourage))assert(previewKinds[k]);
  auto kind=static_cast<Action::Kind>(k);
  for(uint32_t age=0;age<Action::duration(kind);++age){
   Bounds b;Action::drawTo(b,{kind,age,false},3);
   if(!(b.minX>=0&&b.maxX<128&&b.minY>=16&&b.maxY<56&&b.color==1&&!b.peerOverlap)){
    std::cerr<<"Action bounds failed: "<<Action::label(kind)<<" at "<<age<<" ["<<b.minX<<","<<b.minY<<","<<b.maxX<<","<<b.maxY<<"] peer="<<b.peerOverlap<<"\n";return 1;
   }
   ++actionCases;
  }
 }
 // Assert all affirmative answers map to their original invitations and
 // negative/neutral answers never play the proposed action.
 for(uint16_t q=81;q<131;++q){
  uint16_t a=Protocol::answerFor(q);
  assert(Action::forPhrase(a)==Action::forPhrase(q));
  assert(Action::forPhrase(a+1)==Action::Kind::None);
  assert(Action::forPhrase(a+2)==Action::Kind::None);
 }
 assert(Action::forPhrase(0)==Action::Kind::None);
 assert(Action::forPhrase(371)==Action::Kind::None);
 // Invitation vs agreement: no question itself starts a social action.
 using K=Action::Kind;using O=Action::Origin;using P=Action::Phase;
 unsigned invitations=0;
 for(uint16_t q=81;q<131;++q){
  assert(Action::socialGesture(q)==K::None);
  const auto kind=Action::invitation(q);
  const auto a=Protocol::answerFor(q);
  assert(Action::accepted(a)==kind);
  assert(Action::accepted(a+1)==K::None&&Action::accepted(a+2)==K::None);
  if(kind!=K::None)++invitations;
 }
 assert(invitations==9);
 assert(Action::invitation(81)==K::Coffee&&Action::accepted(131)==K::Coffee);
 assert(Action::accepted(132)==K::None&&Action::accepted(133)==K::None);
 assert(Action::accepted(0)==K::None&&Action::accepted(81)==K::None);
 assert(Action::socialGesture(281)==K::Wave&&Action::socialGesture(320)==K::Wave);
 // Explicit lifecycle independent from title / renderer: preparing, performing,
 // recovery, then idle. Pending dialogue replaces a not-started local request.
 Action::Engine engine;
 assert(!engine.submit({K::None,O::Local},0));
 assert(engine.submit({K::Water,O::Autonomous},100));
 assert(engine.phase(100)==P::Queued);
 assert(!engine.submit({K::Think,O::Local},101));
 Action::Intent agreed{K::Coffee,O::Dialogue,123,{1,2,3,4,5,6}};
 assert(engine.submit(agreed,102));
 assert(engine.pending().transaction==123&&engine.pending().peer[5]==6);
 assert(engine.update(1000,false).started.kind==K::None&&engine.phase(1000)==P::Queued);
 assert(engine.update(1000,true).started.kind==K::Coffee&&engine.running());
 assert(engine.phase(1599)==P::Preparing&&engine.compact(1599));
 assert(engine.frame(1599).kind==K::None);
 assert(engine.phase(1600)==P::Performing&&engine.frame(1600).elapsed==0);
 assert(engine.frame(7599).elapsed==5999);
 assert(engine.phase(7600)==P::Recovering&&!engine.compact(7600));
 assert(engine.frame(7600).kind==K::None);
 assert(engine.update(8200,false).finished.kind==K::Coffee&&!engine.occupied());
 // A new pending action cannot overwrite an in-progress action.
 assert(engine.submit({K::Dance,O::Local},8300));engine.update(8300,true);
 assert(engine.submit({K::Rest,O::Dialogue},8400));
 assert(engine.current().kind==K::Dance&&engine.pending().kind==K::Rest);
 uint32_t end=8300+Action::lifetime(K::Dance);
 auto next=engine.update(end,true);
 assert(next.finished.kind==K::Dance&&next.started.kind==K::Rest);
 engine.update(end+Action::lifetime(K::Rest),false);
 assert(!engine.running());
 // Pending TTL and unsigned clock rollover.
 assert(engine.submit({K::Think,O::Autonomous},UINT32_MAX-100));
 assert(engine.update(50,false).expired.kind==K::None);
 assert(engine.update(Action::queueTtlMs-101,false).expired.kind==K::Think);
 assert(!engine.occupied());
 assert(engine.submit({K::Water,O::Local},UINT32_MAX-300));
 engine.update(UINT32_MAX-300,true);
 assert(engine.phase(299)==P::Performing);
 assert(engine.frame(350).elapsed==51);
 assert(engine.update(10000,false).finished.kind==K::Water);
 // Phone collective preempts any old local or group action, keeps its
 // own actor alive until completion, and erases stale queued requests.
 {
  Action::Engine e;
  assert(e.submit({K::Dance,O::Group},100));e.update(100,true);
  assert(e.submit({K::Water,O::Autonomous},200));
  auto cancelled=e.preemptForCollective();
  assert(cancelled.finished.kind==K::Dance&&cancelled.expired.kind==K::Water&&!e.occupied());
  assert(e.submit({K::Coffee,O::Collective},1000));
  assert(e.preemptForCollective().expired.kind==K::None);
  assert(e.update(1000,true).started.kind==K::Coffee);
  assert(e.preemptForCollective().finished.kind==K::None&&e.running());
  assert(e.update(1000+Action::lifetime(K::Coffee),true).finished.kind==K::Coffee&&!e.occupied());
 }
 {
  Group::Session g;uint8_t own[6]={2},leader[6]={1};g.begin(own);
  GroupSeqWire::Frame f{};std::memcpy(f.sender,leader,6);std::memcpy(f.target,own,6);f.type=GroupSeqWire::Prepare;f.question=81;f.session=9;
  g.receive(f,100,100,true,true);assert(g.busy());g.cancel();assert(!g.busy());
  g.receive(f,200,200,true,true);assert(!g.busy());
  f.session=10;g.ignore(f);g.receive(f,300,300,true,true);assert(!g.busy());
  f.session=11;g.receive(f,400,400,true,true);assert(g.busy());g.cancel();
  f.session=12;g.receive(f,500,500,false,true);assert(!g.busy());
  auto decline=g.update(500,true);assert(decline.send&&decline.frame.type==GroupSeqWire::Decline);
  g.receive(f,600,600,true,true);assert(!g.busy());
 }
 std::cout<<"PASS: phone priority over running and queued actors, group cancellation and stale Prepare suppression\n";
 std::cout<<"PASS: "<<actionCases<<" action phases; safe drawing areas; 9 invitations, acceptance/rejection, independent lifecycle, queue priority, expiry and rollover\n";
 // Social tone regression: even a previously used affirmative answer is never
 // suppressed. Test trait extremes, mood, affinity and all recency states.
 double minAccept=1,maxAccept=0;unsigned profiles=0;
 for(int energy:{10,50,90})for(int happiness:{10,50,90})for(int lazy:{10,50,90})
 for(int sarcasm:{10,50,90})for(int calm:{10,50,90})for(int m=0;m<12;++m)
 for(int aff:{-100,-40,0,40,100})for(int recent=0;recent<8;++recent){
  auto w=Action::responseWeights(81,static_cast<Mood>(m),energy,happiness,lazy,sarcasm,calm,aff,recent&1,recent&2,recent&4);
  assert(w.positive>0&&w.neutral>0&&w.negative>0);
  double prob=double(w.positive)/(w.positive+w.neutral+w.negative);
  minAccept=std::min(minAccept,prob);maxAccept=std::max(maxAccept,prob);
  assert(prob>0.55);
  ++profiles;
 }
 std::cout<<"PASS: "<<profiles<<" response policy combinations, coffee acceptance floor "<<int(minAccept*100)<<"%, max "<<int(maxAccept*100)<<"%\n";

 // Addressed group simulation: different local millis ticks, queue delay,
 // legacy heartbeat airtime, duplicate RF delivery and loss.
 auto simulateGroup=[](unsigned count,bool refuseThird,bool allLost,bool wrap,bool silentThird){
  assert(count>=3&&count<=25);
  uint8_t mac[25][6]{};
  Group::Session members[25];
  uint32_t offset[25]{};
  for(unsigned i=0;i<count;++i){mac[i][5]=i+1;members[i].begin(mac[i]);offset[i]=wrap?UINT32_MAX-8000+i*4321:100000+i*71553;}
  assert(members[0].startOffer(81,100,offset[0],mac,count));
  if(count==3&&!silentThird)assert(members[1].startOffer(81,200,offset[1],mac,count));
  uint32_t began[25]={};unsigned launches=0,frameNo=0;
  struct Delivery{GroupSeqWire::Frame frame;uint32_t at,rxAt;unsigned destination;};
  std::vector<Delivery> traffic;
  for(uint32_t ms=0;ms<360000;ms+=25){
   for(auto it=traffic.begin();it!=traffic.end();){
    if(ms>=it->at){
     if(!(silentThird&&it->destination==2))members[it->destination].receive(it->frame,it->rxAt+offset[it->destination],ms+offset[it->destination],true,!(refuseThird&&it->destination==2));
     it=traffic.erase(it);
    }else ++it;
   }
   for(unsigned i=0;i<count;++i){
    if(silentThird&&i==2)continue;
    const bool radioFree=(ms+i*350)%5000>=1000;
    auto result=members[i].update(ms+offset[i],radioFree);
    if(result.launch.kind!=K::None){
     assert(!began[i]);assert(result.launch.kind==K::Coffee&&result.launch.transaction==100);
     began[i]=ms+1;assert(result.launch.participants==count-(refuseThird||silentThird?1u:0u));++launches;
    }
    if(result.send){
     uint8_t bytes[GroupSeqWire::size]{};assert(GroupSeqWire::encode(result.frame,bytes,sizeof(bytes)));
     Protocol::Frame legacy{};assert(!Protocol::decodeBLE(bytes,sizeof(bytes),legacy));
     GroupWire::Frame prev{};assert(!GroupWire::decode(bytes,sizeof(bytes),prev));
     GroupSeqWire::Frame decoded{};assert(GroupSeqWire::decode(bytes,sizeof(bytes),decoded));
     assert(decoded.session==result.frame.session&&decoded.type==result.frame.type);
     // Everyone can overhear; only target is entitled to respond.
     for(unsigned j=0;j<count;++j)if(i!=j){
      ++frameNo;if(allLost||frameNo%5==0)continue;
      uint32_t arrival=ms+25+(frameNo*13)%150;uint32_t queueDelay=(frameNo*7)%250;
      traffic.push_back({decoded,arrival+queueDelay,arrival,j});
      if(frameNo%7==0)traffic.push_back({decoded,arrival+queueDelay+75,arrival+25,j});
     }
    }
   }
   if(allLost&&ms>=20000)break;
   if(!allLost&&launches==count-(refuseThird||silentThird?1u:0u))break;
  }
  if(allLost){assert(launches==0);return;}
  assert(launches==count-(refuseThird||silentThird?1u:0u));
  uint32_t low=began[0],high=began[0];
  for(unsigned i=1;i<count;++i)if(began[i]){low=std::min(low,began[i]);high=std::max(high,began[i]);}
  assert(high-low<=300);
  std::cout<<"PASS: addressed group "<<launches<<" participants, simulated skew "<<high-low<<" ms, start "<<high<<" ms"<<(wrap?" (rollover)":"")<<"\n";
 };
 simulateGroup(3,false,false,false,false);simulateGroup(3,true,false,false,false);simulateGroup(3,false,true,false,false);simulateGroup(3,false,false,true,false);simulateGroup(3,false,false,false,true);simulateGroup(25,false,false,false,false);
 // A Prepare sent to another device cannot reserve us or yield a reply.
 {
  uint8_t a[6]={1},b[6]={2},c[6]={3};
  Group::Session member;member.begin(c);
  GroupSeqWire::Frame f{};std::memcpy(f.sender,a,6);std::memcpy(f.target,b,6);f.type=GroupSeqWire::Prepare;f.question=81;f.session=17;
  member.receive(f,100,150,true,true);assert(!member.busy()&&!member.update(500,true).send);
  std::memcpy(f.target,c,6);member.receive(f,100,150,true,true);assert(member.busy());
  assert(member.update(150,true).frame.type==GroupSeqWire::Ready);
  f.type=GroupSeqWire::Arm;f.remaining=500;f.participants=2;
  member.receive(f,1000,1200,true,true);assert(member.update(1200,true).frame.type==GroupSeqWire::Armed);
  assert(member.update(5999,true).launch.kind==K::None);
  assert(member.update(6000,true).launch.kind==K::Coffee);
  member.receive(f,6001,6100,true,true);assert(!member.busy());
 }
 // Group state machine over the bounded relay transport. Four nodes in a
 // diamond, leader cannot communicate directly with the fourth.
 auto relayedGroup=[](bool baseDwell){
  const uint8_t mac[4][6]={{1},{2},{3},{4}};const uint8_t links[]={1,2,2,2};
  Group::Session g[4];Mesh::Router r[4];uint8_t seq[4]{};
  const uint32_t clock[4]={100000,80000,UINT32_MAX-4000,333333};
  for(int i=0;i<4;++i){g[i].begin(mac[i]);r[i].begin(mac[i]);}
  assert(g[0].startOffer(81,987,clock[0],mac,4,links));
  struct Delivery{MeshWire::Frame f;unsigned d;uint32_t at;};std::vector<Delivery> traffic;
  uint32_t nextAir[4]{},launchAt[4]{};unsigned launches=0,armed=0;
  for(uint32_t ms=0;ms<90000;ms+=50){
   for(auto it=traffic.begin();it!=traffic.end();){
    if(ms<it->at){++it;continue;}
    unsigned d=it->d;auto f=it->f;
    if(r[d].receive(f,clock[d]+ms,clock[d]+ms)){
     GroupSeqWire::Frame frame{};assert(MeshWire::toGroup(f,frame));
     g[d].receive(frame,clock[d]+ms,clock[d]+ms,true,true,true);
    }
    it=traffic.erase(it);
   }
   for(int i=0;i<4;++i){
    unsigned confirmed=g[i].confirmed();
    const bool free=ms>=nextAir[i]&&(!baseDwell||(ms+i*450)%5000>=1000);
    auto res=g[i].update(clock[i]+ms,free&&(!baseDwell||!r[i].available(clock[i]+ms)));
    if(res.send)r[i].submit(MeshWire::fromGroup(res.frame,++seq[i]),clock[i]+ms);
    if(res.launch.kind!=K::None){assert(res.launch.transaction==987&&res.launch.participants==4);assert(!launchAt[i]);launchAt[i]=ms+1;++launches;if(i==0)armed=confirmed;}
    if(!free)continue;
    MeshWire::Frame f{};if(!r[i].take(clock[i]+ms,f))continue;nextAir[i]=ms+1400;
    for(int j=0;j<4;++j)if(i!=j&&!((i==0&&j==3)||(i==3&&j==0))){
     traffic.push_back({f,unsigned(j),ms+150});traffic.push_back({f,unsigned(j),ms+350});
    }
   }
   if(launches==4)break;
  }
  assert(launches==4&&armed==3);
  uint32_t hi=0,lo=UINT32_MAX;for(auto ms:launchAt){hi=std::max(hi,ms);lo=std::min(lo,ms);}
  assert(hi-lo<1500);
  std::cout<<"PASS: four-node relayed group, all 3 Armed ACKs, simulated start spread "<<hi-lo<<" ms"<<(baseDwell?" with legacy heartbeat dwell":"")<<"\n";
 };
 relayedGroup(false);relayedGroup(true);
 std::cout<<"PASS: transition, reversal, rollover, two-color fallback, reading allowance, "<<cases<<" geometry cases\n";
}
