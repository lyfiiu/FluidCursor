#include "motion_engine.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace fc;
struct Result { std::vector<float> alphas,morph; int firstBelow=-1,lastVisible=-1,lastAny=-1; };
static Result Run(int hz,float high,float morphOut,float duration,bool physics=false) {
 AppConfig cfg;cfg.ApplyPreset(ThemePreset::Skydive);cfg.morphStartSpeed=220;cfg.morphFullSpeed=1050;
 cfg.morphOutMs=morphOut;cfg.trailDurationMs=duration;cfg.physicsMotionBlur=physics;
 MotionEngine m;m.Reset(0,0,0,1.0);MotionSnapshot s;float x=0;Result r;
 for(int f=1;f<=hz*3;f++){
  const double t=double(f)/hz;
  const float v=t<.30||t>1.0?100.f:high;
  x+=v/hz;m.PushSample(x,0,t);
  m.StepInto(t,1,cfg,true,CursorShape::Arrow,s);
  float a=0;for(auto& n:s.trail)a=std::max(a,n.alpha);
  r.alphas.push_back(a);r.morph.push_back(s.morph);
  if(t>1.0&&r.firstBelow<0&&s.speedDip<cfg.morphStartSpeed)r.firstBelow=f;
  if(r.firstBelow>=0){if(a>.05f)r.lastVisible=f;if(!s.trail.empty())r.lastAny=f;}
 }
 return r;
}
int main(){
 int errors=0;
 for(int hz:{60,144,240})for(float high:{550.f,1500.f})for(float duration:{185.f,400.f}){
  auto fast=Run(hz,high,30,duration), slow=Run(hz,high,135,duration),longer=Run(hz,high,300,duration);
  float diff=0,shapeDiff=0;
  for(size_t i=0;i<fast.alphas.size();++i){diff=std::max({diff,std::abs(fast.alphas[i]-slow.alphas[i]),std::abs(fast.alphas[i]-longer.alphas[i])});shapeDiff=std::max(shapeDiff,std::abs(fast.morph[i]-slow.morph[i]));}
  printf("%dHz %.0f dip/s duration %.0fms: trail difference %.5f, morph difference %.3f, visible after threshold %.1fms\n",hz,high,duration,diff,shapeDiff,fast.lastVisible>=fast.firstBelow?1000.*(fast.lastVisible-fast.firstBelow)/hz:0.);
  if(diff>1e-5f||shapeDiff<.05f)++errors;
  if(std::any_of(fast.alphas.begin(),fast.alphas.begin()+hz/4,[](float a){return a>0;}))++errors;
  if(fast.alphas.back()!=0 || slow.alphas.back()!=0)++errors;
  if(fast.lastAny>fast.firstBelow+int(std::ceil(duration*hz/1000.f)))++errors;
 }
 for(int hz:{60,144,240}){
  auto a=Run(hz,1500,30,185), b=Run(hz,1500,30,400);
  const int diff=b.lastVisible-a.lastVisible;
  printf("%dHz longer duration adds %.1fms visible trail\n",hz,1000.*diff/hz);
  if(diff<.03*hz)++errors;
 }
 // A renewed swipe during the release must not discard the still-live trail.
 // At rest every recorded point ages out after the configured duration.
 for(int hz:{60,144,240}) {
  AppConfig cfg;cfg.ApplyPreset(ThemePreset::Skydive);cfg.morphOutMs=30;cfg.trailDurationMs=185;
  MotionEngine m;m.Reset(0,0,0,1);MotionSnapshot snap;float x=0;
  bool seen=false;double lastMotion=0;
  for(int f=1;f<=hz*2;++f) {
   double t=double(f)/hz;float v=t<.5f||(.60f<=t&&t<.9f)?1500.f:t<.60f?100.f:0.f;
   if(v>0){x+=v/hz;m.PushSample(x,0,t);lastMotion=t;}
   m.StepInto(t,1,cfg,true,CursorShape::Arrow,snap);
   if(t>.4&&t<.5&&!snap.trail.empty())seen=true;
   if(t>.5&&t<.8&&snap.trail.empty())++errors;
   if(t>lastMotion+.185+1.0/hz&&v==0&&!snap.trail.empty())++errors;
  }
  if(!seen||!snap.isIdle)++errors;
 }
 // Disabling the trail explicitly must take effect in the same frame.
 AppConfig cfg;cfg.ApplyPreset(ThemePreset::Skydive);MotionEngine m;m.Reset(0,0,0,1);MotionSnapshot s;
 for(int i=1;i<=100;i++){m.PushSample(i*10,0,i*.007);m.StepInto(i*.007,1,cfg,true,CursorShape::Arrow,s);}
 if(s.trail.empty())++errors;
 cfg.enableTrail=false;m.PushSample(1010,0,.707);m.StepInto(.707,1,cfg,true,CursorShape::Arrow,s);if(!s.trail.empty())++errors;
 printf("Trail release %d failures\n",errors);return errors?1:0;
}
