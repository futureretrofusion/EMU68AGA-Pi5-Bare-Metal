#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "frf_pi5_p65_display_owner.h"
int main(void){
 frf_p65_owner_t sw={0};
 frf_p61_owner_t os={0};
 /* Kickstart pre-RTG; still renders native. */
 assert(frf_p65_choose(&sw,&os,0,0,0,0,0,1)==1);
 /* Desktop P96 real surface appears, takes HDMI. */
 assert(frf_p65_choose(&sw,&os,1,0,0,0,0,0)==0);
 frf_p61_commit_rtg(&os);
 /* Native bitplanes can be inactive on start of WHDLoad. */
 assert(frf_p65_choose(&sw,&os,1,0,0,0,0,0)==0);
 assert(frf_p65_choose(&sw,&os,1,0,0,1,1,0)==1);
 assert(sw.native_requests==1 && sw.blank_native_claims>=1);
 frf_p61_commit_native(&os);
 assert(frf_p65_choose(&sw,&os,1,0,0,1,1,0)==1);
 /* A complete blank game intro must not bounce to RTG. */
 assert(frf_p65_choose(&sw,&os,1,0,0,1,1,0)==1);
 /* RTG renderer becomes owner on explicit exit request. */
 assert(frf_p65_choose(&sw,&os,1,0,0,2,2,0)==0);
 frf_p61_commit_rtg(&os);
 assert(frf_p65_choose(&sw,&os,1,0,0,2,2,0)==0);
 /* During RTG re-init, wait until a valid P96 surface exists. */
 assert(frf_p65_choose(&sw,&os,0,0,0,2,2,0)==0);
 /* Repeated frame with same sequence must not invent a new claim. */
 assert(sw.rtg_requests==1 && sw.native_requests==1);
 /* Pi4 fallback still validates a real native picture when no tag. */
 memset(&sw,0,sizeof(sw));memset(&os,0,sizeof(os));
 frf_p61_commit_rtg(&os);
 assert(frf_p65_choose(&sw,&os,1,0,1,0,0,1)==0);
 assert(frf_p65_choose(&sw,&os,1,1,1,0,0,1)==1);
 /* SysInfo/P96 explicit switch still works through both edges. */
 memset(&sw,0,sizeof(sw));memset(&os,0,sizeof(os));
 frf_p61_commit_rtg(&os);
 assert(frf_p65_choose(&sw,&os,1,1,1,1,5,0)==1);
 assert(frf_p65_choose(&sw,&os,1,1,1,2,6,1)==0);
 puts("PASS P65: Pi4 fallbacks, WHDLoad black intro, RTG return, SysInfo and no stale switch reuse");
}
