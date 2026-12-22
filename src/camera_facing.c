#include "camera_facing.h"
#include <math.h>
int camera_facing_rotation(const float p[3],const float t[3],float q[4]){
    float x=t[0]-p[0],z=t[2]-p[2];
    if(!isfinite(p[0])||!isfinite(p[1])||!isfinite(p[2])||!isfinite(t[0])||!isfinite(t[1])||!isfinite(t[2])||!isfinite(x)||!isfinite(z))return 0;
    double length=(double)x*x+(double)z*z;if(length<1e-6)return 0;
    float angle=atan2f(x,z)*.5f;q[0]=0;q[1]=sinf(angle);q[2]=0;q[3]=cosf(angle);return 1;
}
int camera_facing_key_down(int vk,unsigned modifiers,int (*is_down)(int)){
    if(!vk||!is_down||!is_down(vk))return 0;
    unsigned actual=(is_down(0x11)?1u:0u)|(is_down(0x12)?2u:0u)|(is_down(0x10)?4u:0u);
    if(vk==0x11||vk==0xa2||vk==0xa3)actual&=~1u;
    if(vk==0x12||vk==0xa4||vk==0xa5)actual&=~2u;
    if(vk==0x10||vk==0xa0||vk==0xa1)actual&=~4u;
    return actual==modifiers;
}
int camera_facing_attack_down(const int *keys,size_t count,int (*is_down)(int)){
    if(!keys||!is_down)return 0;for(size_t i=0;i<count;++i)if(keys[i]&&is_down(keys[i]))return 1;return 0;
}
