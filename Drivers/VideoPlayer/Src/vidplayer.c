#include "vidplayer.h"

static void vidFlashRead(uint32_t addr, uint8_t *data, uint32_t size){
    W25QXX_ReadData(addr, data, size);
}

uint8_t videoInit(vidplayer_t *vidInfo){
    memset(vidInfo, 0, sizeof(vidInfo));
    uint8_t fileHeaderBuf[32] = {0};
    vidFlashRead(0x00000000, fileHeaderBuf, 32);
    memcpy(vidInfo->fileHeader, fileHeaderBuf, 8);
    if(strcmp(vidInfo->fileHeader, "STM32VID") != 0){
        return 1;
    }else{
        vidInfo->vidWidth = (((uint16_t)fileHeaderBuf[9]<<8) | (uint16_t)fileHeaderBuf[8]);
        vidInfo->vidHeight = (((uint16_t)fileHeaderBuf[11]<<8) | (uint16_t)fileHeaderBuf[10]);
        vidInfo->targetFPS = (((uint16_t)fileHeaderBuf[13]<<8) | (uint16_t)fileHeaderBuf[12]);
        vidInfo->totalFrames = (((uint16_t)fileHeaderBuf[15]<<8) | (uint16_t)fileHeaderBuf[14]);

        ST7735_SetVideoWindow(0,0,(vidInfo->vidWidth)-1, (vidInfo->vidHeight)-1);

        return 0;
    }
}


void videoPlay(vidplayer_t *vidInfo){
    static uint16_t frameIntervalMs = 0;
    static uint32_t currentTick = 0;
    static uint8_t fpsCounter = 0;
    static uint32_t fpsTimerPrev = 0;

    frameIntervalMs = 1000/(vidInfo->targetFPS);

    for(uint8_t frame = 0; frame < (vidInfo->totalFrames); frame++){
        //循环放映每一帧
        currentTick = HAL_GetTick(); //获取本帧开始放映的时间
        ST7735_DrawImage_FromFlash(0, 0, 160, 80, 32+(frame*25600/*每一帧大小=160*80*2=25600（RGB565）*/), 0, 5);
        fpsCounter++;
        while((HAL_GetTick() - currentTick) < frameIntervalMs){
            /*空转，等下一帧播放时机到来*/
        }

        if((HAL_GetTick()-fpsTimerPrev)>=1000){
            printf("FPS:%d\r\n",fpsCounter+1);
            fpsCounter = 0;
            fpsTimerPrev = HAL_GetTick();
        }

    }
}

void videoDelete(uint16_t vidWidth, uint16_t vidHeight, uint16_t FPS, uint16_t frames){
    W25QXX_ChipErase();
    /*
    if(frames == 0){
        printf("Empty chip, Full chip erasing...\r\n");
        W25QXX_ChipErase();
    }else{
        uint32_t amountToDelete = (vidHeight*vidWidth*frames*2)+32; 
        //每像素2字节，一帧大小=长*宽*2，乘以总帧数+文件头大小=总大小
        printf("Existed video file metadata:\r\n");
        printf("Width:%d, Height:%d, FPS:%d, Total frames:%d\r\n",vidWidth,vidHeight,FPS,frames);
        printf("%d bytes data erasing...\r\n",amountToDelete);
        W25QXX_CustomErase(0,amountToDelete);
    }
        */
}