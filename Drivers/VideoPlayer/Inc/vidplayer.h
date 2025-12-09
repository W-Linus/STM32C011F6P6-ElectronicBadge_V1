#ifndef __VIDPLAYER_H_
#define __VIDPLAYER_H_

#include "main.h"

typedef struct{
    uint8_t fileHeader[9];
    uint16_t vidWidth;
    uint16_t vidHeight;
    uint16_t targetFPS;
    uint16_t totalFrames;
}vidplayer_t;


uint8_t videoInit(vidplayer_t *vidInfo);
void videoPlay(vidplayer_t *vidInfo);
void videoDelete(uint16_t vidWidth, uint16_t vidHeight, uint16_t FPS, uint16_t frames);

#endif