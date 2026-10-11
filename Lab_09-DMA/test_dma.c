#include <stdio.h>
#include <string.h>
#include "xil_printf.h"       
#include "xparameters.h"      
#include "xaxidma.h"          
#include "xgpio.h"            
#include "xil_cache.h"        
#include "xscugic.h"          
#include "xil_exception.h"    
#include "sleep.h"            

// ==========================================
// 硬體中斷 ID 定義
// ==========================================
#define INTR_ID_DDR_TO_DMA  (XPAR_FABRIC_AXI_DMA_0_INTR + 32)       
#define INTR_ID_DMA_TO_DDR  (XPAR_FABRIC_AXI_DMA_0_INTR_1 + 32)     
#define INTR_ID_GPIO        (XPAR_FABRIC_AXI_GPIO_0_INTR + 32)      

XAxiDma dma;        
XGpio gpio;         
XScuGic intc;       

// ==========================================
// 宣告傳輸用的緩衝區 (Buffer)
// ==========================================
// dma_out (發送來源：CPU 寫入按鈕值 -> DDR -> DMA 讀走)
u32 dma_out[32] ;  

// dma_in (接收目的地：DMA 寫入 -> DDR -> CPU 讀出寫入 LED)
u32 dma_in[32] ; 

volatile int BtnPressed = 0;  

// ==========================================
// 1. DDR -> DMA 中斷 
// 官方巨集：XAXIDMA_DMA_TO_DEVICE (發送端)
// ==========================================
static void DdrToDmaIntrHandler(void *Callback) {
    XAxiDma *AxiDmaInst = (XAxiDma *)Callback;
    
    u32 IrqStatus = XAxiDma_IntrGetIrq(AxiDmaInst, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrAckIrq(AxiDmaInst, IrqStatus, XAXIDMA_DMA_TO_DEVICE);

    if (!(IrqStatus & XAXIDMA_IRQ_ALL_MASK)) return;
    
    if (IrqStatus & XAXIDMA_IRQ_ERROR_MASK) {
        xil_printf("[DDR -> DMA 中斷] DMA 從 DDR 讀取資料時發生錯誤！\r\n");
        return;
    }
    
    if (IrqStatus & XAXIDMA_IRQ_IOC_MASK) {
        xil_printf("[DDR -> DMA 中斷] DMA 已成功從 DDR (dma_out) 讀走資料！\r\n");
    }
}

// ==========================================
// 2. DMA -> DDR 中斷 
// 官方巨集：XAXIDMA_DEVICE_TO_DMA (接收端)
// ==========================================
static void DmaToDdrIntrHandler(void *Callback) {
    XAxiDma *AxiDmaInst = (XAxiDma *)Callback;
    
    u32 IrqStatus = XAxiDma_IntrGetIrq(AxiDmaInst, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrAckIrq(AxiDmaInst, IrqStatus, XAXIDMA_DEVICE_TO_DMA);

    if (!(IrqStatus & XAXIDMA_IRQ_ALL_MASK)) return;
    
    if (IrqStatus & XAXIDMA_IRQ_ERROR_MASK) {
        xil_printf("[DMA -> DDR 中斷] DMA 寫回 DDR 時發生錯誤！\r\n");
        return;
    }
    
    if (IrqStatus & XAXIDMA_IRQ_IOC_MASK) {
        xil_printf("[DMA -> DDR 中斷] DMA 已成功將資料寫回 DDR (dma_in)！\r\n");

        // 強迫 CPU 放棄 Cache，去 DDR 抓取 dma_in 的最新資料
        Xil_DCacheInvalidateRange((UINTPTR)dma_in, 64);
        
        // 從 dma_in 讀取接收到的數值並點亮 LED
        u32 led_val = *dma_in;
        xil_printf(" -> [同步更新] 從 DDR (dma_in) 讀取數值: 0x%08X，寫入 LED。\r\n", led_val);
        XGpio_DiscreteWrite(&gpio, 1, led_val);
    }
}

// ==========================================
// 3. GPIO 中斷 (按鈕觸發：負責啟動 DMA)
// ==========================================
static void GpioIntrHandler(void *Callback) {
    XGpio *GpioInst = (XGpio *)Callback;
    
    XGpio_InterruptDisable(GpioInst, XGPIO_IR_CH2_MASK);

    u32 BtnValue = XGpio_DiscreteRead(GpioInst, 2);
    xil_printf("\r\n==================================\r\n");
    xil_printf("[GPIO 中斷] 偵測到按鈕按下！數值: 0x%08X\r\n", BtnValue);

    // 1. CPU 將資料寫入發送來源 (dma_out)
    *dma_out = BtnValue;
    
    // 2. 將 Cache 刷入 DDR，確保 DMA 等一下來讀 dma_out 的時候是最新的
    Xil_DCacheFlushRange((UINTPTR)dma_out, 64);
    Xil_DCacheFlushRange((UINTPTR)dma_in, 64);

    xil_printf("[GPIO 中斷] 正在啟動 DMA 搬運...\r\n");

    // 3. 啟動 DMA
    // 接收端：讓硬體寫入 dma_in (DEVICE_TO_DMA)
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)dma_in, 64, XAXIDMA_DEVICE_TO_DMA); 
    // 發送端：讓data從 dma_out 讀出 (DMA_TO_DEVICE)
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)dma_out, 64, XAXIDMA_DMA_TO_DEVICE); 

    BtnPressed = 1; 
    XGpio_InterruptClear(GpioInst, XGPIO_IR_CH2_MASK);
}

// ==========================================
// 中斷系統初始化設定
// ==========================================
int SetupInterruptSystem(XScuGic *IntcInstancePtr, XAxiDma *AxiDmaPtr, XGpio *GpioPtr) {
    XScuGic_Config *IntcConfig = XScuGic_LookupConfig(XPAR_SCUGIC_SINGLE_DEVICE_ID);
    if (!IntcConfig) return XST_FAILURE;
    
    int Status = XScuGic_CfgInitialize(IntcInstancePtr, IntcConfig, IntcConfig->CpuBaseAddress);
    if (Status != XST_SUCCESS) return XST_FAILURE;

    Xil_ExceptionInit();
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT, (Xil_ExceptionHandler)XScuGic_InterruptHandler, IntcInstancePtr);

    XScuGic_Connect(IntcInstancePtr, INTR_ID_DDR_TO_DMA, (Xil_InterruptHandler)DdrToDmaIntrHandler, AxiDmaPtr);
    XScuGic_Connect(IntcInstancePtr, INTR_ID_DMA_TO_DDR, (Xil_InterruptHandler)DmaToDdrIntrHandler, AxiDmaPtr);
    XScuGic_Connect(IntcInstancePtr, INTR_ID_GPIO,       (Xil_InterruptHandler)GpioIntrHandler,     GpioPtr);

    XScuGic_Enable(IntcInstancePtr, INTR_ID_DDR_TO_DMA);
    XScuGic_Enable(IntcInstancePtr, INTR_ID_DMA_TO_DDR);
    XScuGic_Enable(IntcInstancePtr, INTR_ID_GPIO);

    XAxiDma_IntrEnable(AxiDmaPtr, XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrEnable(AxiDmaPtr, XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK, XAXIDMA_DEVICE_TO_DMA);
    XGpio_InterruptEnable(GpioPtr, XGPIO_IR_CH2_MASK);
    XGpio_InterruptGlobalEnable(GpioPtr);

    Xil_ExceptionEnable();
    return XST_SUCCESS;
}

// ==========================================
// 主程式入口
// ==========================================
int main()
{   
    int status;
    xil_printf("\r\n ----- DMA TEST-----\r\n");

    // GPIO 初始化
    status = XGpio_Initialize(&gpio, XPAR_AXI_GPIO_0_BASEADDR);
    if (status != XST_SUCCESS) return XST_FAILURE;
    XGpio_SetDataDirection(&gpio, 1, 0x00); 
    XGpio_SetDataDirection(&gpio, 2, 0xFF); 

    // DMA 初始化
    XAxiDma_Config *dma_cfg = XAxiDma_LookupConfig(XPAR_AXI_DMA_0_BASEADDR);
    if (!dma_cfg) return XST_FAILURE;
    status = XAxiDma_CfgInitialize(&dma, dma_cfg);
    if (status != XST_SUCCESS) return XST_FAILURE;

    // 中斷初始化
    status = SetupInterruptSystem(&intc, &dma, &gpio);
    if (status != XST_SUCCESS) return XST_FAILURE;

    xil_printf("系統初始化完成！CPU 正在背景執行計數器，請隨時按下按鈕...\r\n");

    // 計數器
    int background_counter = 0;

    while (1) {
        if (BtnPressed) {
            // 按鈕按住時，進入無窮迴圈
            while (XGpio_DiscreteRead(&gpio, 2) != 0);
            
            // 按鈕放開
            BtnPressed = 0;
            xil_printf("\r\n[MAIN] 按鈕已放開，系統重新回到計數狀態...\r\n");
            
            XGpio_InterruptClear(&gpio, XGPIO_IR_CH2_MASK);
            XGpio_InterruptEnable(&gpio, XGPIO_IR_CH2_MASK);
            
        } else {
            background_counter++;
            xil_printf("[CPU 背景任務] 目前計數值: %d\r\n", background_counter);
            usleep(1000000); 
        }
    }

    return 0; 
}
