#include <stdio.h>
#include "xil_printf.h"       
#include "xparameters.h"      
#include "xaxidma.h"          
#include "xgpio.h"            
#include "xil_cache.h"        
#include "xscugic.h"           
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

// dma_out (CPU 寫入按鈕值 -> DDR -> DMA 讀走)
u32 dma_out;

// dma_in (DMA 寫入 -> DDR -> CPU 讀出寫入 LED)
u32 dma_in;

//BTN數值
volatile int BtnPressed = 0;
//DMA 傳輸狀態(傳輸=1，空閒=0)
volatile int TF_busy = 0;  

// ==========================================
// 1. DDR -> DMA 中斷 (發送端)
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
        xil_printf("[DDR -> DMA 中斷] DMA 已成功從 DDR 讀走資料！\r\n");
    }
}

// ==========================================
// 2. DMA -> DDR 中斷 (接收端)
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
        // 5. 接收端 invalidate，強迫 CPU 捨棄舊 Cache 去 DDR 讀取新資料
        Xil_DCacheInvalidateRange((UINTPTR)&dma_in, 4);   
        // 6. 從 dma_in 讀取最新的接收數值
        u32 led_val = dma_in;
        // 點亮 LED
        XGpio_DiscreteWrite(&gpio, 1, led_val);
        xil_printf("[DMA -> DDR 中斷] DMA 已成功將資料寫回 DDR！\r\n");  
    }

    TF_busy = 0;
}

// ==========================================
// 3. GPIO 中斷
// ==========================================
static void GpioIntrHandler(void *Callback) {
    XGpio *GpioInst = (XGpio *)Callback;

    XGpio_InterruptClear(GpioInst, XGPIO_IR_CH2_MASK);

    //檢測DMA傳輸狀態
    if(TF_busy){
        //傳輸中，GPIO中斷不做事
        return;
    }
    else{
        //
        TF_busy = 1;
    }

    u32 BtnValue = XGpio_DiscreteRead(GpioInst, 2);

    // 1. CPU 將資料寫入發送來源
    dma_out = BtnValue;

    // 2. 將 Cache 刷入 DDR
    Xil_DCacheFlushRange((UINTPTR)&dma_out, 4);
    Xil_DCacheFlushRange((UINTPTR)&dma_in, 4);

    // 3. 啟動 DMA
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)&dma_in, 4, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)&dma_out, 4, XAXIDMA_DMA_TO_DEVICE);  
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
        background_counter++;
        xil_printf("[CPU 背景任務] 目前計數值: %d\r\n", background_counter);
        usleep(1000000); 
    }

    return 0; 
}
