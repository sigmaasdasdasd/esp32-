// SA-ADV | SA-ADV adapted for ESP32-WROOM-32 / ST7735.
#include "game.h"
#include "game_storage.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#if !defined(ARDUINO)
#include <cassert>
#include <cstdlib>
#endif
using std::min;
using std::max;
using std::clamp;
using u8=uint8_t;
using u16=uint16_t;
using u32=uint32_t;
alignas(4) u16 screen[135][240];
bool typeKey(int){return false;}
namespace {
#include "font.inc"
constexpr int W=160,H=90,S=48,N=18,M=16;
constexpr float pi=3.14159265f, focal=101.f;
constexpr int X=1800,Y=-2080;
constexpr int stride=20480, maxFaces=(stride-8-S*S)/18, cachedFaces=160;
struct Face {int8_t pos[3][5];u8 tex;u16 color;};
struct Cell {u32 id,n;u8 ground[S*S];Face face[cachedFaces];};
static_assert(sizeof(Face)==18);
Cell cells[9]; Face faceScratch[maxFaces];
u16 depth[H][W],textures[256][64];
alignas(4) u8 cj[8192],sedan[20480],ped[4096],mapbits[216*192/4];
GameFile *city,*actors;
const char *fault;
bool loaded,driving,paused,won;
int lastCell=-1,lastPose=-1,lastPed=-1,stage,camMode,frames,fps;
unsigned previous;
float px,py,pz,yaw,speed,jump,vz,timeGame,phase,elapsed,fpsTime;
float carX,carY,carZ,heading;
float viewX,viewY,viewZ,cs,sn,horizon;
float ding,bump;
struct Point{float x,y;};
constexpr Point route[]={{2415,-1660},{2343,-1660},{2212,-1660},{2212,-1739},
                         {2343,-1739},{2343,-1660},{2494,-1660}};
constexpr int goals=sizeof route/sizeof route[0];
float sq(float x){return x*x;}
float range(float x,float y){return sq(px-x)+sq(py-y);}
u16 swap(u16 p){return (p>>8)|(p<<8);}
u16 rgb(int r,int g,int b){return ((r&248)<<8)|((g&252)<<3)|(b>>3);}
void box(int x,int y,int w,int h,u16 c){
    for(int j=max(y,0);j<min(y+h,135);j++)
        for(int i=max(x,0);i<min(x+w,240);i++)screen[j][i]=swap(c);
}
void label(int x,int y,const char* s,u16 c,int zoom=1){
    for(;*s;s++,x+=6*zoom){
        const char* p=strchr(alphabet,*s);
        if(!p)continue;
        for(int i=0;i<5;i++)for(int j=0;j<7;j++)
            if(letters[p-alphabet][i]&(1<<j))box(x+i*zoom,y+j*zoom,zoom,zoom,c);
    }
}
constexpr u16 black=0x1084,white=0xfffd,gold=0xfda8,green=0x572e;
void text(int x,int y,const char* s,u16 c=white,int z=1){
    label(x+1,y+1,s,0,z);label(x,y,s,c,z);
}
void number(int x,int y,int n,int count,u16 c=white){
    char tmp[9]={};n=max(0,n);
    for(int i=count;i>0;i--){tmp[i-1]=char('0'+n%10);n/=10;}
    text(x,y,tmp,c);
}
bool readAt(GameFile* f,int offset,void* dest,size_t n){return gameReadAt(f,(uint32_t)offset,dest,n);}
GameFile* openFile(const char* name){return gameOpenFile(name);}
Cell& cell(int x,int y){return cells[(y%3)*3+x%3];}
bool stream(){
    int i=int(px-X)/S,j=int(py-Y)/S;
    if(lastCell==i+N*j)return true;
    if(i<1||j<1||i>=N-1||j>=M-1)return false;
    for(int y=j-1;y<=j+1;y++)for(int x=i-1;x<=i+1;x++){
        auto& b=cell(x,y);unsigned id=y*N+x;
        if(b.id==id)continue;
        if(!readAt(city,33280+stride*id,&b,sizeof b)||b.id!=id||b.n>maxFaces)return false;
    }
    lastCell=i+N*j;
    return true;
}
float ground(float x,float y){
    int i=int(x-X),j=int(y-Y);
    if(i<S||j<S||i>=(N-1)*S||j>=(M-1)*S)return -100;
    Cell& c=cell(i/S,j/S);
    int h=c.ground[(j%S)*S+i%S];
    return h && c.id==unsigned(i/S+j/S*N)?h*.25f-8:-100;
}
void restart(){
    px=2495;py=-1660;yaw=-pi*.5f;carX=2491.8f;carY=-1662.5f;heading=yaw;
    speed=jump=vz=phase=elapsed=0;stage=camMode=0;
    won=driving=paused=false;
    if(!stream())fault="CITY READ";
    pz=ground(px,py);carZ=ground(carX,carY);
    if(pz<0||carZ<0)fault="SPAWN DATA";
}
void init(){
    loaded=true;
    for(auto& c:cells)c.id=~0u;
    city=openFile("city.bin");
    actors=openFile("actors.bin");
    int head[7];
    if(!readAt(city,0,head,sizeof head)||memcmp(head,"SA01",4)||head[1]!=X||head[2]!=Y||
       head[3]!=N||head[4]!=M||head[5]!=S||head[6]!=stride||
       !readAt(city,512,textures,sizeof textures)){fault="CITY.BIN";return;}
    if(!readAt(actors,0,sedan,sizeof sedan)){fault="ACTORS.BIN";return;}
    GameFile* radar=openFile("radar.bin");
    if(!readAt(radar,0,screen,216*192)){fault="RADAR.BIN";return;}
    gameCloseFile(radar);
    auto b=reinterpret_cast<u8*>(screen);
    for(int i=0;i<int(sizeof mapbits);i++)
        mapbits[i]=b[4*i]|b[4*i+1]<<2|b[4*i+2]<<4|b[4*i+3]<<6;
    restart();
}

// Camera-space coordinates are clipped before projection, including the road
// under the player. Screen memory after the 160x90 world holds actor vertices.
struct Vertex {float x,y,z,u,v;};
struct Edge {
    float x,d,u,v;
    void add(Edge b){x+=b.x;d+=b.d;u+=b.u;v+=b.v;}
};
static_assert(1200*sizeof(Vertex)+W*H*2<=sizeof screen);
u16* pixels(){return reinterpret_cast<u16*>(screen);}
Vertex camera(float x,float y,float z,float u=0,float v=0){
    x-=viewX;y-=viewY;
    return {cs*x-sn*y,viewZ-z,sn*x+cs*y,u,v};
}
Vertex project(Vertex a){
    float k=focal/a.z;
    return {80+a.x*k,horizon+a.y*k,160*k,a.u*k,a.v*k};
}
Edge slope(Vertex a,Vertex b){
    float r=1.f/max(.0001f,b.y-a.y);
    return {(b.x-a.x)*r,(b.z-a.z)*r,(b.u-a.u)*r,(b.v-a.v)*r};
}
Edge edge(Vertex a,Edge d,float y){
    float t=y-a.y;
    return {a.x+t*d.x,a.z+t*d.d,a.u+t*d.u,a.v+t*d.v};
}
u16 blend(u16 a,u16 b,unsigned t){
    unsigned x=(a|(unsigned(a)<<16))&0x07e0f81f;
    unsigned y=(b|(unsigned(b)<<16))&0x07e0f81f;
    unsigned z=(x+(((y-x)*t)>>5))&0x07e0f81f;
    return u16(z|z>>16);
}
void raster(Vertex a,Vertex b,Vertex c,int tex,u16 color){
    if(a.y>b.y)std::swap(a,b);
    if(b.y>c.y)std::swap(b,c);
    if(a.y>b.y)std::swap(a,b);
    if(c.y<=0||a.y>=H||c.y-a.y<.3f)return;
    Edge along=slope(a,c);
    for(int half=0;half<2;half++){
        Vertex p=half?b:a,q=half?c:b;
        int top=max(0,int(ceilf(p.y))),end=min(H,int(ceilf(q.y)));
        if(top>=end)continue;
        auto step=slope(p,q);
        Edge l=edge(a,along,float(top)),r=edge(p,step,float(top));
        for(int y=top;y<end;y++,l.add(along),r.add(step)){
            auto left=l,right=r;
            if(left.x>right.x)std::swap(left,right);
            int x=max(0,int(ceilf(left.x))),last=min(W,int(ceilf(right.x)));
            if(x>=last)continue;
            float inv=1.f/max(.001f,right.x-left.x);
            float dd=(right.d-left.d)*inv,du=(right.u-left.u)*inv,dv=(right.v-left.v)*inv;
            float d=left.d+dd*(x-left.x),u=left.u+du*(x-left.x),v=left.v+dv*(x-left.x);
            for(;x<last;x++,d+=dd,u+=du,v+=dv){
                if(d<=depth[y][x]||d<216)continue;
                u16 col=color;
                if(tex){
                    float k=160.f/d;
                    col=textures[tex][(int(v*k+256)&7)*8+(int(u*k+256)&7)];
                    if(!col)continue;
                    if(color<248)col=blend(col,0,(256-color)>>3);
                }
                if(d<475)col=blend(col,0xcf3e,min(32,(475-int(d))/8));
                depth[y][x]=u16(d);
                pixels()[y*W+x]=col;
            }
        }
    }
}
void triangle(Vertex a,Vertex b,Vertex c,int texture,u16 color){
    constexpr float near=.40f;
    if((a.z<near&&b.z<near&&c.z<near)||
       (a.z>75&&b.z>75&&c.z>75)||
       (a.x>.8f*a.z&&b.x>.8f*b.z&&c.x>.8f*c.z)||
       (a.x<-.8f*a.z&&b.x<-.8f*b.z&&c.x<-.8f*c.z))return;
    if(a.z>=near&&b.z>=near&&c.z>=near){
        raster(project(a),project(b),project(c),texture,color);return;
    }
    Vertex out[4],prev=c;
    int n=0;
    for(auto v:{a,b,c}){
        if((v.z>=near)!=(prev.z>=near)){
            float k=(near-prev.z)/(v.z-prev.z);
            out[n++]=project({prev.x+(v.x-prev.x)*k,prev.y+(v.y-prev.y)*k,near,
                              prev.u+(v.u-prev.u)*k,prev.v+(v.v-prev.v)*k});
        }
        if(v.z>=near)out[n++]=project(v);
        prev=v;
    }
    for(int j=2;j<n;j++)raster(out[0],out[j-1],out[j],texture,color);
}
void buildings(){
 for(const auto& block:cells){
  if(block.id==~0u||block.id>=unsigned(N*M))continue;
  int id=int(block.id); float cx=X+S*(id%N)+24,cy=Y+S*(id/N)+24;
  auto center=camera(cx,cy,0);
  if(center.z< -46||fabsf(center.x)>.8f*center.z+59)continue;
  const Face* faces=block.face;
  if(block.n>cachedFaces){
   int offset=33280+stride*id+8+S*S;
   if(!readAt(city,offset,faceScratch,block.n*sizeof(Face))){fault="FACE READ";return;}
   faces=faceScratch;
  }
  for(unsigned j=0;j<block.n;j++){
   const auto& f=faces[j]; Vertex v[3];
   for(int k=0;k<3;k++){auto p=f.pos[k];v[k]=camera(cx+p[0]*.25f,cy+p[1]*.25f,24+p[2]*.25f,p[3],p[4]);}
   triangle(v[0],v[1],v[2],f.tex,f.color);
  }
 }
}
void model(u8* data,int bytes,float x,float y,float z,float angle){
    auto buf=reinterpret_cast<const u16*>(data);
    int nv=buf[0],nf=buf[1];
    if(!nv||!nf||nv>1200||4+6*nv+8*nf>bytes){fault="MESH SIZE";return;}
    auto v=reinterpret_cast<Vertex*>(screen[60]);
    auto p=reinterpret_cast<const int16_t*>(buf+2);
    float c=cosf(angle)/2048.f,s=sinf(angle)/2048.f;
    for(int i=0;i<nv;i++,p+=3)
        v[i]=camera(x+p[0]*c+p[1]*s,y-p[0]*s+p[1]*c,z+p[2]/2048.f);
    auto t=buf+2+3*nv;
    for(int i=0;i<nf;i++,t+=4){
        if(t[0]>=nv||t[1]>=nv||t[2]>=nv){fault="MESH INDEX";return;}
        triangle(v[t[0]],v[t[1]],v[t[2]],0,t[3]);
    }
}
void shadow(float x,float y,float z,float radius){
    auto p=camera(x,y,z+.09f);
    if(p.z<1)return;
    auto a=project(p);
    float r=focal*radius/p.z;
    for(int j=max(0,int(a.y-r*.35f));j<min(H,int(a.y+r*.35f)+1);j++)
        for(int i=max(0,int(a.x-r));i<min(W,int(a.x+r)+1);i++)
            if(sq(i-a.x)+sq((j-a.y)*3)<r*r&&depth[j][i]<a.z*1.35f)
                pixels()[j*W+i]=blend(pixels()[j*W+i],0,15);
}
void characters(){
    if(range(carX,carY)<sq(52)){
        shadow(carX,carY,carZ,1.8f);
        model(sedan,sizeof sedan,carX,carY,carZ+.1f,heading);
    }
    for(int k=0;k<3;k++){
        float cycle=fmodf(timeGame*1.3f+17*k,110.f);
        float x=2451+min(cycle,110-cycle),y=k==1?-1670:-1652;
        auto v=camera(x,y,0);
        if(v.z<1||v.z>36||fabsf(v.x)>.81f*v.z+1)continue;
        float h=ground(x,y);
        if(h<0||h>15)continue;
        int id=k*8+(int(timeGame*8)&7);
        if(lastPed!=id){
            if(!readAt(actors,20480+8192*28+4096*id,ped,sizeof ped)){fault="PED READ";return;}
            lastPed=id;
        }
        shadow(x,y,h,.45f);
        model(ped,sizeof ped,x,y,h+.06f,cycle<55?pi*.5f:-pi*.5f);
    }
    if(!driving){
        int pose=fabsf(speed)<.1f?int(timeGame*3)%4:(fabsf(speed)>3?16:4)+int(phase)%12;
        if(lastPose!=pose){
            if(!readAt(actors,20480+pose*8192,cj,sizeof cj)){fault="CJ READ";return;}
            lastPose=pose;
        }
        shadow(px,py,pz,.52f);
        model(cj,sizeof cj,px,py,pz+.06f+jump,yaw);
    }
}
void checkpoint(){
    if(!driving||won)return;
    const Point q=route[stage];
    if(range(q.x,q.y)>sq(60))return;
    float z=ground(q.x,q.y);
    if(z<0)return;
    // Narrow upright gate posts across the approach direction.
    bool north=stage==3||stage==5;
    for(int side:{-1,1}){
        float x=q.x+(north?5*side:0),y=q.y+(north?0:5*side);
        for(int i=0;i<5;i++){
            float h=z+i*.63f;
            auto a=camera(x-cs*.23f,y+sn*.23f,h),b=camera(x+cs*.23f,y-sn*.23f,h);
            auto c=a,d=b;
            c.y-=.63f;d.y-=.63f;
            triangle(a,b,c,0,i%2?white:gold);triangle(c,b,d,0,i%2?white:gold);
        }
    }
}
void drawWorld(unsigned keys){
    float angle=yaw+((keys&LookLeft)?-1.42f:(keys&LookRight)?1.42f:0);
    cs=cosf(angle);sn=sinf(angle);
    float back=(driving?9.5f:4.1f)+camMode*2.6f;
    viewZ=pz+(driving?3.40f:2.28f)+camMode*1.7f+jump*.35f;
    horizon=29-camMode*6;
    viewX=px-back*sn;viewY=py-back*cs;
    memset(depth,0,sizeof depth);
    for(int y=0;y<H;y++){
        int t=min(32,y*32/int(horizon));
        u16 c=y<horizon?blend(0x349e,0xff38,t):blend(0xcedb,0x844e,min(32,y-17));
        std::fill_n(pixels()+y*W,W,c);
    }
    buildings();
    checkpoint();
    characters();
    for(int y=134;y>=0;y--)for(int x=239;x>=0;x--)
        screen[y][x]=swap(pixels()[y*2/3*W+x*2/3]);
}
void radar(bool full){
    int radius=full?59:19,cx=full?72:24,cy=full?67:110;
    float size=full?7.5f:3.5f;
    float centerX=full?X+432:px,centerY=full?Y+384:py;
    for(int j=-radius;j<=radius;j++)for(int i=-radius;i<=radius;i++){
        int r=i*i+j*j;
        if(!full&&r>radius*radius)continue;
        int x=int((centerX-X+i*size)*.25f),y=int((centerY-Y-j*size)*.25f);
        int k=y*216+x;
        int tile=unsigned(x)<216&&unsigned(y)<192?(mapbits[k>>2]>>((k&3)*2))&3:0;
        u16 c=tile==2?0xded7:tile==1?0x43ec:0x2127;
        if(!full&&r>sq(radius-2))c=0;
        screen[cy+j][cx+i]=swap(c);
    }
    auto dot=[&](float x,float y,u16 c,int s){
        float dx=(x-centerX)/size,dy=(centerY-y)/size;
        float len=sqrtf(dx*dx+dy*dy);
        if(!full&&len>radius-3){dx*=float(radius-3)/len;dy*=float(radius-3)/len;}
        box(cx+int(dx)-s-1,cy+int(dy)-s-1,s*2+3,s*2+3,0);
        box(cx+int(dx)-s,cy+int(dy)-s,s*2+1,s*2+1,c);
    };
    if(!driving)dot(carX,carY,0x67ff,1);
    if(stage<goals)dot(route[stage].x,route[stage].y,gold,2);
    dot(px,py,white,1);
    for(int i=2;i<=5;i++)
        box(cx+int((px-centerX)/size+i*sinf(yaw)),cy+int((centerY-py)/size-i*cosf(yaw)),2,2,white);
}
void hud(){
    radar(false);
    text(6,5,px>2440&&py< -1625&&py> -1715?"GROVE STREET":"LOS SANTOS",gold);
#ifdef SA_WITH_AUDIO
    if(fps){text(183,5,"FPS");number(205,5,fps,2);}
#endif
    if(driving){
        number(183,120,int(fabsf(speed)*3.6f),3);text(204,120,"KM/H",green);
    }else if(range(carX,carY)<sq(6)){
        text(142,120,"OK ENTER CAR",green);
    }else text(159,120,"UP RUN");
    if(won){
        text(65,41,"RUN CLEAR",green,2);
        number(88,62,int(elapsed),3);text(111,62,"SECONDS");
        text(77,75,"R  NEW RUN");
    }else if(driving||stage){
        Point q=route[stage];float d=sqrtf(range(q.x,q.y));
        text(6,17,"GATE");number(36,17,stage+1,1,gold);text(43,17,"/7");
        number(7,28,int(elapsed),3);text(26,28,"S");
        auto t=camera(q.x,q.y,pz+2);
        int x=t.z>1?clamp(int(120+150*t.x/t.z),16,220):t.x<0?16:220;
        for(int i=0;i<7;i++)box(x-6+i,27+i,13-2*i,1,gold);
        number(x-12,17,int(d),3);text(x+7,17,"M",gold);
    }
    if(paused){
        box(6,4,228,127,black);radar(true);
        text(140,12,"EAST LS",gold);
        text(140,27,"UP/DN MOVE");text(140,39,"JOY TURN");
        text(140,51,"OK  CAR");text(140,63,"BACK MAP");
        text(140,75,"SW JUMP");text(140,87,"UP+DN RESET");
        text(140,99,"BACK RESUME");text(140,115,"SA-ADV 01",green);
    }
}
bool move(float x,float y){
    float h=ground(x,y);
    if(fabsf(h-pz)>(driving?.8f:1.f+jump))return false;
    if(driving){
        float si=sinf(yaw),co=cosf(yaw),sgn=speed>=0?1.f:-1.f;
        for(float w:{-.86f,.86f}){
            if(fabsf(ground(x+si*sgn*2+w*co,y+co*sgn*2-w*si)-h)>1)return false;
        }
    }
    px=x;py=y;pz=h;
    if(!stream())fault="SECTOR READ";
    return true;
}
void physics(unsigned keys,unsigned tap,float dt){
    if(tap&Use){
        if(!driving&&range(carX,carY)<36){
            driving=true;px=carX;py=carY;pz=carZ;yaw=heading;speed=jump=vz=0;
        }else if(driving){
            driving=false;
            for(float side:{-1.8f,1.8f})
                if(move(px+side*cosf(yaw),py-side*sinf(yaw))){speed=0;break;}
            if(px==carX&&py==carY)driving=true;
        }
    }
    if(tap&CameraKey)camMode^=1;
    if(!driving&&(tap&Jump)&&jump==0)vz=5;
    float steer=!!(keys&Right)-!!(keys&Left),gas=!!(keys&Gas)-!!(keys&Brake);
    if(driving){
        if(keys&Hand)speed*=max(0.f,1-5*dt);
        else if(gas)speed+=gas*(gas*speed<0?18:8)*dt;
        else speed*=max(0.f,1-.6f*dt);
        speed=clamp(speed,-9.f,28.f);
        yaw+=steer*clamp(speed*.36f,-1.7f,1.7f)*dt;
    }else{
        yaw+=steer*2.1f*dt;
        speed=gas*((keys&Hand)?5.6f:2.3f);
        phase+=fabsf(speed)*dt*5;
        vz-=12*dt;jump=max(0.f,jump+dt*vz);
        if(jump==0)vz=0;
    }
    float delta=speed*dt;
    int steps=1+int(fabsf(delta)*3.f);
    for(int i=0;i<steps&&speed!=0;i++)
        if(!move(px+sinf(yaw)*delta/steps,py+cosf(yaw)*delta/steps)){
            if(driving&&fabsf(speed)>4)bump=.14f;
            speed=0;break;
        }
    if(driving){
        carX=px;carY=py;carZ=pz;heading=yaw;
        if(!won&&range(route[stage].x,route[stage].y)<100){
            ding=.24f;won=++stage==goals;
        }
    }
    if((driving||stage)&&!won)elapsed+=dt;
}
#ifdef SA_WITH_AUDIO
void audio(unsigned keys,float dt){
    static int16_t samples[2*1280];
    static unsigned motor,tone,noise=17;
    int n=clamp(int(dt*16000),160,1280);
    for(int i=0;i<n;i++){
        motor+=unsigned(220+fabsf(speed)*27);
        int value=driving?int((motor>>5)&2047)-1024:0;
        tone+=ding>0?3400:1740;
        if(ding>0||(driving&&(keys&Horn)))value+=((tone&32768)?1800:-1800);
        if(bump>0){noise=1664525*noise+1013904223;value+=int(noise>>20)-2048;}
        samples[i*2]=samples[i*2+1]=value;
    }
    effectSamples(samples,n);
    ding-=dt;bump-=dt;
}
#endif
}
void bootError(const char* reason){
    box(0,0,240,135,black);text(15,35,"SA-ADV",gold,2);text(15,68,reason);text(15,90,"CHECK GAMES/SA");
}
void loading(int){
    box(0,0,240,135,black);text(17,44,"SAN ANDREAS",green,2);text(18,76,"LOADING  /  GROVE STREET");
}
const char* gameStatus(){return fault?fault:driving?"DRIVE":"WALK";}
void tick(unsigned keys,float dt){
    if(!loaded)init();
    if(fault){bootError(fault);return;}
    unsigned tap=keys&~previous;previous=keys;
    fpsTime+=dt;frames++;
    if(fpsTime>=1){fps=int(frames/fpsTime+.5f);fpsTime=0;frames=0;}
    dt=clamp(dt,.001f,.14f);
    if(tap&Reset)restart();
    if(tap&(Pause|Map))paused=!paused;
    if(!paused){timeGame+=dt;physics(keys,tap,dt);}
    drawWorld(keys);hud();
#ifdef SA_WITH_AUDIO
    audio(paused?0:keys,dt);
#endif
}
#if !defined(ARDUINO)
void capture(const char* name){
    char path[1024];snprintf(path,sizeof path,"%s/opencode/sa-adv-build/%s.rgb",getenv("TEMP"),name);
    FILE* f=fopen(path,"wb");assert(f);
    for(auto& row:screen)for(u16 color:row){u16 c=swap(color);fwrite(&c,2,1,f);}
    fclose(f);
}
int main(){
    tick(0,.05f);
    if(fault){puts(fault);return 1;}
    int coverage=0;
    for(auto& row:depth)for(auto d:row)coverage+=d!=0;
    printf("Depth coverage: %d / %d\n",coverage,W*H);
    assert(coverage>W*H/2);
    capture("grove");
    tick(Map,.05f);capture("map");tick(0,.05f);tick(Pause,.05f);
    tick(Use,.05f);assert(driving);capture("greenwood");
    for(int i=0;i<105;i++){
        tick(Gas,.06f);assert(!fault);
        if(i==52)capture("road");
    }
    printf("drive %.2f %.2f stage %d\n",px,py,stage);
    assert(stage>=1&&px<2400);
    tick(Use,.05f);assert(!driving);
    tick(Reset,.05f);assert(stage==0&&!driving);
    for(int i=0;i<15;i++)tick(Left,.05f);
    capture("home");
    for(int i=0;i<15;i++)tick(Gas|Hand,.06f);
    assert(!fault&&py< -1663);
    tick(Reset,.05f);tick(Use,.05f);
    // Follow every turn using only steering and throttle, including cell crossings.
    for(int i=0;i<1600&&!won;i++){
        Point q=route[stage];
        float target=atan2f(q.x-px,q.y-py);
        float err=remainderf(target-yaw,2*pi);
        unsigned command=speed<10?Gas:0;
        if(fabsf(err)>.052f)command|=err>0?Right:Left;
        tick(command,.06f);
        if(fault||speed==0){
            printf("Blocked at %.2f %.2f gate %d\n",px,py,stage+1);
            return 2;
        }
    }
    printf("Completed %d gates in %.1f simulation seconds\n",stage,elapsed);
    assert(won);
    for(int j=1;j<M-1;j++)for(int i=1;i<N-1;i++){
        px=X+i*S+24;py=Y+j*S+24;assert(stream());
    }
    puts("PASS: street cache, driving, gate detection, exit, reset, running, route");
}
#endif
