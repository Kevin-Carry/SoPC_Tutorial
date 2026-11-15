#include "xparameters.h"	/* SDK generated parameters */
#include "xplatform_info.h"
#include "xspips.h"		/* SPI device driver */
#include "xil_printf.h"
#include <xgpio.h>
#include <xil_types.h>

#define SPI_Slave_SELECT_0	0x00 //選擇PS_SPI的SS_0當作Slave

int SpiPsFlashPolledExample(XSpiPs *SpiInstancePtr, UINTPTR BaseAddress);

static XSpiPs SpiInstance;

u8 ReadBuffer[1];
u8 WriteBuffer[1];
int main(void)
{
    XGpio io_0;
    u32 data_out = 0;
    u32 data_in = 0;

	//初始化GPIO
    XGpio_Initialize(&io_0, XPAR_AXI_GPIO_0_BASEADDR);	
	//set GPIO1 output
    XGpio_SetDataDirection(&io_0, 1, 0x0);
	//set GPIO2 input
    XGpio_SetDataDirection(&io_0, 2, 0xF);	
    //資料(0x65)放在GPIO1，當作slave要傳遞的資料
	XGpio_DiscreteWrite(&io_0, 1, 0x65);

    int Status;
	xil_printf("SPI PS Polled Example Test Start!\r\n");

	//SPI處理函式
	Status = SpiPsFlashPolledExample(&SpiInstance, XPAR_XSPIPS_0_BASEADDR);

	//Slave接收到的資料
	data_out = XGpio_DiscreteRead(&io_0, 1);
	//Slave傳送的資料
    data_in = XGpio_DiscreteRead(&io_0, 2);
	//顯示GPIO的資料
    xil_printf("Slave -> Master (GPIO1) in Hex: 0x%x \r\n", data_out);
    xil_printf("Master -> Slave (GPIO2) in Hex: 0x%x \r\n", data_in);

	if (Status != XST_SUCCESS) {
		xil_printf("SPI PS Polled Example Test Failed\r\n");
		return XST_FAILURE;
	}

	xil_printf("Successfully ran SPI PS Polled Example Test\r\n");
	return XST_SUCCESS;
}

int SpiPsFlashPolledExample(XSpiPs *SpiInstancePtr, UINTPTR BaseAddress)
{
	int Status;
	XSpiPs_Config *SpiConfig;

	//SPI設定初始化
	SpiConfig = XSpiPs_LookupConfig(BaseAddress);
	if (NULL == SpiConfig) {
		return XST_FAILURE;
	}
	//SPI初始化
	Status = XSpiPs_CfgInitialize(SpiInstancePtr, SpiConfig,
				      SpiConfig->BaseAddress);
	if (Status != XST_SUCCESS) {
		return XST_FAILURE;
	}
	
	//檢查PS_SPI是否正常運作
	Status = XSpiPs_SelfTest(SpiInstancePtr);
	if (Status != XST_SUCCESS) {
		return XST_FAILURE;
	}
    xil_printf("SPI SelfTest Success!!\r\n");

	//設定SPI工作模式
	XSpiPs_SetOptions(SpiInstancePtr, XSPIPS_MANUAL_START_OPTION | \
			  XSPIPS_MASTER_OPTION | XSPIPS_FORCE_SSELECT_OPTION);
	
	//設定SPI速度
	XSpiPs_SetClkPrescaler(SpiInstancePtr, XSPIPS_CLK_PRESCALE_64);

	//PS_SPI送出data
	WriteBuffer[0] = (u8)(0xAA);
	//創建一個空間，存取slave傳回來的data
	ReadBuffer[0] = (u8)(0x00);
	
	//PS_SPI 傳送Data
	xil_printf("Send data: %x\r\n", WriteBuffer[0]);
	//選擇PS_SPI的SS_0當作Slave
	XSpiPs_SetSlaveSelect(SpiInstancePtr, SPI_Slave_SELECT_0);
	
	//SPI傳送data
	XSpiPs_PolledTransfer(SpiInstancePtr, WriteBuffer, ReadBuffer, 1);
	
	xil_printf("Received data: %x\r\n", ReadBuffer[0]);

	return XST_SUCCESS;
}

