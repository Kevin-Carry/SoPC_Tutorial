#include <stdio.h>
#include "platform.h"
#include "xil_printf.h"
#include "xil_io.h"         // 提供 Xil_Out32 直接讀寫硬體暫存器的功能
#include "xparameters.h"    // 提供 Vivado 硬體匯出時自動產生的硬體位址定義

// 如果 xparameters.h 中沒有這個巨集，您可以自行定義您的自訂 IP 基底位址
// #define MY_IP_BASEADDR 0x43C00000 

int main()
{
	s8 Ch;
	int exitflag = 1;

    print("################################ \n\r");
    print("      Blink LED Application (PS Direct Write) \n\r");
    print("################################ \n\r");

   	while (exitflag)
   	{
   		print("************************************************ \n\r");
   		print("Press '1' to Start Blink LED TEST \n\r");
   		print("Press '0' to Stop Blink LED TEST \n\r");
   		print("************************************************ \n\r");

   		Ch = inbyte();
   		xil_printf("Choice  :: %c \n\r", Ch);

   		if(Ch == '1')
   		{
            // 使用 Xil_Out32 直接透過 PS 的 AXI 介面寫入 32-bit 資料
            // 參數 1: 目標暫存器位址 (基底位址 + 偏移量，這裡偏移量為 0)
            // 參數 2: 欲寫入的數值 (1 代表啟動)
   			Xil_Out32(XPAR_BLINK_0_BASEADDR, 1);
            
            // 另一種純 C 語言指標的寫法 (與 Xil_Out32 效果相同)：
            // *(volatile u32 *)(XPAR_BLINK_0_S00_AXI_BASEADDR) = 1;
            
   			exitflag = 1;
   		}
   		else if (Ch == '0')
   		{
            // 寫入數值 0 代表停止
   			Xil_Out32(XPAR_BLINK_0_BASEADDR, 0);
   			exitflag = 1;
   		}
   		else
   		{
   			exitflag = 0;
   		}
   	}

   	print("################################ \n\r");
   	print("      Bye Blink LED Application  \n\r");
   	print("################################ \n\r");

    print("Successfully ran Blink LED application\n\r");

    return 0;
}
