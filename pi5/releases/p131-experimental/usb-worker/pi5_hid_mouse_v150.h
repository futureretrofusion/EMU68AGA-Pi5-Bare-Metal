/* Bounded HID relative mouse report descriptor decoder, freestanding.
 * Only Mouse application collections with relative X/Y qualify.
 * Reject unsupported descriptor stacks/overflows; never guess from report bytes.
 */
#ifndef PI5_HID_MOUSE_V150_H
#define PI5_HID_MOUSE_V150_H
#include <stdint.h>
typedef struct {uint16_t bit;uint8_t size;} hm_field;
typedef struct {uint8_t id,used;uint16_t bits;hm_field x,y,w,b[3];} hm_map;
typedef struct {hm_map m[8];uint8_t count,ids;} hm_desc;
static inline uint32_t hm_u(const uint8_t *p,unsigned n){
 uint32_t v=0;for(unsigned i=0;i<n;i++)v|=(uint32_t)p[i]<<(8*i);return v;
}
static inline void hm_clear(hm_desc *d){
 uint8_t *p=(uint8_t*)d;for(unsigned i=0;i<sizeof *d;i++)p[i]=0;
}
static inline int hm_parse(hm_desc *d,const uint8_t *p,unsigned len){
 hm_clear(d);
 uint32_t page=0,size=0,count=0,id=0,us[32],nu=0,min=0,max=0;
 unsigned range=0,depth=0,mouse=0,stack[16];
 /* Global push/pop (page, report size/count/id). */
 uint32_t gs[8][4];unsigned gd=0;
 for(unsigned k=0;k<len;){
  uint8_t t=p[k++];if(t==0xfe)return 0;
  unsigned n=t&3u;if(n==3)n=4;
  if(n>len-k)return 0;
  uint32_t v=hm_u(p+k,n);k+=n;
  unsigned ty=(t>>2)&3,tag=t>>4;
  if(ty==1){
   if(tag==0)page=v;
   else if(tag==7)size=v;
   else if(tag==8){if(!v||v>255)return 0;id=v;d->ids=1;}
   else if(tag==9)count=v;
   else if(tag==10){if(gd==8)return 0;gs[gd][0]=page;gs[gd][1]=size;gs[gd][2]=count;gs[gd++][3]=id;}
   else if(tag==11){if(!gd)return 0;--gd;page=gs[gd][0];size=gs[gd][1];count=gs[gd][2];id=gs[gd][3];}
  }else if(ty==2){
   uint32_t u=n==4?v:((page&65535u)<<16)|(v&65535u);
   if(tag==0){if(nu==32)return 0;us[nu++]=u;}
   else if(tag==1){min=u;range=1;}
   else if(tag==2){max=u;range|=2;}
  }else if(ty==0){
   if(tag==10){
    if(depth==16)return 0;
    stack[depth++]=mouse;
    if(v==1u)mouse=(nu&&us[0]==0x10002u);
   }else if(tag==12){if(!depth)return 0;mouse=stack[--depth];}
   else if(tag==8){
    if(!size||size>32||!count||count>512||size*count>512)return 0;
    unsigned j=0;while(j<d->count&&d->m[j].id!=id)j++;
    if(j==d->count){if(j==8)return 0;d->count++;d->m[j].id=(uint8_t)id;}
    hm_map *m=&d->m[j];if(m->bits+size*count>512)return 0;
    if(mouse&&(v&3u)==2u){
     for(unsigned i=0;i<count;i++){
      uint32_t u=i<nu?us[i]:((range==3&&max>=min&&i<=max-min)?min+i:0);
      hm_field *f=0;
      if((v&4u)&&size<=16){
       if(u==0x10030u)f=&m->x;
       if(u==0x10031u)f=&m->y;
       if(u==0x10038u)f=&m->w;
      }
      if(u>=0x90001u&&u<=0x90003u&&size==1)f=&m->b[u-0x90001u];
      if(f){f->bit=(uint16_t)(m->bits+i*size);f->size=(uint8_t)size;}
     }
    }
    m->bits+=(uint16_t)(size*count);
   }
   nu=range=0;min=max=0;
  }
 }
 if(depth||gd)return 0;
 unsigned valid=0;
 for(unsigned j=0;j<d->count;j++){
  hm_map *m=&d->m[j];
  m->used=(m->x.size&&m->y.size&&(!d->ids||m->id))?1:0;
  valid+=m->used;
 }
 return valid!=0;
}
static inline int hm_get(const uint8_t *p,hm_field f,int sign){
 uint32_t v=0;for(unsigned i=0;i<f.size;i++)
  v|=(uint32_t)((p[(f.bit+i)/8]>>((f.bit+i)%8))&1u)<<i;
 if(sign&&f.size&&(v&(1u<<(f.size-1))))return (int)v-(int)(1u<<f.size);
 return (int)v;
}
static inline int hm_decode(const hm_desc *d,const uint8_t *p,unsigned n,
 uint8_t *buttons,int *x,int *y,int *wheel){
 uint8_t id=0;if(d->ids){if(!n)return 0;id=*p++;n--;}
 for(unsigned i=0;i<d->count;i++){
  const hm_map *m=&d->m[i];
  if(!m->used||m->id!=id||n<(m->bits+7u)/8u)continue;
  *buttons=0;for(unsigned b=0;b<3;b++)if(hm_get(p,m->b[b],0))*buttons|=1u<<b;
  *x=hm_get(p,m->x,1);*y=hm_get(p,m->y,1);*wheel=hm_get(p,m->w,1);return 1;
 }
 return 0;
}
#endif
