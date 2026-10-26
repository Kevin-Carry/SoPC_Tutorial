#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "xparameters.h"
#include "xil_printf.h"
#include "xaxivdma.h"
#include "xaxivdma_hw.h"
#include "xil_cache.h"
#include "sleep.h"

#define VDMA_DEVICE_ID      XPAR_AXI_VDMA_0_BASEADDR
#define VDMA_BASE           XPAR_AXI_VDMA_0_BASEADDR
#define FRAME_BUFFER_ADDR   0x10000000
#define IMAGE_WIDTH         1280
#define IMAGE_HEIGHT        720
#define PIXEL_BYTES         4
#define NUM_FRAMES          3// 與 VDMA 的 frame buffer 數量一致
#define FRAME_SIZE          (IMAGE_WIDTH * IMAGE_HEIGHT * PIXEL_BYTES)
#define VDMA_SR_ADDR_OFF    (XAXIVDMA_TX_OFFSET + XAXIVDMA_SR_OFFSET)

// 0x00RRGGBB
#define COLOR_RED     0x00FF0000
#define COLOR_GREEN   0x0000FF00
#define COLOR_BLUE    0x000000FF
#define COLOR_WHITE   0x00FFFFFF
#define COLOR_YELLOW  0x00FFFF00
#define COLOR_CYAN    0x0000FFFF
#define COLOR_MAGENTA 0x00FF00FF

#define COLOR_BG      COLOR_RED
#define SQ_SIZE       160          // 方塊邊長 (像素)
#define SPEED_X       7            // 每 frame 移動像素數
#define SPEED_Y       5

static XAxiVdma VdmaInstance;

// 方塊顏色表 (刻意不含紅色，避免和背景相同)
static const uint32_t palette[] = {
    COLOR_WHITE, COLOR_GREEN, COLOR_BLUE, COLOR_YELLOW, COLOR_CYAN, COLOR_MAGENTA
};
#define PALETTE_LEN (sizeof(palette) / sizeof(palette[0]))

// 記錄每個 buffer 上一次畫方塊的位置，下次畫之前要先擦掉
typedef struct { int x, y, valid; } RectPos;
static RectPos lastRect[NUM_FRAMES];

static inline UINTPTR FrameAddr(int idx)
{
    return FRAME_BUFFER_ADDR + (UINTPTR)idx * FRAME_SIZE;
}

// 整張 buffer 填單色
void FillFrame(int idx, uint32_t color)
{
    uint32_t *fb = (uint32_t *)FrameAddr(idx);
    for (uint32_t i = 0; i < IMAGE_WIDTH * IMAGE_HEIGHT; i++) fb[i] = color;
    Xil_DCacheFlushRange(FrameAddr(idx), FRAME_SIZE);
}

// 在指定 buffer 填矩形，並只 flush 有改到的部分
void FillRect(int idx, int x, int y, int w, int h, uint32_t color)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > IMAGE_WIDTH)  w = IMAGE_WIDTH - x;
    if (y + h > IMAGE_HEIGHT) h = IMAGE_HEIGHT - y;
    if (w <= 0 || h <= 0) return;

    for (int r = y; r < y + h; r++) {
        uint32_t *p = (uint32_t *)FrameAddr(idx) + (uint32_t)r * IMAGE_WIDTH + x;
        for (int c = 0; c < w; c++) p[c] = color;
        Xil_DCacheFlushRange((UINTPTR)p, w * sizeof(uint32_t));
    }
}

// 等待 VDMA 完成一個 frame (用 IOC 旗標)，含逾時保護
void WaitFrameDone(void)
{
    //對SR暫存器寫入0x1000清除狀態
    XAxiVdma_WriteReg(VDMA_BASE, VDMA_SR_ADDR_OFF, 0x1000);   // 清除Frame intterrupt
    for (int i = 0; i < 50000; i++) {                         // 最多約 50 ms
        if (XAxiVdma_ReadReg(VDMA_BASE, VDMA_SR_ADDR_OFF) & 0x1000) return;
        usleep(1);
    }
}

int InitVDMA(void)
{
    int Status;
    XAxiVdma_Config *Config;
    XAxiVdma_DmaSetup ReadCfg;
    UINTPTR BufAddrs[XAXIVDMA_MAX_FRAMESTORE];

    Config = XAxiVdma_LookupConfig(VDMA_DEVICE_ID);
    if (!Config) { xil_printf("No VDMA found\r\n"); return XST_FAILURE; }

    Status = XAxiVdma_CfgInitialize(&VdmaInstance, Config, Config->BaseAddress);
    if (Status != XST_SUCCESS) { xil_printf("VDMA init failed\r\n"); return XST_FAILURE; }

    XAxiVdma_Reset(&VdmaInstance, XAXIVDMA_READ);
    while (XAxiVdma_ResetNotDone(&VdmaInstance, XAXIVDMA_READ));

    memset(&ReadCfg, 0, sizeof(ReadCfg));
    ReadCfg.VertSizeInput      = IMAGE_HEIGHT;
    ReadCfg.HoriSizeInput      = IMAGE_WIDTH * PIXEL_BYTES;
    ReadCfg.Stride             = IMAGE_WIDTH * PIXEL_BYTES;
    ReadCfg.EnableCircularBuf  = 0;

    Status = XAxiVdma_DmaConfig(&VdmaInstance, XAXIVDMA_READ, &ReadCfg);
    if (Status != XST_SUCCESS) { xil_printf("Read config failed: %d\r\n", Status); return XST_FAILURE; }

    // 3 個 frame store 各指向獨立的 buffer
    for (int i = 0; i < XAXIVDMA_MAX_FRAMESTORE; i++)
        BufAddrs[i] = FrameAddr(i < NUM_FRAMES ? i : 0);

    Status = XAxiVdma_DmaSetBufferAddr(&VdmaInstance, XAXIVDMA_READ, BufAddrs);
    if (Status != XST_SUCCESS) { xil_printf("Set buffer addr failed: %d\r\n", Status); return XST_FAILURE; }

    Status = XAxiVdma_DmaStart(&VdmaInstance, XAXIVDMA_READ);
    if (Status != XST_SUCCESS) { xil_printf("Start failed: %d\r\n", Status); return XST_FAILURE; }

    // 進入 Park 模式，固定顯示 frame 0，之後由程式決定切換哪一張
    Status = XAxiVdma_StartParking(&VdmaInstance, 0, XAXIVDMA_READ);
    if (Status != XST_SUCCESS) { xil_printf("Start parking failed: %d\r\n", Status); return XST_FAILURE; }

    return XST_SUCCESS;
}

int main(void)
{
    xil_printf("Starting bouncing square...\r\n");

    // 三張 buffer 都先塗滿紅色背景
    for (int i = 0; i < NUM_FRAMES; i++) {
        FillFrame(i, COLOR_BG);
        lastRect[i].valid = 0;
    }

    if (InitVDMA() != XST_SUCCESS) {
        xil_printf("VDMA init error\r\n");
        return -1;
    }

    int x = 100, y = 100;
    int vx = SPEED_X, vy = SPEED_Y;
    int color_idx = 0;
    int disp = 0; // 目前正在顯示的 buffer

    //一開始先顯示Frame buffer 0
    //while迴圈畫buffer 1
    //buffer 0 -> buffer 1 -> buffer 2 -> buffer 0
    while (1) {
        int back = (disp + 1) % NUM_FRAMES;   // 這一輪要畫的 buffer (沒在顯示)

        // 1. 更新位置並處理反彈
        x += vx;
        y += vy;
        int bounced = 0;

        if (x <= 0)                         { x = 0;                        vx = -vx; bounced = 1; }
        if (x + SQ_SIZE >= IMAGE_WIDTH)     { x = IMAGE_WIDTH - SQ_SIZE;    vx = -vx; bounced = 1; }
        if (y <= 0)                         { y = 0;                        vy = -vy; bounced = 1; }
        if (y + SQ_SIZE >= IMAGE_HEIGHT)    { y = IMAGE_HEIGHT - SQ_SIZE;   vy = -vy; bounced = 1; }

        if (bounced) color_idx = (color_idx + 1) % PALETTE_LEN;

        // 2. 在 back buffer 擦掉舊方塊、畫新方塊
        if (lastRect[back].valid)
            FillRect(back, lastRect[back].x, lastRect[back].y, SQ_SIZE, SQ_SIZE, COLOR_BG);
        FillRect(back, x, y, SQ_SIZE, SQ_SIZE, palette[color_idx]);
        lastRect[back].x = x;
        lastRect[back].y = y;
        lastRect[back].valid = 1;

        // 3. 指定等下要顯示的buffer
        XAxiVdma_StartParking(&VdmaInstance, back, XAXIVDMA_READ);
        disp = back;

        // 4. 等前一個 frame 做完，做完後切換顯示到剛剛指定的buffer
        WaitFrameDone();
    }
    return 0;
}
