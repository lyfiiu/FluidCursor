#include "motion_engine.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
using namespace fc;
int main() {
 int failures=0, cases=0;
 for(int hz:{60,144,240}) for(float dur:{60.f,100.f,185.f,400.f}) for(float speed:{450.f,850.f,1500.f}) for(float burst:{.035f,.07f,.4f}) {
  AppConfig cfg;cfg.ApplyPreset(ThemePreset::Skydive);cfg.morphStartSpeed=220;cfg.morphFullSpeed=1050;cfg.morphOutMs=30;cfg.trailDurationMs=dur;cfg.physicsMotionBlur=false;
  MotionEngine m;m.Reset(0,0,0,1);MotionSnapshot s;float x=0,prev=0,peak=0,cut=0;
  for(int f=1;f<=hz*2;f++) {
   const double t=double(f)/hz;
   if(t<=burst){x+=speed/hz;m.PushSample(x,0,t);}
   m.StepInto(t,1,cfg,true,CursorShape::Arrow,s);
   float a=s.trail.empty()?0:s.trail.front().alpha;
   peak=std::max(peak,a);if(prev>0&&a==0)cut=std::max(cut,prev);prev=a;
  }
  if(peak<.03f)continue; // No visually meaningful trail in this input.
  ++cases;
  const float tolerance=hz==60?.32f:hz==144?.15f:.09f;
  if(cut>std::max(.02f,peak*tolerance)||!s.trail.empty()||!s.isIdle){++failures;printf("FAIL %dHz %.0fms %.0f DIP/s %.0fms burst: last alpha %.3f of %.3f\n",hz,dur,speed,burst*1000,cut,peak);}
 }
 printf("Short-trail release: %d failures in %d visible cases\n",failures,cases);return failures?1:0;
}
