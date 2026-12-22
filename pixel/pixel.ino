// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 zh1gr — PIXEL; https://github.com/zh1gr/pix
// GPLv3 §7(b) attribution: see project README.md and LICENSE.
#include <Arduino.h>
#include <esp_system.h>
#include "config.h"
#include "display.h"
#include "behavior.h"
#include "social.h"

Social social;
Animation animation;
PersonalApp app;
Behavior behavior;
ActivityScheduler activityScheduler;
DisplayLayout::Transition layout;
Action::Engine activity;
RemotePresentation remoteView,collectiveView;
uint32_t lastFrame=0;
uint32_t seenLocalToken=0,seenAppToken=0,seenSocialToken=0;

void logActivity(const char* state,const Action::Intent& intent){
 if(intent.kind==Action::Kind::None)return;
 if(intent.origin==Action::Origin::Group)
  Serial.printf("[ACTIVITY] %s %s origin=group participants=%u session=%lu\n",state,Action::label(intent.kind),(unsigned)intent.participants,(unsigned long)intent.transaction);
 else if(intent.origin==Action::Origin::Collective)
  Serial.printf("[ACTIVITY] %s %s origin=collective id=%lu source=%02X%02X%02X\n",state,Action::label(intent.kind),(unsigned long)intent.transaction,intent.peer[3],intent.peer[4],intent.peer[5]);
 else if(intent.origin==Action::Origin::Remote)
  Serial.printf("[ACTIVITY] %s %s origin=remote request=%lu\n",state,Action::label(intent.kind),(unsigned long)intent.transaction);
 else if(intent.origin==Action::Origin::Dialogue)
  Serial.printf("[ACTIVITY] %s %s origin=%s peer=%02X%02X%02X tx=%lu\n",state,
    Action::label(intent.kind),Action::label(intent.origin),intent.peer[3],intent.peer[4],intent.peer[5],
    (unsigned long)intent.transaction);
 else Serial.printf("[ACTIVITY] %s %s origin=%s\n",state,Action::label(intent.kind),Action::label(intent.origin));
}
void reportActivity(const Action::Engine::Events& events){
 logActivity("finished",events.finished);logActivity("expired",events.expired);logActivity("started",events.started);
}
void requestActivity(Action::Intent intent,uint32_t now){
 if(!Profile::contextualActions||intent.kind==Action::Kind::None)return;
 if(social.collectiveBusy()&&intent.origin!=Action::Origin::Collective)return;
 if(activity.submit(intent,now))logActivity("queued",intent);
 else logActivity("skipped",intent);
}
void processRemote(uint32_t now){
 const auto* p=social.remoteCommand();if(!p)return;
 const auto c=*p;
 using namespace RemoteWire;
 // Asset metadata / chunks do not reserve the display; commit is atomic per slot.
 if(c.op>=AssetBegin&&c.op<=AssetRead&&c.op!=AssetShow){
  social.finishRemoteCommand(social.assetCommand(c,now));return;
 }
 if(c.op==AssetShow){
  if(!social.assetAvailable()){social.finishRemoteCommand(Unsupported);return;}
  if(!Assets::records[c.payload[0]].used){social.finishRemoteCommand(Unavailable);return;}
  if(social.collectiveBusy()){social.finishRemoteCommand(Busy);return;}
 }
 // Profile commands are local, authenticated, and applied at a safe presentation boundary.
 if(c.op==SetProfile||c.op==ResetProfile){
  if(social.collectiveBusy()){social.finishRemoteCommand(Busy);return;}
  if(remoteView.active()||social.reserved()||social.message(now)||app.active||behavior.phrase||activity.occupied())return;
  Profile::Settings value=Profile::defaults();
  if(c.op==SetProfile&&!RemoteWire::ProfileWire::decode(c.payload,c.length,value)){social.finishRemoteCommand(Invalid);return;}
  if(!Profile::save(value)){social.finishRemoteCommand(Unavailable);return;}
  behavior.profileChanged(now);animation.begin(now);social.profileChanged();
  social.finishRemoteCommand(Applied);return;
 }
 // Collective phone commands deliberately preempt autonomous activity.
 if(c.op==ConfirmedAction||c.op==ConfirmedText||c.op==ConfirmedMood||c.op==ConfirmedAsset){
  const uint8_t result=social.startConfirmed(c,now);
  social.finishRemoteCommand(result,result==Applied?uint8_t(social.count()):0);return;
 }
 if(c.op==CollectiveAction||c.op==CollectiveText){
  const uint8_t result=c.op==CollectiveText?social.startCollectiveText(c,now):social.startCollective(c.payload[0],now);
  social.finishRemoteCommand(result,result==Applied?uint8_t(social.count()):0);return;
 }
 if(c.op==Clear){remoteView.clear();social.finishRemoteCommand(Applied);return;}
 if(c.op==RGB){
  if(!Board::hasRGB){social.finishRemoteCommand(Unsupported);return;}
  if(Power::thermal==Power::Thermal::Hot){social.finishRemoteCommand(Unavailable);return;}
  Power::flash(c.payload[0],c.payload[1],c.payload[2],uint16_t(c.duration)*1000);social.finishRemoteCommand(Applied);return;
 }
 if(c.op==RemoteWire::Action&&!Profile::contextualActions){social.finishRemoteCommand(Unsupported);return;}
 // Reserve the next idle presentation slot, but let current speech, group
 // commitments and actions complete normally.
 if(remoteView.active()||social.reserved()||social.message(now)||app.active||behavior.phrase||activity.occupied())return;
 if(c.op==RemoteWire::Action){
  ::Action::Intent intent{};intent.kind=static_cast<::Action::Kind>(c.payload[0]);intent.origin=::Action::Origin::Remote;intent.transaction=c.id;
  if(!activity.submit(intent,now))return;
  logActivity("queued",intent);social.finishRemoteCommand(Applied);return;
 }
 if(c.op==AssetShow){remoteView.showAsset(Assets::records[c.payload[0]],c.duration,now);social.finishRemoteCommand(Applied);return;}
 if(remoteView.apply(c,now))social.finishRemoteCommand(Applied);
 else social.finishRemoteCommand(Unsupported);
}

// Arduino's rollback hook is only used in a core built with rollback support.
// Delay validation until the PIXEL services have had time to initialize.
#if defined(CONFIG_APP_ROLLBACK_ENABLE)
extern "C" bool verifyRollbackLater(){return true;}
#endif
bool otaStartupOK=false;uint32_t otaStartupAt=0;
void setup(){
 Serial.begin(115200);
 Serial.printf("[PIXEL] v%s | Protocol: %u | OLED: %s\n",Firmware::version,(unsigned)Protocol::version,DisplayLayout::adaptive?"monochrome adaptive":"yellow-blue fixed");
 Power::begin();randomSeed(esp_random());
 const bool profileOK=Profile::begin();if(!profileOK)Serial.println("Personality init failed; using default");
 Assets::begin();
 Screen::begin();
 uint32_t now=millis();
 layout.begin(now);animation.begin(now);behavior.profileChanged(now);app.begin(now);activityScheduler.begin(now);
 const bool radioOK=social.begin();if(!radioOK)Serial.println("Radio init failed");
 otaStartupOK=profileOK&&Assets::ready&&radioOK&&social.otaReady();otaStartupAt=millis();
 Serial.printf("[OTA] %s\n",PixelOTA::imageMarker);
}
void loop(){
 uint32_t now=millis();
 Power::sample(now);
 remoteView.update(now);collectiveView.update(now);social.pollRemote(now);
#if defined(CONFIG_APP_ROLLBACK_ENABLE)
 static bool checked=false;
 if(!checked&&now-otaStartupAt>=15000){
  checked=true;esp_ota_img_states_t state;
  if(esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY){
   if(otaStartupOK)esp_ota_mark_app_valid_cancel_rollback();
   else esp_ota_mark_app_invalid_rollback_and_reboot();
  }
 }
#endif
 if(social.otaBusy()){
  activity.preemptForCollective();behavior.preemptForCollective(now);app.preemptForCollective(now);remoteView.clear();collectiveView.clear();
  Power::updateRGB(now);
  if(now-lastFrame>=250){
   lastFrame=now;auto& d=Screen::oled;d.clearBuffer();d.setFont(u8g2_font_5x7_tf);
   d.drawStr(12,25,social.otaPhase()==PixelOTA::Rebooting?"OTA: RESTART":social.otaPhase()==PixelOTA::Verified?"OTA: VERIFIED":"OTA: UPDATING");
   unsigned pct=social.otaPercent();d.drawFrame(9,33,110,10);if(pct)d.drawBox(11,35,106*pct/100,6);
   Screen::footer(social.id(),nullptr,social.count(),now);d.sendBuffer();
  }
  Power::idle();return;
 }
 reportActivity(activity.update(now,false)); // retire completed activities, expire requests
 // Continue scanning, heartbeats and in-flight transactions during activities.
 // Only new dialogue presentation/initiative waits for the local actor.
 const bool reserveNewTalk=(activity.queued()||social.remotePending())&&!social.reserved()&&!social.message(now);
 social.update(now,app.active||behavior.phrase!=nullptr||activity.running()||reserveNewTalk||remoteView.active(),behavior.mood);
 processRemote(now);
 if(social.collectiveBusy()){
  const auto interrupted=activity.preemptForCollective();
  logActivity("interrupted",interrupted.finished);logActivity("cancelled",interrupted.expired);
  behavior.preemptForCollective(now);app.preemptForCollective(now);remoteView.clear();
 }
 requestActivity(social.takeAgreement(),now);
 requestActivity(social.takeGroupActivity(),now); // local event from existing Answer/ACK
 if(social.message(now)&&social.messageToken()!=seenSocialToken){
  seenSocialToken=social.messageToken();
  // Invitation questions are NOT activities. Only greetings/farewells are immediate gestures.
  requestActivity({Action::socialGesture(social.messagePhrase(now)),Action::Origin::Greeting},now);
 }
 // Countdown preempts all local presentation and reserves the entire actor
 // until the collective action and its recovery have completed.
 requestActivity(social.takeCollectiveActivity(now,!app.active&&!behavior.phrase&&!activity.occupied()&&!remoteView.active()),now);
 RemoteWire::Command collectiveMessage{};
 if(social.takeCollectiveText(now,!app.active&&!behavior.phrase&&!activity.occupied()&&!remoteView.active(),collectiveMessage))collectiveView.apply(collectiveMessage,now);
 social.takeCollectiveAsset(now,!app.active&&!behavior.phrase&&!activity.occupied()&&!remoteView.active(),collectiveView);
 const bool phoneBusy=remoteView.active()||social.remotePending();
 bool wasActive=app.active;
 app.update(now,behavior.phrase!=nullptr||social.reserved()||social.message(now)!=nullptr||activity.occupied()||Profile::groupTestActive||phoneBusy);
 if(app.active&&!wasActive)Power::flash(10,7,0);
 Power::updateRGB(millis());
 behavior.update(now,app.active||social.reserved()||social.message(now)!=nullptr||activity.occupied()||Profile::groupTestActive||phoneBusy);
 // Local speech and reminders may request an activity, but do not own its state.
 if(behavior.phrase&&behavior.phraseToken!=seenLocalToken){
  seenLocalToken=behavior.phraseToken;
  requestActivity({Action::forPhrase(behavior.phraseId),Profile::actionPreview?Action::Origin::Preview:Action::Origin::Local},now);
 }
 if(app.active&&app.phraseToken!=seenAppToken){
  seenAppToken=app.phraseToken;
  requestActivity({Action::forPhrase(app.phraseId),Action::Origin::Reminder},now);
 }
 const bool socialBusy=social.reserved()||social.message(now)!=nullptr;
 const bool actorSocialBusy=social.dialogueOrGroupBusy()||social.message(now)!=nullptr;
 if(socialBusy||phoneBusy)activityScheduler.defer(now); // avoid an unrelated action immediately after a refusal
 const bool completelyIdle=!app.active&&!behavior.phrase&&!socialBusy&&!activity.occupied()&&!phoneBusy;
 requestActivity({activityScheduler.update(now,completelyIdle,behavior.mood),Action::Origin::Autonomous},now);
 bool allowStart=false;
 if(activity.queued()){
  if(social.collectiveBusy()&&activity.pending().origin!=Action::Origin::Collective)allowStart=false;
  else switch(activity.pending().origin){
   case Action::Origin::Dialogue:case Action::Origin::Greeting:case Action::Origin::Group:case Action::Origin::Collective:
    // Existing ACK retries are still allowed while the activity runs.
    allowStart=!app.active&&!behavior.phrase;break;
   case Action::Origin::Remote:
    allowStart=!app.active&&!behavior.phrase&&!actorSocialBusy&&!remoteView.active();break;
   case Action::Origin::Reminder:
    allowStart=!behavior.phrase&&!actorSocialBusy;break;
   case Action::Origin::Local:case Action::Origin::Preview:
    allowStart=!app.active&&!actorSocialBusy;break;
   case Action::Origin::Autonomous:
    allowStart=!app.active&&!behavior.phrase&&!actorSocialBusy&&behavior.mood!=Mood::Sleep;break;
  }
 }
 reportActivity(activity.update(now,allowStart));
 if((app.active||socialBusy||activity.running()||remoteView.active())&&behavior.mood==Mood::Sleep){
  behavior.profileChanged(now);
 }
 Power::report(now,social.count());
 const char* socialMessage=social.message(now);
 const char* appMessage=app.message();
 const char* groupTitle=social.groupTitle();
 const char* remoteText=collectiveView.active()?collectiveView.message():remoteView.message();
 const char* collectiveTitle=activity.running()?nullptr:social.collectiveTitle();
 const char* holiday=nullptr;
 if(activity.running()){
  const auto k=activity.current().kind;
  if(k==Action::Kind::Stretch&&!socialMessage&&!appMessage&&!behavior.phrase&&!remoteText){
   switch(Profile::language){
    case Language::Russian:holiday="Разминка";break;
    case Language::Spanish:holiday="Calentamiento";break;
    case Language::Kazakh:holiday="Жаттығу";break;
    default:holiday="Warm-up";break;
   }
  }
  if(k==Action::Kind::NewYear||k==Action::Kind::Christmas){
   const bool ny=k==Action::Kind::NewYear;
   switch(Profile::language){
    case Language::Russian:holiday=ny?"Новый год":"Рождество";break;
    case Language::Spanish:holiday=ny?"Año Nuevo":"Navidad";break;
    case Language::Kazakh:holiday=ny?"Жаңа жыл":"Рождество";break;
    default:holiday=ny?"New Year":"Christmas";break;
   }
  }
 }
 // The group title/content wins over any stale autonomous text. The PIN is
 // handled as a separate full display after the frame limiter.
 const char* title=social.collectiveBusy()?(holiday?holiday:(remoteText?remoteText:collectiveTitle)):
  (holiday?holiday:(appMessage?appMessage:(socialMessage?socialMessage:(groupTitle?groupTitle:(remoteText?remoteText:behavior.phrase)))));
 const bool hasTitle=title&&*title;
 // Activities without a title still use a compact, protected drawing area.
 // The recovery stage lets the face expand smoothly back to the idle layout.
 layout.update(now,hasTitle||activity.compact(now));
 const bool speaking=app.active||behavior.phrase!=nullptr||socialMessage!=nullptr||social.reserved()||activity.running()||remoteView.active();
 const Mood visibleMood=collectiveView.displayMood(remoteView.displayMood(behavior.mood));
 const bool sleeping=visibleMood==Mood::Sleep&&!activity.running();
 if(now-lastFrame<Power::frameInterval(speaking,sleeping)){Power::idle();return;}
 lastFrame=now;
 if(!sleeping)animation.update(now);
 auto& d=Screen::oled;
 static int lastContrast=-1;
 int contrast=Power::contrast(sleeping);
 if(contrast!=lastContrast){d.setContrast(contrast);lastContrast=contrast;}
 d.clearBuffer();
 if(const uint32_t pin=social.remotePinCode()){
  Screen::drawPairing(pin);Screen::footer(social.id(),nullptr,social.count(),now);
  d.sendBuffer();Power::idle();return;
 }
 const bool showTitle=hasTitle&&layout.titleReady();
 const char* peer=showTitle&&!holiday&&!social.collectiveBusy()&&!appMessage&&socialMessage?social.messagePeer(now):nullptr;
 int affinity=peer?social.messageAffinity(now):0;
 char activityPeer[AliasWire::maxName+3]{};
 bool groupIndicator=false;
 if(layout.titleReady()&&((social.groupBusy()&&!peer)||(activity.compact(now)&&activity.current().origin==Action::Origin::Group))){
  unsigned participants=social.groupBusy()?social.groupCount():activity.current().participants;
  if(participants)snprintf(activityPeer,sizeof(activityPeer),"G %u",participants);
  else snprintf(activityPeer,sizeof(activityPeer),"G ?");
  peer=activityPeer;groupIndicator=true;
 }
 if(!peer&&layout.titleReady()&&((showTitle&&title==collectiveTitle)||collectiveView.active()||(activity.compact(now)&&activity.current().origin==Action::Origin::Collective))){
  unsigned seconds=social.collectiveCountdown(now);
  if(showTitle&&title==collectiveTitle){
   if(seconds)snprintf(activityPeer,sizeof(activityPeer),"G %us",seconds);
   else snprintf(activityPeer,sizeof(activityPeer),"G WAIT");
  }else snprintf(activityPeer,sizeof(activityPeer),"G EVT");
  peer=activityPeer;groupIndicator=true;
 }
 // Keep the agreed peer visible after the speech has expired, using "="
 // (local activity following agreement, not a guarantee of synchronized time).
 if(!peer&&layout.titleReady()&&activity.compact(now)&&activity.current().origin==Action::Origin::Dialogue){
  const auto& intent=activity.current();
  social.formatPeer(activityPeer,sizeof(activityPeer),intent.peer,'=',now);
  peer=activityPeer;affinity=social.peerAffinity(intent.peer);
 }
 const auto geometry=layout.geometry();
 Screen::title(showTitle?title:nullptr,now,showTitle&&title==remoteText);
 d.setClipWindow(0,geometry.top(),DisplayLayout::width,geometry.bottom());
 const int faceY=sleeping?-5:-5+constrain(animation.y,-1,1);
 const auto frame=activity.frame(now);
 if(frame.kind!=Action::Kind::None&&layout.titleReady())
  Action::drawTo(d,frame,U8G2_DRAW_UPPER_LEFT|U8G2_DRAW_UPPER_RIGHT);
 else if(collectiveView.custom())CustomFace::draw(d,geometry,collectiveView.bitmap);
 else if(remoteView.custom())CustomFace::draw(d,geometry,remoteView.bitmap);
 else Face::draw(geometry,visibleMood,sleeping?0:animation.x,faceY,animation.openness,now,showTitle);
 d.setMaxClipWindow();
 if(peer&&!groupIndicator)Screen::relationship(affinity);
 Screen::footer(social.name(now),peer,social.count(),now);
 d.sendBuffer();
 Power::idle();
}
