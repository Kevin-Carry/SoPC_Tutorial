#include "xaxidma.h"
#include "xparameters.h"
#include "sleep.h"
#include "xil_cache.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xil_exception.h"
#include "xscugic.h"
#include "xuartps.h"
#include "imageData.h"

#define IMG_WIDTH    512
#define IMG_HEIGHT   512
#define IMAGE_SIZE   (IMG_WIDTH * IMG_HEIGHT)
#define TOTAL_LINES  (IMG_HEIGHT + 2)   /* 多送 2 行把 IP 內的 line buffer 推出來 */

//---- 中斷 ID ----
#define IMGIP_INTR_ID      61   /* 影像處理 IP 的 o_intr      */
#define DMA_S2MM_INTR_ID   62   /* AXI DMA 的 s2mm_introut   */

/* ---- Base address ---- */
#define UART_BASEADDR   XPAR_XUARTPS_0_BASEADDR
#define DMA_BASEADDR    XPAR_XAXIDMA_0_BASEADDR
#define GIC_BASEADDR    XPAR_XSCUGIC_0_BASEADDR

static XScuGic IntcInstance;
static XAxiDma myDma;
static XUartPs myUart;

static volatile int done = 0;

/* 處理結果放這裡*/
static u8 outData[IMAGE_SIZE] __attribute__((aligned(64)));
/* 影像結束後補送的全 0 行 */
static u8 zeroLine[IMG_WIDTH] __attribute__((aligned(64)));

static void imageProcISR(void *CallBackRef);
static void dmaReceiveISR(void *CallBackRef);
static u32  checkIdle(UINTPTR baseAddress, u32 offset);

/*
 * 初始化所有周邊：UART、AXI DMA、GIC，並註冊兩個中斷
 * 成功回傳 XST_SUCCESS，任何一步失敗回傳 XST_FAILURE
 */
static int systemInit(void)
{
	int status;
	XUartPs_Config *myUartConfig;
	XAxiDma_Config *myDmaConfig;
	XScuGic_Config *IntcConfig;

	/* ---------- UART ---------- */
	myUartConfig = XUartPs_LookupConfig(UART_BASEADDR);
	if (myUartConfig == NULL) {
		xil_printf("Uart config not found\r\n");
		return XST_FAILURE;
	}
	status = XUartPs_CfgInitialize(&myUart, myUartConfig, myUartConfig->BaseAddress);
	if (status != XST_SUCCESS) {
		xil_printf("Uart initialization failed...\r\n");
		return XST_FAILURE;
	}
	status = XUartPs_SetBaudRate(&myUart, 115200);
	if (status != XST_SUCCESS) {
		xil_printf("Baudrate init failed....\r\n");
		return XST_FAILURE;
	}

	/* ---------- DMA ---------- */
	myDmaConfig = XAxiDma_LookupConfig(DMA_BASEADDR);
	if (myDmaConfig == NULL) {
		xil_printf("DMA config not found\r\n");
		return XST_FAILURE;
	}
	status = XAxiDma_CfgInitialize(&myDma, myDmaConfig);
	if (status != XST_SUCCESS) {
		xil_printf("DMA initialization failed\r\n");
		return XST_FAILURE;
	}
	XAxiDma_IntrEnable(&myDma, XAXIDMA_IRQ_IOC_MASK, XAXIDMA_DEVICE_TO_DMA);

	/* ---------- 中斷控制器 (GIC) ---------- */
	IntcConfig = XScuGic_LookupConfig(GIC_BASEADDR);
	if (IntcConfig == NULL) {
		xil_printf("GIC config not found\r\n");
		return XST_FAILURE;
	}
	status = XScuGic_CfgInitialize(&IntcInstance, IntcConfig, IntcConfig->CpuBaseAddress);
	if (status != XST_SUCCESS) {
		xil_printf("Interrupt controller initialization failed..\r\n");
		return XST_FAILURE;
	}

	/* 影像處理 IP 的中斷（rising edge） */
	XScuGic_SetPriorityTriggerType(&IntcInstance, IMGIP_INTR_ID, 0xA0, 3);
	status = XScuGic_Connect(&IntcInstance, IMGIP_INTR_ID,
				 (Xil_InterruptHandler)imageProcISR, (void *)&myDma);
	if (status != XST_SUCCESS) {
		xil_printf("imgIP interrupt connection failed\r\n");
		return XST_FAILURE;
	}
	XScuGic_Enable(&IntcInstance, IMGIP_INTR_ID);

	/* DMA 接收完成中斷（rising edge） */
	XScuGic_SetPriorityTriggerType(&IntcInstance, DMA_S2MM_INTR_ID, 0xA1, 3);
	status = XScuGic_Connect(&IntcInstance, DMA_S2MM_INTR_ID,
				 (Xil_InterruptHandler)dmaReceiveISR, (void *)&myDma);
	if (status != XST_SUCCESS) {
		xil_printf("DMA interrupt connection failed\r\n");
		return XST_FAILURE;
	}
	XScuGic_Enable(&IntcInstance, DMA_S2MM_INTR_ID);

	/* ---------- 把 GIC 掛到 CPU 例外處理 ---------- */
	Xil_ExceptionInit();
	Xil_ExceptionRegisterHandler(XIL_EXCEPTION_ID_INT,
				     (Xil_ExceptionHandler)XScuGic_InterruptHandler,
				     (void *)&IntcInstance);
	Xil_ExceptionEnable();

	return XST_SUCCESS;
}

int main(void)
{
	int status;
	u32 totalTransmittedBytes = 0;
	u32 transmittedBytes = 0;

	if (systemInit() != XST_SUCCESS) {
		xil_printf("System initialization failed\r\n");
		return -1;
	}

	/* ---------- 啟動傳輸 ---------- */
	/* 先開接收：收回整張處理後的影像 */
	status = XAxiDma_SimpleTransfer(&myDma, (UINTPTR)outData, IMAGE_SIZE,
					XAXIDMA_DEVICE_TO_DMA);
	if (status != XST_SUCCESS) {
		xil_printf("DMA receive start failed\r\n");
		return -1;
	}
	/* 再送出前 4 行，填滿 IP 的 line buffer */
	status = XAxiDma_SimpleTransfer(&myDma, (UINTPTR)imageData, 4 * IMG_WIDTH,
					XAXIDMA_DMA_TO_DEVICE);
	if (status != XST_SUCCESS) {
		xil_printf("DMA send start failed\r\n");
		return -1;
	}

	/* 其餘各行由 imageProcISR 逐行送出，等接收完成 */
	while (!done) {
	}

	/* ---------- 由 UART 把結果送回 PC ---------- */
	while (totalTransmittedBytes < IMAGE_SIZE) {
		transmittedBytes = XUartPs_Send(&myUart, &outData[totalTransmittedBytes], 1);
		totalTransmittedBytes += transmittedBytes;
		usleep(1000);
	}

	return 0;
}

/* 讀 DMA 狀態暫存器的 Idle 位元（offset 0x4 = MM2S status） */
static u32 checkIdle(UINTPTR baseAddress, u32 offset)
{
	return XAxiDma_ReadReg(baseAddress, offset) & XAXIDMA_IDLE_MASK;
}

/* IP 處理完一行 -> 再送下一行 */
static void imageProcISR(void *CallBackRef)
{
	static int i = 4;          /* 前 4 行已在 main 送出 */
	XAxiDma *dma = (XAxiDma *)CallBackRef;

	/* 等上一筆 MM2S 傳輸結束 */
	while (checkIdle(dma->RegBase, 0x4) == 0) {
	}

	if (i < TOTAL_LINES) {
		if (i < IMG_HEIGHT) {
			XAxiDma_SimpleTransfer(dma, (UINTPTR)&imageData[i * IMG_WIDTH],
					       IMG_WIDTH, XAXIDMA_DMA_TO_DEVICE);
		} else {
			/* 超過影像範圍：送全 0 行，把最後幾行結果推出來 */
			XAxiDma_SimpleTransfer(dma, (UINTPTR)zeroLine,
					       IMG_WIDTH, XAXIDMA_DMA_TO_DEVICE);
		}
		i++;
	}

}

/* 整張影像接收完成 */
static void dmaReceiveISR(void *CallBackRef)
{
	XAxiDma *dma = (XAxiDma *)CallBackRef;

	XAxiDma_IntrDisable(dma, XAXIDMA_IRQ_IOC_MASK, XAXIDMA_DEVICE_TO_DMA);
	XAxiDma_IntrAckIrq(dma, XAXIDMA_IRQ_IOC_MASK, XAXIDMA_DEVICE_TO_DMA);
	done = 1;
	XAxiDma_IntrEnable(dma, XAXIDMA_IRQ_IOC_MASK, XAXIDMA_DEVICE_TO_DMA);
}
