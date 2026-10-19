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

// 變數定義
XAxiDma dma;    
XGpio gpio;        
XScuGic intc;

u32 dma_out;
u32 dma_in;

// DMA 傳輸狀態(傳輸中=1，空閒=0)
volatile int TF_busy = 0;  

// ==========================================
// DMA 讀取DDR資料 中斷處理常式
// ==========================================
static void DdrToDmaIntrHandler(void *DmaInstanceRef) {
    XAxiDma *AxiDmaInst = (XAxiDma *)DmaInstanceRef;
    
    // 獲取中斷狀態並確認 (Acknowledge) 中斷，告訴硬體「我收到中斷了」
    u32 IrqStatus = XAxiDma_IntrGetIrq(AxiDmaInst, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrAckIrq(AxiDmaInst, IrqStatus, XAXIDMA_DMA_TO_DEVICE);

    //如果沒有任何相關中斷發生，則直接返回
    if (!(IrqStatus & XAXIDMA_IRQ_ALL_MASK)) return;
    
    //檢查是否發生錯誤中斷
    if (IrqStatus & XAXIDMA_IRQ_ERROR_MASK) {
        xil_printf("[DDR -> DMA 中斷] DMA 從 DDR 讀取資料時發生錯誤！\r\n");
        return;
    }
    
    //檢查是否為傳輸完成(IOC)中斷
    if (IrqStatus & XAXIDMA_IRQ_IOC_MASK) {
        xil_printf("[DDR -> DMA 中斷] DMA 已成功從 DDR 讀走資料！\r\n");
    }
}


// ==========================================
// DMA寫入資料到DDR 中斷處理常式
// ==========================================
static void DmaToDdrIntrHandler(void *DmaInstanceRef) {

    XAxiDma *AxiDmaInst = (XAxiDma *)DmaInstanceRef;
    
    // 獲取並確認DMA中斷狀態
    u32 IrqStatus = XAxiDma_IntrGetIrq(AxiDmaInst, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_IntrAckIrq(AxiDmaInst, IrqStatus, XAXIDMA_DEVICE_TO_DMA);
    
    // 檢查是否有錯誤發生
    if (IrqStatus & XAXIDMA_IRQ_ERROR_MASK) {
        xil_printf("[DMA -> DDR 中斷] DMA 寫回 DDR 時發生錯誤！\r\n");
        //發生錯誤時也將 Busy 狀態清除
        TF_busy = 0;
        return;
    }
    
    // 若傳輸成功，則進行資料處理
    if (IrqStatus & XAXIDMA_IRQ_IOC_MASK) {
        // CPU 捨棄 Cache 中的舊資料，去 DDR 讀取最新的結果。
        Xil_DCacheInvalidateRange((UINTPTR)&dma_in, 4);   
        
        // LED讀取最新接收到的資料
        u32 led_val = dma_in;
        
        // 將收到的數值寫入 GPIO ，點亮對應的 LED
        XGpio_DiscreteWrite(&gpio, 1, led_val);
        xil_printf("[DMA -> DDR 中斷] DMA 已成功將資料寫回 DDR！\r\n");  
    }

    //傳輸整個完成，將 Busy 狀態解除
    TF_busy = 0;
}


// ==========================================
// GPIO 中斷處理常式 (按鈕觸發)
// ==========================================
static void GpioIntrHandler(void *GpioInstanceRef) {
    XGpio *GpioInst = (XGpio *)GpioInstanceRef;

    //清除 GPIO 的中斷狀態，避免中斷一直卡住重複觸發
    XGpio_InterruptClear(GpioInst, XGPIO_IR_CH2_MASK);

    //檢查 DMA 是否正在傳輸中
    if(TF_busy){
        // 若 DMA 正在忙碌，則本次按鈕點擊不做事，直接退出
        return;
    }
    else{
        // 若空閒，將狀態設為忙碌，執行後面的程式
        TF_busy = 1;
    }

    // 讀取按鈕的數值
    u32 BtnValue = XGpio_DiscreteRead(GpioInst, 2);

    // 將按鈕數值放入dma_out
    dma_out = BtnValue;

    //把 Cache 的資料放進 DDR
    Xil_DCacheFlushRange((UINTPTR)&dma_out, 4);
    
    // (可選) 在啟動 DMA 接收前，先把接收端 Cache 也 Flush，確保環境乾淨
    Xil_DCacheFlushRange((UINTPTR)&dma_in, 4);

    //DMA 傳輸
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)&dma_in, 4, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_SimpleTransfer(&dma, (UINTPTR)&dma_out, 4, XAXIDMA_DMA_TO_DEVICE);  
}


// ==========================================
// 中斷系統初始化設定
// ==========================================
int SetupInterruptSystem(XScuGic *IntcInstancePtr, XAxiDma *AxiDmaPtr, XGpio *GpioPtr) {
    // 1. 查找硬體設計中 GIC 的設定參數
    XScuGic_Config *IntcConfig = XScuGic_LookupConfig(XPAR_SCUGIC_SINGLE_DEVICE_ID);
    if (!IntcConfig) return XST_FAILURE;
    
    // 2. 初始化 GIC
    int Status = XScuGic_CfgInitialize(IntcInstancePtr, IntcConfig, IntcConfig->CpuBaseAddress);
    if (Status != XST_SUCCESS) return XST_FAILURE;

    // 3. 初始化並註冊 ARM 處理器的例外處理機制 (Exception)
    Xil_ExceptionInit();
    Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT, (Xil_ExceptionHandler)XScuGic_InterruptHandler, IntcInstancePtr);

    // 4. 將特定硬體的中斷 ID 與我們撰寫的 Handler 綁定，並傳遞硬體指標 (AxiDmaPtr / GpioPtr) 作為參數
    XScuGic_Connect(IntcInstancePtr, INTR_ID_DDR_TO_DMA, (Xil_InterruptHandler)DdrToDmaIntrHandler, AxiDmaPtr);
    XScuGic_Connect(IntcInstancePtr, INTR_ID_DMA_TO_DDR, (Xil_InterruptHandler)DmaToDdrIntrHandler, AxiDmaPtr);
    XScuGic_Connect(IntcInstancePtr, INTR_ID_GPIO,       (Xil_InterruptHandler)GpioIntrHandler,     GpioPtr);

    // 5. 告訴中斷控制器 (GIC) 開始監聽這三個中斷來源
    XScuGic_Enable(IntcInstancePtr, INTR_ID_DDR_TO_DMA);
    XScuGic_Enable(IntcInstancePtr, INTR_ID_DMA_TO_DDR);
    XScuGic_Enable(IntcInstancePtr, INTR_ID_GPIO);

    // 6. 在周邊裝置 (DMA 和 GPIO) 的暫存器層級中啟用中斷
    // 啟用 DMA 發送與接收的「完成 (IOC)」及「錯誤 (ERROR)」中斷
    XAxiDma_IntrEnable(AxiDmaPtr, XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrEnable(AxiDmaPtr, XAXIDMA_IRQ_IOC_MASK | XAXIDMA_IRQ_ERROR_MASK, XAXIDMA_DEVICE_TO_DMA);
    
    // 啟用 GPIO 通道 2 (按鈕) 的中斷，並開啟 GPIO 全局中斷
    XGpio_InterruptEnable(GpioPtr, XGPIO_IR_CH2_MASK);
    XGpio_InterruptGlobalEnable(GpioPtr);

    // 7. 啟動 ARM 處理器接收中斷的總開關
    Xil_ExceptionEnable();
    return XST_SUCCESS;
}


// ==========================================
// 主程式入口 (Main)
// ==========================================
int main()
{   
    int status;
    xil_printf("\r\n ----- DMA TEST-----\r\n");

    // GPIO 初始化
    status = XGpio_Initialize(&gpio, XPAR_AXI_GPIO_0_BASEADDR);
    if (status != XST_SUCCESS) return XST_FAILURE;
    // GPIO 方向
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
        usleep(1000000); // 暫停 1 秒
    }

    return 0; 
}
