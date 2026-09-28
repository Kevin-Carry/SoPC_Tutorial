#include <stdio.h>
#include "platform.h"
#include "xil_printf.h"
#include "xil_io.h"         
#include "xparameters.h"    
#include "sleep.h"          
#include "xuartps_hw.h"     // 新增：提供直接存取 UART 狀態與緩衝區的巨集

#define GPIO_LED_OFFSET 0
#define GPIO_BTN_OFFSET 4
#define GPIO_SW_OFFSET 8

int main()
{
    u8 Ch; // 注意：XUartPs_ReadReg 回傳的是無號 8 位元
    u32 button_data = 0;
    u32 switch_data = 0;

    print("################################ \n\r");
    print(" Continuous GPIO & Blink LED    \n\r");
    print("################################ \n\r");
    print("Press '1' to Turn ON LED \n\r");
    print("Press '0' to Turn OFF LED \n\r");
    print("Press 'q' to Quit program \n\r");
    print("-------------------------------- \n\r");

    // 進入無窮迴圈，同時執行「讀取 GPIO」與「偵測 UART 輸入」
    while(1) 
    {
        // 1. 持續讀取並顯示 SW 與 BTN 狀態
        button_data = Xil_In32(XPAR_MY_AXI_GPIO_0_BASEADDR + GPIO_BTN_OFFSET);
        switch_data = Xil_In32(XPAR_MY_AXI_GPIO_0_BASEADDR + GPIO_SW_OFFSET);
        
        // 使用 \r 讓游標回到行首，實現動態更新畫面而不洗版
        xil_printf("Current SW: %u | BTN: %u \r", switch_data, button_data);

        // 2. 非阻塞式偵測 UART (鍵盤) 是否有收到資料
        // STDIN_BASEADDRESS 預設定義在 xparameters.h 中，指向 PS 的 UART0 或 UART1
        if (XUartPs_IsReceiveData(STDIN_BASEADDRESS)) 
        {
            // 如果接收緩衝區不為空，立刻將資料讀取出來
            Ch = XUartPs_ReadReg(STDIN_BASEADDRESS, XUARTPS_FIFO_OFFSET);

            if (Ch == '1') 
            {
                // 寫入 1 點亮 LED
                Xil_Out32(XPAR_BLINK_0_BASEADDR, 1);
                xil_printf("\033[2K\rLED ON! \n\r");
            } 
            else if (Ch == '0') 
            {
                // 寫入 0 關閉 LED
                Xil_Out32(XPAR_BLINK_0_BASEADDR, 0);
                xil_printf("\033[2K\rLED OFF! \n\r");
            } 
            else if (Ch == 'q') 
            {
                // 收到 'q' 則打破迴圈結束程式
                print("\033[2K\r\n\rQuitting program...\n\r");
                break; 
            }
        }
        
        // 3. 延遲 100,000 微秒 (0.1秒)，保護終端機免於因資料更新過快而崩潰
        usleep(100000); 
    }

    print("################################ \n\r");
    print("Bye Blink LED Application  \n\r");
    print("################################ \n\r");

    return 0;
}
