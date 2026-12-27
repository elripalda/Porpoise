#include <vulkan/vulkan.h>
#include "libretro.h"
#include "libretro_vulkan.h"
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <map>
#include <string>
#include <mutex>
#include <vector>
#include <unistd.h>
/* A libretro frontend that treats the core the way Porpoise does on a PS5: the driver is linked in,
 * there is no libvulkan to open, and the device is made through the core's create_device. */
static int g_refused;
extern "C" __attribute__((visibility("default"))) void* dlopen(const char*p,int m){
 static void*(*real)(const char*,int)=(void*(*)(const char*,int))dlsym(RTLD_NEXT,"dlopen");
 Dl_info i{}; dladdr(__builtin_return_address(0),&i);
 if(i.dli_fname&&strstr(i.dli_fname,"dolphin_libretro")){printf("PS5: the core asked for %s: refused\n",p?p:"(null)");g_refused++;return nullptr;}
 return real(p,m);}
static std::map<std::string,std::string> opt; static const retro_hw_render_context_negotiation_interface_vulkan*neg; static retro_hw_render_callback hw;
static VkInstance I;static VkPhysicalDevice G;static VkSurfaceKHR S;static VkDevice D;static VkQueue Q;static uint32_t QF;static std::mutex qm;static unsigned idx;
static retro_vulkan_image last;static bool have;static retro_hw_render_interface_vulkan iface;static unsigned W,H,frames,dupes;
static void logcb(enum retro_log_level l,const char*f,...){ if(l<RETRO_LOG_INFO)return; va_list a;va_start(a,f);printf("[%d] ",l);vprintf(f,a);va_end(a);}
static void si(void*,const retro_vulkan_image*i,uint32_t,const VkSemaphore*,uint32_t){last=*i;have=true;}
static bool env(unsigned c,void*d){switch(c){
 case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:*(const char**)d="sys";return true;
 case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:*(const char**)d="save";return true;
 case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:((retro_log_callback*)d)->log=logcb;return true;
 case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:return true;
 case RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER:*(unsigned*)d=RETRO_HW_CONTEXT_VULKAN;return true;
 case RETRO_ENVIRONMENT_SET_HW_RENDER:hw=*(retro_hw_render_callback*)d;return hw.context_type==RETRO_HW_CONTEXT_VULKAN;
 case RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE:neg=(const retro_hw_render_context_negotiation_interface_vulkan*)d;return true;
 case RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE:*(const void**)d=&iface;return D!=0;
 case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT:return true;
 case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:*(unsigned*)d=2;return true;
 case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:for(auto*p=((retro_core_options_v2*)d)->definitions;p&&p->key;p++){opt[p->key]=p->default_value?p->default_value:p->values[0].value;if(const char*e=getenv(p->key))opt[p->key]=e;}return true;
 case RETRO_ENVIRONMENT_GET_VARIABLE:{auto*v=(retro_variable*)d;auto i=opt.find(v->key);if(i==opt.end()){v->value=nullptr;return false;}v->value=i->second.c_str();return true;}
 case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:*(bool*)d=false;return true;
 case RETRO_ENVIRONMENT_GET_JIT_CAPABLE:*(bool*)d=true;return true;
 case RETRO_ENVIRONMENT_SET_MESSAGE:printf("MSG %s\n",((retro_message*)d)->msg);return true;
 case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:printf("MSG %s\n",((retro_message_ext*)d)->msg);return true;
 case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:*(unsigned*)d=1;return true;
 case RETRO_ENVIRONMENT_SET_GEOMETRY:case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:return true;
 }return false;}
static void vid(const void*p,unsigned w,unsigned h,size_t){if(p==RETRO_HW_FRAME_BUFFER_VALID){W=w;H=h;frames++;}else dupes++;}
static size_t aud(const int16_t*,size_t n){return n;}static void aud1(int16_t,int16_t){}static void poll(){}static int16_t inp(unsigned,unsigned,unsigned,unsigned){return 0;}
#define CK(x) do{VkResult r=x;if(r){printf("VK %s = %d\n",#x,r);exit(3);}}while(0)
static void shot(const char*f){ if(!have||!W){printf("no picture\n");return;}
 VkCommandPool cp;VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,0,0,QF};CK(vkCreateCommandPool(D,&ci,0,&cp));VkCommandBuffer cb;VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,0,cp,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};vkAllocateCommandBuffers(D,&ai,&cb);
 VkBuffer b;VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,0,0,(VkDeviceSize)W*H*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT};CK(vkCreateBuffer(D,&bi,0,&b));VkMemoryRequirements r;vkGetBufferMemoryRequirements(D,b,&r);VkPhysicalDeviceMemoryProperties mp;vkGetPhysicalDeviceMemoryProperties(G,&mp);uint32_t t=0;for(;t<mp.memoryTypeCount;t++)if((r.memoryTypeBits>>t&1)&&(mp.memoryTypes[t].propertyFlags&6)==6)break;
 VkDeviceMemory m;VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,0,r.size,t};CK(vkAllocateMemory(D,&ma,0,&m));vkBindBufferMemory(D,b,m,0);
 VkCommandBufferBeginInfo be{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};vkBeginCommandBuffer(cb,&be);VkImageMemoryBarrier ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,0,VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,last.image_layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,last.create_info.image,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
 vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,0,0,0,1,&ib);VkBufferImageCopy bc{0,0,0,{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{0,0,0},{W,H,1}};vkCmdCopyImageToBuffer(cb,last.create_info.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b,1,&bc);std::swap(ib.oldLayout,ib.newLayout);vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,0,0,0,1,&ib);vkEndCommandBuffer(cb);
 VkSubmitInfo su{VK_STRUCTURE_TYPE_SUBMIT_INFO,0,0,0,0,1,&cb};{std::lock_guard<std::mutex>l(qm);CK(vkQueueSubmit(Q,1,&su,0));CK(vkQueueWaitIdle(Q));}
 unsigned char*p;vkMapMemory(D,m,0,VK_WHOLE_SIZE,0,(void**)&p);FILE*o=fopen(f,"wb");fprintf(o,"P6 %u %u 255\n",W,H);std::map<unsigned,int>col;for(unsigned i=0;i<W*H;i++){fwrite(p+i*4,1,3,o);col[p[i*4]>>5|(p[i*4+1]>>5)<<3|(p[i*4+2]>>5)<<6]++;}fclose(o);printf("shot %s %ux%u fmt %d colors %zu\n",f,W,H,last.create_info.format,col.size());
 vkDestroyBuffer(D,b,0);vkFreeMemory(D,m,0);vkDestroyCommandPool(D,cp,0);}
int main(int c,char**v){setvbuf(stdout,0,_IOLBF,0);void*h=dlopen(v[1],RTLD_NOW);if(!h){puts(dlerror());return 1;}
#define L(n) auto n##_=(decltype(&n))dlsym(h,#n)
 L(retro_set_environment);L(retro_set_video_refresh);L(retro_set_audio_sample);L(retro_set_audio_sample_batch);L(retro_set_input_poll);L(retro_set_input_state);L(retro_init);L(retro_load_game);L(retro_run);L(retro_unload_game);L(retro_deinit);L(retro_get_system_av_info);L(retro_serialize_size);L(retro_serialize);L(retro_unserialize);
 const char*ie[]={"VK_KHR_surface","VK_EXT_headless_surface"};VkApplicationInfo ap{VK_STRUCTURE_TYPE_APPLICATION_INFO};ap.apiVersion=VK_API_VERSION_1_1;VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,0,0,&ap,0,0,2,ie};const char*lay[]={"VK_LAYER_KHRONOS_validation"};if(getenv("VAL")){ii.enabledLayerCount=1;ii.ppEnabledLayerNames=lay;}CK(vkCreateInstance(&ii,0,&I));
 uint32_t n=1;vkEnumeratePhysicalDevices(I,&n,&G);auto hs=(PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(I,"vkCreateHeadlessSurfaceEXT");VkHeadlessSurfaceCreateInfoEXT hi{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};CK(hs(I,&hi,0,&S));
 for(int round=0;round<(getenv("ROUNDS")?atoi(getenv("ROUNDS")):1);round++){printf("== round %d\n",round);have=false;frames=dupes=W=0;D=0;
 retro_set_environment_(env);retro_set_video_refresh_(vid);retro_set_audio_sample_(aud1);retro_set_audio_sample_batch_(aud);retro_set_input_poll_(poll);retro_set_input_state_(inp);retro_init_();
 retro_game_info g{v[2],0,0,0};bool ok=retro_load_game_(&g);printf("load_game %d negotiation %d\n",ok,neg!=0);if(!ok)return 2;
 retro_vulkan_context x{};const char*de[]={VK_KHR_SWAPCHAIN_EXTENSION_NAME};static VkPhysicalDeviceFeatures rq{};VkPhysicalDeviceFeatures sf;vkGetPhysicalDeviceFeatures(G,&sf);rq.shaderStorageImageExtendedFormats=sf.shaderStorageImageExtendedFormats;
 bool dv=neg->create_device(&x,I,G,S,vkGetInstanceProcAddr,de,1,nullptr,0,&rq);printf("create_device %d (refused opens: %d)\n",dv,g_refused);if(!dv)return 4;
 G=x.gpu;D=x.device;Q=x.queue;QF=x.queue_family_index;iface={RETRO_HW_RENDER_INTERFACE_VULKAN,RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION,0,I,G,D,vkGetDeviceProcAddr,vkGetInstanceProcAddr,Q,QF,si,[](void*)->uint32_t{return idx;},[](void*)->uint32_t{return 7;},[](void*,uint32_t,const VkCommandBuffer*){},[](void*){},[](void*){qm.lock();},[](void*){qm.unlock();},[](void*,VkSemaphore){}};
 hw.context_reset();puts("context_reset done");
 int N=c>3?atoi(v[3]):200;for(int f=0;f<N;f++){retro_run_();idx=(idx+1)%3;char s[64];if(f==N/2||f==N-1){snprintf(s,64,"shot%d-%d.ppm",round,f);shot(s);}if(getenv("STATE")&&f==N*2/3){size_t z=retro_serialize_size_();std::vector<char>b(z);bool a=retro_serialize_(b.data(),z);for(int k=0;k<5;k++)retro_run_();printf("state %zu save %d load %d\n",z,a,retro_unserialize_(b.data(),z));}}
 printf("frames %u repeats %u\n",frames,dupes);{std::lock_guard<std::mutex>l(qm);vkDeviceWaitIdle(D);}
 if(hw.context_destroy)hw.context_destroy();retro_unload_game_();retro_deinit_();puts("closed");}
 fflush(stdout);_exit(0);}
