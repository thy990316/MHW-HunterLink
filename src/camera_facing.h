#ifndef MHW_CAMERA_FACING_H
#define MHW_CAMERA_FACING_H
#include <stddef.h>
#include <stdint.h>
int camera_facing_rotation(const float position[3],const float target[3],float quaternion[4]);
int camera_facing_key_down(int vk,unsigned modifiers,int (*is_down)(int vk));
int camera_facing_attack_down(const int *keys,size_t count,int (*is_down)(int vk));
#endif
