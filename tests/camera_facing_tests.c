#include "camera_facing.h"
#include <stdio.h>
#include <math.h>
static int failures;static int keys[256];
#define CHECK(n,e) do{if(e)printf("PASS %s\n",n);else{printf("FAIL %s\n",n);++failures;}}while(0)
static int down(int vk){return vk>=0&&vk<256?keys[vk]:0;}
int main(void){float p[3]={0,0,0},target[3]={0,0,10},q[4];
CHECK("forward camera produces identity heading",camera_facing_rotation(p,target,q)&&q[1]==0&&fabsf(q[3]-1)<.00001f);
target[0]=10;target[2]=0;CHECK("right camera produces quarter-turn",camera_facing_rotation(p,target,q)&&fabsf(q[1]-.7071067f)<.0001f&&fabsf(q[3]-.7071067f)<.0001f);
target[0]=target[2]=0;CHECK("zero horizontal direction is ignored",!camera_facing_rotation(p,target,q));
target[0]=NAN;CHECK("invalid camera values are ignored",!camera_facing_rotation(p,target,q));
keys[0x75]=1;CHECK("toggle key edge source reports key down",camera_facing_key_down(0x75,0,down));keys[0x12]=1;CHECK("unspecified modifiers reject activation",!camera_facing_key_down(0x75,0,down));CHECK("configured Alt modifier matches",camera_facing_key_down(0x75,2,down));keys[1]=1;int attack[]={1,2};CHECK("left mouse attack key is recognized",camera_facing_attack_down(attack,2,down));CHECK("no attack input remains idle",!camera_facing_attack_down(NULL,0,down));return failures?1:0;}
