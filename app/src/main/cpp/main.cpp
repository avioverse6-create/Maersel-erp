#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/asset_manager.h>
#include <android/imagedecoder.h>
#include <android/bitmap.h>
#include <cstring>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cmath>
#include <vector>
#include <algorithm>
#include <ctime>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR,"Maersel",__VA_ARGS__)
struct V3 { float x,y,z; };
static float yaw=0.0f, playerX=0.0f, playerZ=13.0f;
static bool touching=false; static float touchX=0,touchY=0,joyX=0,joyY=0;
static int screenW=1,screenH=1;
static EGLDisplay display=EGL_NO_DISPLAY; static EGLSurface surface=EGL_NO_SURFACE; static EGLContext context=EGL_NO_CONTEXT;
static GLuint program=0,vbo=0; static GLint aPos=-1,uMvp=-1,uColor=-1;
static AAssetManager* gAssets=nullptr;
static GLuint textureProgram=0, texWall=0, texGlass=0, texGround=0, texGrass=0, texHedge=0, texFlower=0;
static GLint taPos=-1,taUv=-1,tuMvp=-1,tuSampler=-1;
static std::vector<float> cubeVerts, sphereVerts;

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
 // Exact SOLS/Prineside catalogue images: terminal wall, airport glass, concrete and grass.
 texWall=loadAssetTexture("textures/sols/airport1_sfse_08_e4b217923b.webp");
 texGlass=loadAssetTexture("textures/sols/airport1_sfse_04_62f1334444.webp");
 texGround=loadAssetTexture("textures/sols/airportgnd_sfse_15_c7eb0321a2.webp");
 texGrass=loadAssetTexture("textures/sols/airportgnd_sfse_08_fc388392ed.webp");
 texHedge=loadAssetTexture("textures/sols/airportdetail_10_9c0ef81301.webp");
 texFlower=loadAssetTexture("textures/sols/bistro_plants_01_3eb6f13729.webp");
 LOGE("SOLS textures loaded wall=%u glass=%u ground=%u grass=%u",texWall,texGlass,texGround,texGrass);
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
static bool initGL(){const char*vs="attribute vec3 aPos; uniform mat4 uMvp; void main(){gl_Position=uMvp*vec4(aPos,1.0);}";const char*fs="precision mediump float; uniform vec4 uColor; void main(){gl_FragColor=uColor;}";GLuint v=shader(GL_VERTEX_SHADER,vs),f=shader(GL_FRAGMENT_SHADER,fs);program=glCreateProgram();glAttachShader(program,v);glAttachShader(program,f);glLinkProgram(program);GLint ok=0;glGetProgramiv(program,GL_LINK_STATUS,&ok);if(!ok)return false;aPos=glGetAttribLocation(program,"aPos");uMvp=glGetUniformLocation(program,"uMvp");uColor=glGetUniformLocation(program,"uColor");
 float c[]={-1,-1,-1,1,-1,-1,1,1,-1,-1,-1,-1,1,1,-1,-1,1,-1,-1,-1,1,1,-1,1,1,1,1,-1,-1,1,1,1,1,-1,1,1,-1,-1,-1,-1,1,-1,-1,1,1,-1,-1,-1,-1,1,1,1,-1,1,1,-1,-1,-1,-1,-1,1,-1,1,1,-1,-1,-1,-1,1,1,-1,1,1,1,1,-1,1,-1,-1,-1,1,-1,1,1,1,-1,-1,-1,1,1,1,-1,1,1};
 cubeVerts.assign(c,c+sizeof(c)/sizeof(float));
 for(int y=0;y<=12;y++){float v0=-1.f+2.f*y/12;float rr=sqrtf(std::max(0.f,1-v0*v0));for(int x=0;x<24;x++){float a=6.2831853f*x/24,b=6.2831853f*(x+1)/24;float p1[3]={rr*cosf(a),v0,rr*sinf(a)},p2[3]={rr*cosf(b),v0,rr*sinf(b)};float v1=-1.f+2.f*(y+1)/12, r1=sqrtf(std::max(0.f,1-v1*v1));float q1[3]={r1*cosf(a),v1,r1*sinf(a)},q2[3]={r1*cosf(b),v1,r1*sinf(b)};float tri[]={p1[0],p1[1],p1[2],q1[0],q1[1],q1[2],p2[0],p2[1],p2[2],p2[0],p2[1],p2[2],q1[0],q1[1],q1[2],q2[0],q2[1],q2[2]};sphereVerts.insert(sphereVerts.end(),tri,tri+18);}}
 glGenBuffers(1,&vbo);glBindBuffer(GL_ARRAY_BUFFER,vbo);if(!initTextureRenderer())return false;return true;}
static void drawMesh(const std::vector<float>&verts,const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b,float alpha=1){float t[16],s[16],m[16],mvp[16];translate(t,x,y,z);scale(s,sx,sy,sz);mul(t,s,m);mul(vp,m,mvp);glUniformMatrix4fv(uMvp,1,GL_FALSE,mvp);glUniform4f(uColor,r,g,b,alpha);glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,verts.size()*sizeof(float),verts.data(),GL_DYNAMIC_DRAW);glVertexAttribPointer(aPos,3,GL_FLOAT,GL_FALSE,0,(void*)0);glEnableVertexAttribArray(aPos);glDrawArrays(GL_TRIANGLES,0,(GLsizei)(verts.size()/3));}
static void box(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b){drawMesh(cubeVerts,vp,x,y,z,sx,sy,sz,r,g,b);}
static void ball(const float*vp,float x,float y,float z,float sx,float sy,float sz,float r,float g,float b){drawMesh(sphereVerts,vp,x,y,z,sx,sy,sz,r,g,b);}
static void tree(const float*vp,float x,float z,float h){box(vp,x,h*.32f,z,.22f,h*.34f,.22f,.34f,.19f,.10f);ball(vp,x,h*.78f,z,h*.62f,h*.55f,h*.62f,.10f,.38f,.13f);ball(vp,x-.32f,h*.67f,z+.12f,h*.43f,h*.42f,h*.43f,.12f,.44f,.15f);ball(vp,x+.32f,h*.68f,z-.10f,h*.45f,h*.44f,h*.45f,.08f,.32f,.11f);}
static void renderScene(){glViewport(0,0,screenW,screenH);glClearColor(.52f,.75f,.91f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glEnable(GL_DEPTH_TEST);glUseProgram(program);
 float p[16],v[16],vp[16];perspective(p,1.05f,(float)screenW/(float)screenH,.1f,400.f);V3 eye{playerX+sinf(yaw)*13.f,7.8f,playerZ+cosf(yaw)*13.f},target{playerX-sinf(yaw)*3.f,1.2f,playerZ-cosf(yaw)*3.f};lookAt(v,eye,target,{0,1,0});mul(p,v,vp);
 // Large green terrain and distant parkland
 box(vp,0,-.55f,-75,115,.5f,125,.20f,.43f,.17f);
 // roads, paths and paved forecourt
 box(vp,0,-.04f,0,4,.06f,95,.18f,.19f,.20f);box(vp,0,.01f,7,25,.07f,24,.56f,.55f,.49f);
 box(vp,0,.02f,-13,28,.08f,8,.34f,.34f,.32f);
 // station body, wings, roof and facade
 box(vp,0,3.8f,-23,14,4.0f,7,.78f,.70f,.53f);
 box(vp,0,8.0f,-23,15,.55f,8,.25f,.19f,.15f);
 box(vp,0,5.1f,-15.8f,8,2.1f,.18f,.25f,.39f,.48f);
 box(vp,-9,3.5f,-15.7f,3.2f,2.8f,.2f,.20f,.28f,.31f);box(vp,9,3.5f,-15.7f,3.2f,2.8f,.2f,.20f,.28f,.31f);
 // entrance glass panels and columns
 for(int i=-5;i<=5;i+=2){box(vp,(float)i,2.3f,-15.35f,.12f,2.2f,.18f,.82f,.88f,.82f);box(vp,(float)i,4.7f,-15.25f,.18f,2.7f,.22f,.78f,.71f,.53f);}
 // Terminal architecture: layered cornices, upper glazing and a deep entrance canopy.
 box(vp,0,7.05f,-15.45f,12.7f,.22f,.30f,.84f,.78f,.63f);
 box(vp,0,6.0f,-15.55f,11.8f,.12f,.18f,.18f,.28f,.34f);
 for(int i=-4;i<=4;i+=2){
   box(vp,(float)i,6.05f,-15.34f,.78f,1.15f,.08f,.18f,.39f,.48f);
   box(vp,(float)i,6.05f,-15.24f,.045f,1.15f,.035f,.72f,.76f,.72f);
 }
 box(vp,0,4.35f,-14.95f,10.6f,.22f,1.25f,.30f,.24f,.19f);
 box(vp,0,4.12f,-13.65f,10.9f,.16f,1.35f,.48f,.42f,.31f);
 // Wide glass entrance doors with transoms and warm metal frames.
 for(int i=-3;i<=3;i++){
   box(vp,(float)i*1.05f,2.1f,-15.05f,.43f,1.75f,.07f,.13f,.34f,.42f);
   box(vp,(float)i*1.05f+.48f,2.1f,-14.99f,.035f,1.78f,.045f,.76f,.67f,.48f);
 }
 box(vp,0,3.98f,-15.0f,4.2f,.20f,.10f,.76f,.72f,.61f);
 // Grand entrance stairs and accessible side ramps.
 for(int step=0;step<4;step++) box(vp,0,.12f+step*.16f,-12.7f-step*.42f,7.6f,.12f,.22f,.66f,.64f,.57f);
 box(vp,-6.8f,.25f,-13.5f,1.4f,.22f,2.4f,.58f,.57f,.51f);
 box(vp,6.8f,.25f,-13.5f,1.4f,.22f,2.4f,.58f,.57f,.51f);
 // Main canopy: slim roof slab, fascia and repeated structural supports.
 box(vp,0,4.55f,-11.9f,12.0f,.20f,3.5f,.22f,.24f,.25f);
 box(vp,0,4.28f,-8.55f,12.0f,.16f,.18f,.79f,.70f,.55f);
 for(int i=-5;i<=5;i+=2){
   box(vp,(float)i,2.25f,-9.0f,.12f,2.15f,.12f,.72f,.68f,.57f);
   ball(vp,(float)i,4.35f,-9.0f,.17f,.17f,.17f,.85f,.79f,.64f);
 }
 // Upper roof lanterns and a central clock feature.
 box(vp,0,8.65f,-22.0f,8.0f,.16f,4.8f,.25f,.27f,.27f);
 for(int i=-3;i<=3;i+=2) box(vp,(float)i,8.95f,-22.0f,.055f,.32f,4.5f,.42f,.65f,.72f);
 box(vp,0,5.55f,-15.18f,1.9f,.78f,.12f,.13f,.22f,.25f);
 ball(vp,0,5.55f,-15.02f,.43f,.43f,.10f,.86f,.83f,.71f);
 box(vp,0,5.55f,-14.89f,.035f,.30f,.025f,.12f,.14f,.15f);
 box(vp,.10f,5.63f,-14.89f,.22f,.035f,.025f,.12f,.14f,.15f);
 // Side terminal wings with continuous window bands and stone piers.
 for(int side=-1;side<=1;side+=2){
   float sx=(float)side;
   box(vp,sx*12.7f,3.1f,-22.5f,1.0f,3.0f,6.0f,.66f,.61f,.51f);
   box(vp,sx*12.7f,3.2f,-16.35f,.88f,2.15f,.08f,.15f,.34f,.42f);
   for(int z=-27;z<=-18;z+=3) box(vp,sx*12.15f,3.1f,(float)z,.10f,2.6f,.12f,.79f,.72f,.58f);
   box(vp,sx*12.7f,5.1f,-22.5f,1.15f,.20f,6.4f,.27f,.23f,.19f);
 }
 // platform, canopies and benches
 for(int side=-1;side<=1;side+=2){box(vp,side*18,.18f,-22,3.0f,.2f,23,.48f,.47f,.42f);box(vp,side*18,4.1f,-22,3.5f,.18f,22,.31f,.27f,.22f);for(int z=-39;z<=-5;z+=8){box(vp,side*18,2.1f,(float)z,.12f,2.0f,.12f,.78f,.72f,.60f);box(vp,side*18,1.0f,(float)z+2,1.5f,.18f,.42f,.34f,.20f,.10f);}}
 // SOLS vegetation materials on the plaza planters and flower beds.
 texturedWall(vp,texHedge,-22.0f,.15f,-14.0f,1.45f,5.2f);
 texturedWall(vp,texHedge,14.0f,.15f,22.0f,1.45f,5.2f);
 texturedWall(vp,texFlower,-3.0f,.25f,-1.0f,1.7f,4.2f);
 texturedWall(vp,texFlower,1.0f,.25f,3.0f,1.7f,4.2f);
 // plaza fountain, basin and central water column
 ball(vp,0,.30f,6,4.0f,.28f,4.0f,.58f,.61f,.60f);ball(vp,0,.55f,6,3.2f,.16f,3.2f,.20f,.62f,.78f);box(vp,0,1.25f,6,.22f,.9f,.22f,.72f,.72f,.68f);ball(vp,0,1.8f,6,.65f,.35f,.65f,.25f,.68f,.82f);
 // lamp posts, benches, planters and bins
 for(int z=-4;z<=25;z+=8){for(int side=-1;side<=1;side+=2){float x=side*10;box(vp,x,2.5f,(float)z,.09f,2.5f,.09f,.16f,.16f,.15f);ball(vp,x,5.1f,(float)z,.48f,.20f,.48f,1,.83f,.48f);box(vp,x+side*2,.55f,(float)z+2,1.5f,.12f,.38f,.36f,.20f,.10f);box(vp,x-side*2,.5f,(float)z,.28f,.48f,.28f,.22f,.25f,.22f);}}
 // scooter rental kiosk to the east of the plaza
 box(vp,13,1.6f,2,2.4f,1.6f,1.8f,.78f,.48f,.16f);box(vp,13,3.2f,2,2.5f,.16f,1.9f,.22f,.20f,.18f);box(vp,13,1.7f,3.86f,1.7f,1.0f,.06f,.18f,.48f,.52f);
 // animated rental marker
 float tm=(float)clock()/1000000.f;ball(vp,13,4.8f+0.22f*sinf(tm*2),2, .40f,.40f,.40f,1,.75f,.08f);
 for(int i=0;i<12;i++){float a=tm*1.6f+i*6.2831853f/12;ball(vp,13+cosf(a)*.8f,4.8f+0.22f*sinf(tm*2),2+sinf(a)*.8f,.09f,.09f,.09f,1,.86f,.22f);}
 // extensive park trees in varied clusters, clear the central approach
 for(int row=0;row<10;row++)for(int col=0;col<13;col++){float x=-55+col*9+(row%2)*3;float z=-58+row*12;if(fabsf(x)<24&&z>-43&&z<31)continue;float h=5.5f+(float)((row*7+col*3)%5);tree(vp,x,z,h);}
 // scattered shrubs / flower beds
 for(int i=0;i<36;i++){float x=(float)((i*17)%90)-45;float z=(float)((i*23)%100)-55;if(fabsf(x)<25&&z>-40&&z<28)continue;ball(vp,x,.55f,z,.8f,.55f,.8f,.12f,.34f,.12f);}
 // temporary third-person player body at the initial spawn point
 ball(vp,playerX,1.65f,playerZ,.34f,.48f,.25f,.18f,.28f,.62f);
 ball(vp,playerX,2.35f,playerZ,.23f,.25f,.23f,.72f,.55f,.39f);
 box(vp,playerX-.18f,.72f,playerZ,.13f,.48f,.14f,.12f,.13f,.16f);box(vp,playerX+.18f,.72f,playerZ,.13f,.48f,.14f,.12f,.13f,.16f);
 // simple mobile joystick overlay
 glDisable(GL_DEPTH_TEST);float ortho[16];identity(ortho);
 ball(ortho,-.78f,-.68f,0,.19f,.19f,.01f,.08f,.10f,.11f);
 ball(ortho,-.78f+joyX*.10f,-.68f+joyY*.10f,.02f,.075f,.075f,.02f,.78f,.81f,.82f);
}
static void shutdown(){if(display!=EGL_NO_DISPLAY){eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);if(context!=EGL_NO_CONTEXT)eglDestroyContext(display,context);if(surface!=EGL_NO_SURFACE)eglDestroySurface(display,surface);eglTerminate(display);}display=EGL_NO_DISPLAY;surface=EGL_NO_SURFACE;context=EGL_NO_CONTEXT;}
static bool initEGL(ANativeWindow*w){display=eglGetDisplay(EGL_DEFAULT_DISPLAY);if(display==EGL_NO_DISPLAY||!eglInitialize(display,0,0))return false;const EGLint cfg[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_DEPTH_SIZE,16,EGL_NONE};EGLConfig c;EGLint n;if(!eglChooseConfig(display,cfg,&c,1,&n)||n==0)return false;const EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};context=eglCreateContext(display,c,EGL_NO_CONTEXT,ca);surface=eglCreateWindowSurface(display,c,w,nullptr);if(context==EGL_NO_CONTEXT||surface==EGL_NO_SURFACE)return false;eglMakeCurrent(display,surface,surface,context);eglQuerySurface(display,surface,EGL_WIDTH,&screenW);eglQuerySurface(display,surface,EGL_HEIGHT,&screenH);return initGL();}
static int32_t input(android_app*,AInputEvent*e){if(AInputEvent_getType(e)==AINPUT_EVENT_TYPE_MOTION){int act=AMotionEvent_getAction(e)&AMOTION_EVENT_ACTION_MASK;float x=AMotionEvent_getX(e,0),y=AMotionEvent_getY(e,0);if(act==AMOTION_EVENT_ACTION_DOWN||act==AMOTION_EVENT_ACTION_MOVE){if(x<screenW*.43f&&y>screenH*.45f){touching=true;float dx=(x-screenW*.20f)/(screenW*.18f),dy=(y-screenH*.70f)/(screenH*.18f);joyX=std::max(-1.f,std::min(1.f,dx));joyY=std::max(-1.f,std::min(1.f,dy));}else if(act==AMOTION_EVENT_ACTION_MOVE)yaw+=(x-touchX)*.004f;touchX=x;touchY=y;}else if(act==AMOTION_EVENT_ACTION_UP||act==AMOTION_EVENT_ACTION_CANCEL){touching=false;joyX=joyY=0;}return 1;}return 0;}
void android_main(android_app*app){gAssets=app->activity->assetManager;app->onInputEvent=input;bool ready=false;while(true){int events;android_poll_source*source;while(ALooper_pollOnce(ready?0:-1,nullptr,&events,(void**)&source)>=0){if(source)source->process(app,source);if(app->destroyRequested){shutdown();return;}if(app->window&&!ready){ready=initEGL(app->window);if(!ready)LOGE("EGL init failed");}if(!app->window&&ready){shutdown();ready=false;}}if(ready){float speed=.11f;playerX+=joyX*speed;playerZ+=joyY*speed;playerX=std::max(-80.f,std::min(80.f,playerX));playerZ=std::max(-90.f,std::min(90.f,playerZ));renderScene();eglSwapBuffers(display,surface);}}}
