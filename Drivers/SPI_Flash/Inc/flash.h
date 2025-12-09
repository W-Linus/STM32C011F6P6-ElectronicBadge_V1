#ifndef _W25QXX_H_
#define _W25QXX_H_

#include "stm32c0xx_hal.h"
#include "string.h"
#include "stdio.h"

#define W25QXX_CS_GPIO_Port     GPIOA
#define W25QXX_CS_GPIO_Pin      GPIO_PIN_5

#define W25QXX_CS_H() HAL_GPIO_WritePin(W25QXX_CS_GPIO_Port, W25QXX_CS_GPIO_Pin, GPIO_PIN_SET)	//片选取消
#define W25QXX_CS_L() HAL_GPIO_WritePin(W25QXX_CS_GPIO_Port, W25QXX_CS_GPIO_Pin, GPIO_PIN_RESET)	//片选选中

#define W25QXX_SPI_PORT hspi1
extern SPI_HandleTypeDef W25QXX_SPI_PORT;

#define W25QXX_PAGE_SIZE	256			//页大小256字节
#define W25QXX_SECTOR_SIZE	4096	//扇区大小4096字节

#define W25QXX_START_ADDR	(uint32_t )0x000000		//起始地址
#define W25QXX_END_ADDR		(uint32_t )0x7FFFFF		//结束地址

#define W25QXX_GBK_ADDR	(uint32_t )0x000000     //字库起始地址

//状态位
#define W25QXX_BUSY			0x01	//忙位
#define W25QXX_WEL			0x02	//写保护位

void W25QXX_InitConfig(void);
uint16_t W25QXX_GetID(void);
void W25QXX_SectorErase(uint32_t addr);
void W25QXX_BlockErase(uint32_t addr);
void W25QXX_ChipErase(void);
void W25QXX_CustomErase(uint32_t addr, uint32_t len);
void W25QXX_WriteData(uint32_t addr,uint8_t *data,uint32_t size);
void W25QXX_ReadData(uint32_t addr,uint8_t *data,uint16_t size);
uint16_t W25QXX_ReadWriteHalfWord(uint16_t halfWord);
#endif
