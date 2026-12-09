#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/asset_manager.h>
#include <android/imagedecoder.h>
#include <android/bitmap.h>
#include <cstring>
#include <string>
#include <utility>
#include <cstdint>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cmath>
#include <vector>
#include <algorithm>
#include <ctime>
#include <chrono>
#include "player_asset_validation.h"

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR,"Maersel",__VA_ARGS__)
struct V3 { float x,y,z; };
// Forward declarations: scene helpers are used by the HUD and ruin builders before their definitions.
static void box(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b);
static void ball(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b);
static float yaw=0.0f, playerX=0.0f, playerZ=0.0f;
static bool touching=false; static float touchX=0,touchY=0,joyX=0,joyY=0;
static int screenW=1,screenH=1;
static EGLDisplay display=EGL_NO_DISPLAY; static EGLSurface surface=EGL_NO_SURFACE; static EGLContext context=EGL_NO_CONTEXT;
static GLuint program=0,vbo=0; static GLint aPos=-1,uMvp=-1,uColor=-1;
static AAssetManager* gAssets=nullptr;
static GLuint textureProgram=0, texWall=0, texGlass=0, texGround=0, texGrass=0, texHedge=0, texFlower=0, texDesert=0, texRock=0, texStone=0;
static GLint taPos=-1,taUv=-1,tuMvp=-1,tuSampler=-1;
static std::vector<float> cubeVerts, sphereVerts;
struct PlayerBone {
 int32_t parent=-1;
 uint32_t nodeId=0;
 float bindLocal[16]{};
 float inverseBind[16]{};
};
struct PlayerMesh {
 std::vector<float> positions, animatedPositions, uvs, weights;
 std::vector<uint8_t> boneIndices;
 std::vector<uint16_t> indices;
 float transform[16]{};
 GLuint texture=0;
};
struct PlayerAnimation {
 std::string name;
 float duration=0;
 uint32_t frameCount=0;
 std::vector<float> matrices;
};
static std::vector<PlayerBone> playerBones;
static std::vector<PlayerMesh> playerMeshes;
static std::vector<PlayerAnimation> playerAnimations;
static float avatarYaw=0.0f;
static std::string activeAnimation;
static float playerAnimTime=0.0f;

static void mul(const float*a,const float*b,float*r){for(int c=0;c<4;c++)for(int row=0;row<4;row++){r[c*4+row]=0;for(int k=0;k<4;k++)r[c*4+row]+=a[k*4+row]*b[c*4+k];}}
static void identity(float*m){for(int i=0;i<16;i++)m[i]=(i%5==0)?1.f:0.f;}
static void translate(float*m,float x,float y,float z){identity(m);m[12]=x;m[13]=y;m[14]=z;}
static void scale(float*m,float x,float y,float z){identity(m);m[0]=x;m[5]=y;m[10]=z;}
static void model(float*x,float y,float z,float sx,float sy,float sz,float*out){float t[16],s[16];translate(t,*x,y,z);scale(s,sx,sy,sz);mul(t,s,out);}
static void perspective(float*m,float fovy,float aspect,float n,float f){for(int i=0;i<16;i++)m[i]=0;float q=1.f/tanf(fovy*.5f);m[0]=q/aspect;m[5]=q;m[10]=(f+n)/(n-f);m[11]=-1;m[14]=(2*f*n)/(n-f);}
static void lookAt(float*m,V3 eye,V3 center,V3 up){V3 f{center.x-eye.x,center.y-eye.y,center.z-eye.z};float fl=sqrtf(f.x*f.x+f.y*f.y+f.z*f.z);f={f.x/fl,f.y/fl,f.z/fl};V3 s{f.y*up.z-f.z*up.y,f.z*up.x-f.x*up.z,f.x*up.y-f.y*up.x};float sl=sqrtf(s.x*s.x+s.y*s.y+s.z*s.z);s={s.x/sl,s.y/sl,s.z/sl};V3 u{s.y*f.z-s.z*f.y,s.z*f.x-s.x*f.z,s.x*f.y-s.y*f.x};identity(m);m[0]=s.x;m[4]=s.y;m[8]=s.z;m[1]=u.x;m[5]=u.y;m[9]=u.z;m[2]=-f.x;m[6]=-f.y;m[10]=-f.z;m[12]=-(s.x*eye.x+s.y*eye.y+s.z*eye.z);m[13]=-(u.x*eye.x+u.y*eye.y+u.z*eye.z);m[14]=f.x*eye.x+f.y*eye.y+f.z*eye.z;}
static GLuint shader(GLenum type,const char*src){GLuint s=glCreateShader(type);glShaderSource(s,1,&src,nullptr);glCompileShader(s);GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);if(!ok){char log[512];glGetShaderInfoLog(s,512,nullptr,log);LOGE("shader: %s",log);}return s;}
static GLuint loadAssetTexture(const char* path){
 if(!gAssets) return 0;
 AAsset* asset=AAssetManager_open(gAssets,path,AASSET_MODE_BUFFER);
 if(!asset) { LOGE("texture missing: %s",path); return 0; }
 AImageDecoder* decoder=nullptr;
 int status=AImageDecoder_createFromAAsset(asset,&decoder);
 if(status!=ANDROID_IMAGE_DECODER_SUCCESS){LOGE("texture decoder init failed: %s (%d)",path,status);AAsset_close(asset);return 0;}
 AImageDecoder_setAndroidBitmapFormat(decoder,ANDROID_BITMAP_FORMAT_RGBA_8888);
 const AImageDecoderHeaderInfo* info=AImageDecoder_getHeaderInfo(decoder);
 const int width=AImageDecoderHeaderInfo_getWidth(info);
 const int height=AImageDecoderHeaderInfo_getHeight(info);
 const size_t stride=AImageDecoder_getMinimumStride(decoder);
 const size_t size=stride*(size_t)height;
 std::vector<unsigned char> decoded(size);
 status=AImageDecoder_decodeImage(decoder,decoded.data(),stride,size);
 AImageDecoder_delete(decoder);AAsset_close(asset);
 if(status!=ANDROID_IMAGE_DECODER_SUCCESS || width<=0 || height<=0){LOGE("texture decode failed: %s (%d)",path,status);return 0;}
 std::vector<unsigned char> packed((size_t)width*(size_t)height*4);
 for(int y=0;y<height;y++) std::memcpy(packed.data()+(size_t)y*width*4,decoded.data()+(size_t)y*stride,(size_t)width*4);
 GLuint texture=0; glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
 glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
 glPixelStorei(GL_UNPACK_ALIGNMENT,1);
 glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,packed.data());
 return texture;
}
static bool initTextureRenderer(){
 const char* vs="attribute vec3 aPos; attribute vec2 aUv; uniform mat4 uMvp; varying vec2 vUv; void main(){vUv=aUv;gl_Position=uMvp*vec4(aPos,1.0);}";
 const char* fs="precision mediump float; varying vec2 vUv; uniform sampler2D uTexture; void main(){gl_FragColor=texture2D(uTexture,vUv);}";
 GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);
 textureProgram=glCreateProgram();glAttachShader(textureProgram,v);glAttachShader(textureProgram,f);glLinkProgram(textureProgram);
 GLint ok=0;glGetProgramiv(textureProgram,GL_LINK_STATUS,&ok);if(!ok){LOGE("texture shader link failed");return false;}
 taPos=glGetAttribLocation(textureProgram,"aPos");taUv=glGetAttribLocation(textureProgram,"aUv");
 tuMvp=glGetUniformLocation(textureProgram,"uMvp");tuSampler=glGetUniformLocation(textureProgram,"uTexture");
 // Original GTA SA desert textures sourced from Prineside DevTools (attribution in ASSET_SOURCES.md).
 texDesert=loadAssetTexture("textures/gta_sa/des_dirt1.png");
 texRock=loadAssetTexture("textures/gta_sa/rocktbrn128.png");
 texStone=loadAssetTexture("textures/gta_sa/desertstones256.png");
 LOGE("GTA SA desert textures loaded dirt=%u rock=%u stone=%u",texDesert,texRock,texStone);
 return true;
}
static void texturedQuad(const float* vp,GLuint texture,const float* vertices){
 if(!texture)return;
 float mvp[16];for(int i=0;i<16;i++)mvp[i]=vp[i];
 glUseProgram(textureProgram);glUniformMatrix4fv(tuMvp,1,GL_FALSE,mvp);
 glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);glUniform1i(tuSampler,0);
 glBindBuffer(GL_ARRAY_BUFFER,0);
 glEnableVertexAttribArray(taPos);glEnableVertexAttribArray(taUv);
 glVertexAttribPointer(taPos,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices);
 glVertexAttribPointer(taUv,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices+3);
 glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
 glDrawArrays(GL_TRIANGLES,0,6);
 glDisable(GL_BLEND);
 glDisableVertexAttribArray(taPos);glDisableVertexAttribArray(taUv);
 glUseProgram(program);
}
static void texturedGround(const float* vp,GLuint texture,float x0,float z0,float x1,float z1,float y){
 const float u=(x1-x0)*.35f,v=(z1-z0)*.35f;
 const float q[]={x0,y,z0,0,0, x1,y,z0,u,0, x1,y,z1,u,v, x0,y,z0,0,0, x1,y,z1,u,v, x0,y,z1,0,v};
 texturedQuad(vp,texture,q);
}
static void texturedWall(const float* vp,GLuint texture,float x0,float y0,float x1,float y1,float z){
 const float q[]={x0,y0,z,0,0, x1,y0,z,1,0, x1,y1,z,1,1, x0,y0,z,0,0, x1,y1,z,1,1, x0,y1,z,0,1};
 texturedQuad(vp,texture,q);
}

static void texturedTriangle(const float* vp,GLuint texture,const float* vertices){if(!texture)return;glUseProgram(textureProgram);glUniformMatrix4fv(tuMvp,1,GL_FALSE,vp);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);glUniform1i(tuSampler,0);glBindBuffer(GL_ARRAY_BUFFER,0);glEnableVertexAttribArray(taPos);glEnableVertexAttribArray(taUv);glVertexAttribPointer(taPos,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices);glVertexAttribPointer(taUv,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices+3);glDrawArrays(GL_TRIANGLES,0,3);glDisableVertexAttribArray(taPos);glDisableVertexAttribArray(taUv);glUseProgram(program);}
static void desertMountain(const float*vp,float cx,float cz,float rx,float rz,float h,int variant){const int n=6+(variant%3);const float peakX=((variant%2)?0.18f:-0.16f),peakZ=((variant%3)-1)*0.12f;for(int i=0;i<n;i++){float a=6.2831853f*(float)i/(float)n,b=6.2831853f*(float)(i+1)/(float)n;float x0=cx+cosf(a)*rx,z0=cz+sinf(a)*rz,x1=cx+cosf(b)*rx,z1=cz+sinf(b)*rz;float pX=cx+peakX*rx,pZ=cz+peakZ*rz;const float tri[]={x0,-.08f,z0,0,0,pX,h,pZ,.5f,1,x1,-.08f,z1,1,0};texturedTriangle(vp,texRock,tri);}if(variant%2==0){float x=cx+rx*.25f,z=cz-rz*.18f;const float tri[]={cx-rx*.25f,.0f,cz-rz*.2f,0,0,x,h*.72f,z,.5f,1,cx+rx*.7f,0,cz+rz*.25f,1,0};texturedTriangle(vp,texStone,tri);}}
static void ruinedBuilding(const float*vp,float x,float z,float w,float d,float h,int variant){const float stone=.43f,shade=.32f;box(vp,x,.12f,z,w,.12f,d,.30f,.27f,.22f);box(vp,x-w*.72f,h*.34f,z-d*.72f,.13f,h*.36f,.13f,stone,shade,.27f);box(vp,x+w*.72f,h*.27f,z-d*.72f,.13f,h*.29f,.13f,stone,shade,.27f);box(vp,x-w*.22f,h*.22f,z+d*.72f,w*.40f,h*.24f,.12f,stone,shade,.27f);box(vp,x+w*.63f,h*.42f,z+d*.72f,w*.34f,h*.45f,.12f,stone,shade,.27f);box(vp,x-w*.52f,h*.30f,z-d*.72f,w*.27f,h*.31f,.12f,.48f,.42f,.34f);box(vp,x+w*.48f,h*.22f,z-d*.72f,w*.30f,h*.22f,.12f,.40f,.36f,.29f);box(vp,x-w*.02f,h*.79f,z-d*.72f,w*.28f,.09f,.13f,.46f,.40f,.31f);box(vp,x-w*.52f,.18f,z+d*.95f,w*.32f,.16f,.24f,.34f,.31f,.25f);box(vp,x+w*.60f,.14f,z-d*.95f,w*.24f,.12f,.28f,.38f,.34f,.27f);if(variant%2==0)box(vp,x+w*.05f,.28f,z+d*.35f,w*.22f,.12f,.18f,.39f,.35f,.28f);texturedWall(vp,texStone,x-w*.80f,.20f,x+w*.80f,h*.55f,z-d*.84f);}
static void hudButton(const float*o,float x,float y,float radius,float r,float g,float b,int iconType){ball(o,x,y,0,radius,radius,.012f,.035f,.040f,.045f);ball(o,x,y,.02f,radius*.78f,radius*.78f,.012f,r,g,b);if(iconType==0){box(o,x-.018f,y,.045f,.030f,.020f,.012f,.08f,.08f,.08f);box(o,x+.020f,y+.005f,.045f,.020f,.027f,.012f,.08f,.08f,.08f);}else if(iconType==1){box(o,x,y+.015f,.045f,.012f,.030f,.012f,.08f,.08f,.08f);box(o,x-.020f,y+.035f,.045f,.025f,.010f,.012f,.08f,.08f,.08f);box(o,x+.020f,y+.035f,.045f,.025f,.010f,.012f,.08f,.08f,.08f);}else if(iconType==2){ball(o,x-.012f,y+.028f,.045f,.012f,.012f,.012f,.08f,.08f,.08f);box(o,x+.005f,y-.005f,.045f,.012f,.035f,.012f,.08f,.08f,.08f);box(o,x-.020f,y-.035f,.045f,.028f,.010f,.012f,.08f,.08f,.08f);}else box(o,x,y,.045f,.030f,.030f,.012f,.08f,.08f,.08f);}

static bool initGL(){const char*vs="attribute vec3 aPos; uniform mat4 uMvp; void main(){gl_Position=uMvp*vec4(aPos,1.0);}";const char*fs="precision mediump float; uniform vec4 uColor; void main(){gl_FragColor=uColor;}";GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)return false;aPos=glGetAttribLocation(program,"aPos");uMvp=glGetUniformLocation(program,"uMvp");uColor=glGetUniformLocation(program,"uColor");
 float c[]={-1,-1,-1,1,-1,-1,1,1,-1,-1,-1,-1,1,1,-1,-1,1,-1,-1,-1,1,1,-1,1,1,1,1,-1,-1,1,1,1,1,-1,1,1,-1,-1,-1,-1,1,-1,-1,1,1,-1,-1,-1,-1,1,1,1,-1,1,1,-1,-1,-1,-1,-1,1,-1,1,1,-1,-1,-1,-1,1,1,-1,1,1,1,1,-1,1,-1,-1,-1,1,-1,1,1,1,-1,-1,-1,1,1,1,-1,1,1};
 cubeVerts.assign(c,c+sizeof(c)/sizeof(float));
 for(int y=0;y<=12;y++){float v0=-1.f+2.f*y/12;float rr=sqrtf(std::max(0.f,1-v0*v0));for(int x=0;x<24;x++){float a=6.2831853f*x/24,b=6.2831853f*(x+1)/24;float p1[3]={rr*cosf(a),v0,rr*sinf(a)},p2[3]={rr*cosf(b),v0,rr*sinf(b)};float v1=-1.f+2.f*(y+1)/12, r1=sqrtf(std::max(0.f,1-v1*v1));float q1[3]={r1*cosf(a),v1,r1*sinf(a)},q2[3]={r1*cosf(b),v1,r1*sinf(b)};float tri[]={p1[0],p1[1],p1[2],q1[0],q1[1],q1[2],p2[0],p2[1],p2[2],p2[0],p2[1],p2[2],q1[0],q1[1],q1[2],q2[0],q2[1],q2[2]};sphereVerts.insert(sphereVerts.end(),tri,tri+18);}}
 glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);if(!initTextureRenderer())return false;return true;}
static void drawMesh(const std::vector<float>&verts,const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b,float alpha=1){float t[16],s[16],m[16],mvp[16];translate(t,x,y,z);scale(s,sx,sy,sz);mul(t,s,m);mul(vp,m,mvp);glUniformMatrix4fv(uMvp,1,GL_FALSE,mvp);glUniform4f(uColor,r,g,b,alpha);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,verts.size()*sizeof(float),verts.data(),GL_DYNAMIC_DRAW);glVertexAttribPointer(aPos,3,GL_FLOAT,GL_FALSE,0,(void*)0);glEnableVertexAttribArray(aPos);glDrawArrays(GL_TRIANGLES,0,(GLsizei)(verts.size()/3));}
static void box(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b){drawMesh(cubeVerts,vp,x,y,z,sx,sy,sz,r,g,b);}
static void ball(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b){drawMesh(sphereVerts,vp,x,y,z,sx,sy,sz,r,g,b);}
static void tree(const float*vp,float x,float z,float h){box(vp,x,h*.32f,z,.22f,h*.34f,.22f,.34f,.19f,.10f);ball(vp,x,h*.78f,z,h*.62f,h*.55f,h*.62f,.10f,.38f,.13f);ball(vp,x-.32f,h*.67f,z+.12f,h*.43f,h*.42f,h*.43f,.12f,.44f,.15f);ball(vp,x+.32f,h*.68f,z-.10f,h*.45f,h*.44f,h*.45f,.08f,.32f,.11f);}

static bool readAssetBytes(const char* path,std::vector<unsigned char>& out){
 if(!gAssets)return false;
 AAsset* a=AAssetManager_open(gAssets,path,AASSET_MODE_BUFFER);
 if(!a)return false;
 off_t n=AAsset_getLength(a);
 if(n<=0){AAsset_close(a);return false;}
 out.resize((size_t)n);
 int got=AAsset_read(a,out.data(),(size_t)n);
 AAsset_close(a);
 return got==n;
}
static bool loadPlayerMeshes(){
 std::vector<unsigned char> data;
 if(!readAssetBytes("models/player/player.meshbin",data)){LOGE("player mesh pack missing");return false;}
 size_t p=0;
 auto take=[&](void* dst,size_t n)->bool{if(p+n>data.size())return false;std::memcpy(dst,data.data()+p,n);p+=n;return true;};
 char magic[4];uint32_t boneCount=0,meshCount=0;
 if(!take(magic,4)||std::memcmp(magic,"MSH2",4)!=0||!take(&boneCount,4)||!take(&meshCount,4)||boneCount==0||boneCount>128||meshCount==0||meshCount>256){LOGE("invalid MSH2 player header");return false;}
 std::vector<PlayerBone> bones(boneCount);
 for(uint32_t i=0;i<boneCount;i++){
  if(!take(&bones[i].parent,4)||!take(&bones[i].nodeId,4)||!take(bones[i].bindLocal,64)||!take(bones[i].inverseBind,64)){LOGE("truncated player skeleton");return false;}
  if(bones[i].parent < -1 || bones[i].parent >= (int32_t)boneCount || bones[i].parent==(int32_t)i)return false;
 }
 std::vector<PlayerMesh> loaded;loaded.reserve(meshCount);
 for(uint32_t i=0;i<meshCount;i++){
  uint16_t nameLen=0,texLen=0;uint32_t vc=0,ic=0;
  if(!take(&nameLen,2)||!take(&texLen,2)||!take(&vc,4)||!take(&ic,4)||vc==0||vc>1000000||ic==0||ic>6000000)return false;
  std::string meshName(nameLen,'\0'),texName(texLen,'\0');
  if(!take(meshName.data(),nameLen)||!take(texName.data(),texLen))return false;
  PlayerMesh m;
  if(!take(m.transform,64))return false;
  m.positions.resize((size_t)vc*3);m.animatedPositions.resize((size_t)vc*3);m.uvs.resize((size_t)vc*2);
  m.indices.resize(ic);m.boneIndices.resize((size_t)vc*4);m.weights.resize((size_t)vc*4);
  if(!take(m.positions.data(),m.positions.size()*4)||!take(m.uvs.data(),m.uvs.size()*4)||!take(m.indices.data(),m.indices.size()*2)||!take(m.boneIndices.data(),m.boneIndices.size())||!take(m.weights.data(),m.weights.size()*4)){LOGE("truncated player mesh part %u",i);return false;}
  m.animatedPositions=m.positions;
  for(size_t k=0;k<m.boneIndices.size();k++)if(m.boneIndices[k]>=boneCount){LOGE("invalid skin bone index %u",m.boneIndices[k]);return false;}
  if(!texName.empty()){
   std::string path="textures/player/"+texName;
   m.texture=loadAssetTexture(path.c_str());
  }
  loaded.push_back(std::move(m));
 }
 if(p!=data.size())LOGE("player mesh pack has %zu trailing bytes",data.size()-p);
 std::vector<unsigned char> animData;
 if(!readAssetBytes("models/player/player.animbin",animData)){LOGE("player animation pack missing");return false;}
 size_t ap=0;
 auto atake=[&](void* dst,size_t n)->bool{if(ap+n>animData.size())return false;std::memcpy(dst,animData.data()+ap,n);ap+=n;return true;};
 char amag[4];uint32_t animBones=0,clipCount=0;
 if(!atake(amag,4)||std::memcmp(amag,"ANM1",4)!=0||!atake(&animBones,4)||!atake(&clipCount,4)||animBones!=boneCount||clipCount==0||clipCount>32){LOGE("invalid ANM1 animation header");return false;}
 std::vector<PlayerAnimation> clips;clips.reserve(clipCount);
 for(uint32_t i=0;i<clipCount;i++){
  uint16_t nameLen=0,trackCount=0;PlayerAnimation clip;
  if(!atake(&nameLen,2)||!atake(&trackCount,2)||!atake(&clip.duration,4)||!atake(&clip.frameCount,4)||nameLen==0||nameLen>128||clip.frameCount<2||clip.frameCount>10000)return false;
  clip.name.resize(nameLen);if(!atake(clip.name.data(),nameLen))return false;
  size_t floats=(size_t)clip.frameCount*boneCount*16;
  if(floats>10000000)return false;
  clip.matrices.resize(floats);
  if(!atake(clip.matrices.data(),floats*4)){LOGE("truncated animation %s",clip.name.c_str());return false;}
  clips.push_back(std::move(clip));
 }
 playerBones.swap(bones);playerMeshes.swap(loaded);playerAnimations.swap(clips);
 LOGE("Loaded skinned DFF player: %zu meshes, %zu vertices, %zu bones, %zu IFP clips",playerMeshes.size(),playerMeshes.empty()?0:playerMeshes[0].positions.size()/3,playerBones.size(),playerAnimations.size());
 return !playerMeshes.empty()&&!playerAnimations.empty();
}
static const PlayerAnimation* findPlayerAnimation(const char* name){
 for(const auto& a:playerAnimations)if(a.name==name)return &a;
 return playerAnimations.empty()?nullptr:&playerAnimations[0];
}
static void updatePlayerSkin(){
 if(playerBones.empty()||playerMeshes.empty()||playerAnimations.empty())return;
 float input=sqrtf(joyX*joyX+joyY*joyY);
 const char* wanted=input<.08f?"IDLE_stance":(input>.72f?"run_player":"WALK_player");
 const PlayerAnimation* clip=findPlayerAnimation(wanted);
 if(!clip)return;
 if(activeAnimation!=clip->name){activeAnimation=clip->name;playerAnimTime=0;}
 static auto previous=std::chrono::steady_clock::now();
 auto now=std::chrono::steady_clock::now();
 float dt=std::chrono::duration<float>(now-previous).count();previous=now;
 dt=std::min(dt,.08f);
 playerAnimTime+=dt;
 if(clip->duration>0)playerAnimTime=fmodf(playerAnimTime,clip->duration);
 float frame=clip->duration>0?playerAnimTime/clip->duration*(clip->frameCount-1):0;
 uint32_t f0=(uint32_t)frame, f1=std::min(f0+1,clip->frameCount-1);
 float blend=frame-f0;
 std::vector<float> local((size_t)playerBones.size()*16),global((size_t)playerBones.size()*16),skin((size_t)playerBones.size()*16);
 for(size_t b=0;b<playerBones.size();b++){
  size_t base0=((size_t)f0*playerBones.size()+b)*16,base1=((size_t)f1*playerBones.size()+b)*16;
  for(int k=0;k<16;k++)local[b*16+k]=clip->matrices[base0+k]*(1-blend)+clip->matrices[base1+k]*blend;
 }
 std::vector<uint8_t> done(playerBones.size(),0);
 auto build=[&](auto&& self,size_t b)->void{
  if(done[b])return;
  int parent=playerBones[b].parent;
  if(parent>=0){self(self,(size_t)parent);mul(&global[(size_t)parent*16],&local[b*16],&global[b*16]);}
  else std::memcpy(&global[b*16],&local[b*16],64);
  done[b]=1;
 };
 for(size_t b=0;b<playerBones.size();b++)build(build,b);
 for(size_t b=0;b<playerBones.size();b++)mul(&global[b*16],playerBones[b].inverseBind,&skin[b*16]);
 for(auto& mesh:playerMeshes){
  size_t vc=mesh.positions.size()/3;
  for(size_t v=0;v<vc;v++){
   float x=mesh.positions[v*3],y=mesh.positions[v*3+1],z=mesh.positions[v*3+2];
   float ox=0,oy=0,oz=0,total=0;
   for(int j=0;j<4;j++){
    float w=mesh.weights[v*4+j];if(w<=0)continue;
    size_t b=mesh.boneIndices[v*4+j];const float*m=&skin[b*16];
    ox+=(m[0]*x+m[4]*y+m[8]*z+m[12])*w;
    oy+=(m[1]*x+m[5]*y+m[9]*z+m[13])*w;
    oz+=(m[2]*x+m[6]*y+m[10]*z+m[14])*w;
    total+=w;
   }
   if(total>0){mesh.animatedPositions[v*3]=ox/total;mesh.animatedPositions[v*3+1]=oy/total;mesh.animatedPositions[v*3+2]=oz/total;}
   else {mesh.animatedPositions[v*3]=x;mesh.animatedPositions[v*3+1]=y;mesh.animatedPositions[v*3+2]=z;}
  }
 }
 if(input>.08f)avatarYaw=atan2f(joyX,joyY);
}
static void drawPlayer(const float*vp){
 if(playerMeshes.empty())return;
 // Hotfix: keep the original DFF bind-pose vertices until bone mapping is corrected.
 float t[16],r[16],axisFix[16],rot[16],tmp[16];translate(t,playerX,0.0f,playerZ);identity(r);identity(axisFix);
 r[0]=cosf(avatarYaw);r[2]=sinf(avatarYaw);r[8]=-sinf(avatarYaw);r[10]=cosf(avatarYaw);
 // The supplied DFF body axis is horizontal in the exported bind pose; rotate its local +Z axis onto world +Y.
 axisFix[5]=0.0f;axisFix[6]=-1.0f;axisFix[9]=1.0f;axisFix[10]=0.0f;
 mul(r,axisFix,rot);mul(t,rot,tmp);
 glUseProgram(textureProgram);
 glBindBuffer(GL_ARRAY_BUFFER,0);
 glEnableVertexAttribArray(taPos);glEnableVertexAttribArray(taUv);
 for(const PlayerMesh&m:playerMeshes){
  float modelMat[16],mvp[16];mul(tmp,m.transform,modelMat);mul(vp,modelMat,mvp);
  glUniformMatrix4fv(tuMvp,1,GL_FALSE,mvp);
  if(m.texture){glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,m.texture);glUniform1i(tuSampler,0);}
  glVertexAttribPointer(taPos,3,GL_FLOAT,GL_FALSE,0,m.positions.data());
  glVertexAttribPointer(taUv,2,GL_FLOAT,GL_FALSE,0,m.uvs.data());
  glDrawElements(GL_TRIANGLES,(GLsizei)m.indices.size(),GL_UNSIGNED_SHORT,m.indices.data());
 }
 glDisableVertexAttribArray(taPos);glDisableVertexAttribArray(taUv);
 glUseProgram(program);
}

static void renderScene(){
 glViewport(0,0,screenW,screenH);glClearColor(.72f,.62f,.46f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glEnable(GL_DEPTH_TEST);glUseProgram(program);
 float p[16],v[16],vp[16];perspective(p,1.05f,(float)screenW/(float)screenH,.1f,2200.f);V3 eye{playerX+sinf(yaw)*4.2f,2.85f,playerZ+cosf(yaw)*4.2f},target{playerX-sinf(yaw)*.85f,1.45f,playerZ-cosf(yaw)*.85f};lookAt(v,eye,target,{0,1,0});mul(p,v,vp);
 // New scene: a vast desert, irregular distant mountain ranges and exactly two small ruins.
 texturedGround(vp,texDesert,-1100.f,-1100.f,1100.f,1100.f,-.12f);
 desertMountain(vp,-420,-430,220,170,155,0);desertMountain(vp,-180,-510,145,190,115,1);desertMountain(vp,120,-560,260,150,185,2);desertMountain(vp,440,-420,210,220,165,3);desertMountain(vp,610,-80,190,250,135,4);desertMountain(vp,480,280,260,180,205,5);desertMountain(vp,170,520,230,190,145,6);desertMountain(vp,-180,570,280,170,195,7);desertMountain(vp,-510,350,230,220,175,8);desertMountain(vp,-650,20,190,260,125,9);desertMountain(vp,-360,-100,95,85,58,10);desertMountain(vp,-40,-320,125,105,82,11);desertMountain(vp,270,-250,110,95,70,12);desertMountain(vp,350,80,150,110,92,13);desertMountain(vp,-270,260,130,100,75,14);desertMountain(vp,40,330,95,135,66,15);
 ruinedBuilding(vp,-34,-58,5.8f,4.2f,4.8f,0);ruinedBuilding(vp,52,-168,4.6f,3.8f,3.9f,1);
 // Render the supplied GTA RenderWare DFF character, not the old primitive placeholder.
 drawPlayer(vp);
 glDisable(GL_DEPTH_TEST);float o[16];identity(o);
 // SAMP-style circular radar: dark bezel, muted ground, road grid and player marker.
 ball(o,.79f,.72f,0,.151f,.151f,.012f,.018f,.022f,.024f);
 ball(o,.79f,.72f,.018f,.137f,.137f,.012f,.24f,.30f,.24f);
 box(o,.79f,.72f,.034f,.205f,.009f,.004f,.55f,.54f,.45f);
 box(o,.79f,.72f,.035f,.009f,.205f,.004f,.55f,.54f,.45f);
 box(o,.755f,.755f,.036f,.009f,.105f,.004f,.40f,.42f,.34f);
 box(o,.825f,.685f,.036f,.009f,.105f,.004f,.40f,.42f,.34f);
 box(o,.79f,.72f,.037f,.105f,.007f,.004f,.70f,.67f,.55f);
 ball(o,.79f,.72f,.052f,.012f,.012f,.009f,.95f,.28f,.12f);
 // Health and armour bars with dark outlines.
 box(o,-.73f,.895f,.01f,.205f,.022f,.004f,.025f,.028f,.030f);
 box(o,-.73f,.895f,.02f,.185f,.010f,.004f,.82f,.16f,.12f);
 box(o,-.73f,.850f,.01f,.205f,.022f,.004f,.025f,.028f,.030f);
 box(o,-.73f,.850f,.02f,.145f,.010f,.004f,.20f,.48f,.84f);
 // Money/status plate.
 box(o,.72f,.925f,.01f,.24f,.035f,.004f,.025f,.028f,.030f);
 box(o,.72f,.925f,.02f,.22f,.026f,.004f,.10f,.12f,.10f);
 box(o,.665f,.925f,.03f,.025f,.014f,.004f,.78f,.72f,.25f);
 box(o,.705f,.925f,.03f,.035f,.014f,.004f,.78f,.72f,.25f);
 box(o,.755f,.925f,.03f,.035f,.014f,.004f,.78f,.72f,.25f);
 // Left movement joystick and right-side mobile actions.
 ball(o,-.78f,-.68f,0,.19f,.19f,.01f,.025f,.030f,.035f);
 ball(o,-.78f+joyX*.10f,-.68f+joyY*.10f,.02f,.078f,.078f,.012f,.52f,.54f,.55f);
 hudButton(o,.84f,-.48f,.080f,.76f,.18f,.13f,0);
 hudButton(o,.92f,-.25f,.073f,.85f,.70f,.20f,1);
 hudButton(o,.70f,-.72f,.068f,.20f,.68f,.35f,2);
 hudButton(o,.69f,-.48f,.060f,.25f,.48f,.76f,3);
}
static void shutdown(){if(display!=EGL_NO_DISPLAY){eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(context!=EGL_NO_CONTEXT)eglDestroyContext(display,context);if(surface!=EGL_NO_SURFACE)eglDestroySurface(display,surface);eglTerminate(display);}display=EGL_NO_DISPLAY;surface=EGL_NO_SURFACE;context=EGL_NO_CONTEXT;}
static bool initEGL(ANativeWindow*w){display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(display==EGL_NO_DISPLAY||!eglInitialize(display,0,0))return false;const EGLint cfg[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_DEPTH_SIZE,16,EGL_NONE};EGLConfig c;EGLint n;if(!eglChooseConfig(display,cfg,&c,1,&n)||n==0)return false;const EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};context=eglCreateContext(display,c,EGL_NO_CONTEXT,ca);surface=eglCreateWindowSurface(display,c,w,nullptr);if(context==EGL_NO_CONTEXT||surface==EGL_NO_SURFACE)return false;eglMakeCurrent(display,surface,surface,context);eglQuerySurface(display,surface,EGL_WIDTH,&screenW);eglQuerySurface(display,surface,EGL_HEIGHT,&screenH);if(!initGL())return false;loadPlayerMeshes();return true;}
static int32_t input(android_app*,AInputEvent*e){if(AInputEvent_getType(e)==AINPUT_EVENT_TYPE_MOTION){int act=AMotionEvent_getAction(e)&AMOTION_EVENT_ACTION_MASK;float x=AMotionEvent_getX(e,0),y=AMotionEvent_getY(e,0);if(act==AMOTION_EVENT_ACTION_DOWN||act==AMOTION_EVENT_ACTION_MOVE){if(x<screenW*.43f&&y>screenH*.45f){touching=true;float dx=(x-screenW*.20f)/(screenW*.18f),dy=(y-screenH*.70f)/(screenH*.18f);joyX=std::max(-1.f,std::min(1.f,dx));joyY=std::max(-1.f,std::min(1.f,dy));}else if(act==AMOTION_EVENT_ACTION_MOVE)yaw+=(x-touchX)*.004f;touchX=x;touchY=y;}else if(act==AMOTION_EVENT_ACTION_UP||act==AMOTION_EVENT_ACTION_CANCEL){touching=false;joyX=joyY=0;}return 1;}return 0;}
void android_main(android_app*app){gAssets=app->activity->assetManager;maersel_assets::validatePlayerPack(gAssets);app->onInputEvent=input;bool ready=false;while(true){int events;android_poll_source*source;while(ALooper_pollOnce(ready?0:-1,nullptr,&events,(void**)&source)>=0){if(source)source->process(app,source);if(app->destroyRequested){shutdown();return;}if(app->window&&!ready){ready=initEGL(app->window);if(!ready)LOGE("EGL init failed");}if(!app->window&&ready){shutdown();ready=false;}}if(ready){float speed=.11f;playerX+=joyX*speed;playerZ+=joyY*speed;playerX=std::max(-500.f,std::min(500.f,playerX));playerZ=std::max(-500.f,std::min(500.f,playerZ));renderScene();eglSwapBuffers(display,surface);}}}
