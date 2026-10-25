#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "xparameters.h"
#include "xil_printf.h"
#include "xaxivdma.h"
#include "xaxivdma_hw.h"
#include "xil_cache.h"
#include "sleep.h"

// 定義硬體基址與影像參數
#define VDMA_DEVICE_ID      XPAR_AXI_VDMA_0_BASEADDR
#define VDMA_BASE           XPAR_AXI_VDMA_0_BASEADDR
#define FRAME_BUFFER_ADDR   0x10000000              // 影像資料存放的 DDR 記憶體起始位址
#define IMAGE_WIDTH         1280                    // 720p 寬度
#define IMAGE_HEIGHT        720                     // 720p 高度
#define PIXEL_BYTES         4                       // RGB888 / ARGB，每個像素佔 4 Bytes (32-bit)
#define NUM_FRAMES          3                       // 使用 3 個 Frame Buffer (三重緩衝)，避免畫面撕裂
#define FRAME_SIZE          (IMAGE_WIDTH * IMAGE_HEIGHT * PIXEL_BYTES) // 單一張畫面的記憶體大小
#define VDMA_SR_ADDR_OFF    (XAXIVDMA_TX_OFFSET + XAXIVDMA_SR_OFFSET)  // 讀取通道狀態暫存器的偏移位址

// 定義 32-bit (0x00RRGGBB) 的色彩代碼
#define COLOR_RED     0x00FF0000
#define COLOR_GREEN   0x0000FF00
#define COLOR_BLUE    0x000000FF
#define COLOR_WHITE   0x00FFFFFF
#define COLOR_YELLOW  0x00FFFF00
#define COLOR_CYAN    0x0000FFFF
#define COLOR_MAGENTA 0x00FF00FF

// 定義動畫參數
#define COLOR_BG      COLOR_RED    // 背景顏色設定為紅色
#define SQ_SIZE       160          // 彈跳方塊的邊長 (160x160 像素)
#define SPEED_X       7            // 方塊每次更新在 X 軸移動的像素距離 (水平速度)
#define SPEED_Y       5            // 方塊每次更新在 Y 軸移動的像素距離 (垂直速度)

static XAxiVdma VdmaInstance;      // VDMA 驅動實體變數

// 定義方塊碰撞後要切換的顏色陣列 (刻意排除與背景相同的紅色)
static const uint32_t palette[] = {
    COLOR_WHITE, COLOR_GREEN, COLOR_BLUE, COLOR_YELLOW, COLOR_CYAN, COLOR_MAGENTA
};
#define PALETTE_LEN (sizeof(palette) / sizeof(palette[0])) // 計算陣列長度

// 定義結構來記錄「上一張畫面」中方塊的座標，用於下一回合擦除舊方塊
typedef struct { int x, y, valid; } RectPos;
static RectPos lastRect[NUM_FRAMES]; // 為 3 個 Buffer 各自獨立記錄上一次的方塊位置

// 內聯函式：根據索引值 (0, 1, 2) 計算對應 Frame Buffer 的實體記憶體位址
static inline UINTPTR FrameAddr(int idx)
{
    return FRAME_BUFFER_ADDR + (UINTPTR)idx * FRAME_SIZE;
}

// 將指定的 Frame Buffer 整張塗成單一顏色 (用於初始化背景)
void FillFrame(int idx, uint32_t color)
{
    uint32_t *fb = (uint32_t *)FrameAddr(idx);
    for (uint32_t i = 0; i < IMAGE_WIDTH * IMAGE_HEIGHT; i++) fb[i] = color;
    
    // 【關鍵】：CPU 寫入的資料會先存在 Cache，必須 Flush 才能推到 DDR 讓 VDMA 讀取
    Xil_DCacheFlushRange(FrameAddr(idx), FRAME_SIZE);
}

// 在指定的 Frame Buffer 中畫出一個特定大小的矩形
void FillRect(int idx, int x, int y, int w, int h, uint32_t color)
{
    // 邊界檢查：防止座標超出螢幕範圍導致記憶體溢位 (Crash)
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > IMAGE_WIDTH)  w = IMAGE_WIDTH - x;
    if (y + h > IMAGE_HEIGHT) h = IMAGE_HEIGHT - y;
    if (w <= 0 || h <= 0) return; // 如果方塊完全在畫面外則不畫

    // 逐行填入方塊顏色的迴圈
    for (int r = y; r < y + h; r++) {
        // 計算該行像素在記憶體中的絕對指標位置
        uint32_t *p = (uint32_t *)FrameAddr(idx) + (uint32_t)r * IMAGE_WIDTH + x;
        for (int c = 0; c < w; c++) p[c] = color; // 將顏色數值寫入連續的記憶體
        
        // 為了效能，只 Flush 「有被修改到的這段記憶體」，而不是整張畫面
        Xil_DCacheFlushRange((UINTPTR)p, w * sizeof(uint32_t));
    }
}

// 輪詢等待 VDMA 完成一次畫面傳輸，這能讓迴圈的更新頻率鎖定在螢幕更新率 (如 60fps)
void WaitFrameDone(void)
{
    // 向狀態暫存器寫入 0x1000 以清除中斷旗標 (IOC: Interrupt On Complete)
    XAxiVdma_WriteReg(VDMA_BASE, VDMA_SR_ADDR_OFF, 0x1000);   
    
    // 最多等待約 50 毫秒，防止硬體卡死導致軟體陷入無窮迴圈
    for (int i = 0; i < 50000; i++) {
        // 讀取狀態，如果 0x1000 位元被硬體舉起，代表一個 Frame 已傳輸完畢，即可離開迴圈
        if (XAxiVdma_ReadReg(VDMA_BASE, VDMA_SR_ADDR_OFF) & 0x1000) return;
        usleep(1); // 暫停 1 微秒，降低 CPU 負載
    }
}

// 初始化並啟動 VDMA 硬體
int InitVDMA(void)
{
    int Status;
    XAxiVdma_Config *Config;
    XAxiVdma_DmaSetup ReadCfg;
    UINTPTR BufAddrs[XAXIVDMA_MAX_FRAMESTORE];

    // 1. 查找與初始化硬體設定
    Config = XAxiVdma_LookupConfig(VDMA_DEVICE_ID);
    if (!Config) { xil_printf("No VDMA found\r\n"); return XST_FAILURE; }

    Status = XAxiVdma_CfgInitialize(&VdmaInstance, Config, Config->BaseAddress);
    if (Status != XST_SUCCESS) { xil_printf("VDMA init failed\r\n"); return XST_FAILURE; }

    // 2. 軟體重置 VDMA 讀取通道，確保從乾淨狀態開始
    XAxiVdma_Reset(&VdmaInstance, XAXIVDMA_READ);
    while (XAxiVdma_ResetNotDone(&VdmaInstance, XAXIVDMA_READ));

    // 3. 設定讀取參數 (解析度與像素大小)
    memset(&ReadCfg, 0, sizeof(ReadCfg));
    ReadCfg.VertSizeInput      = IMAGE_HEIGHT;
    ReadCfg.HoriSizeInput      = IMAGE_WIDTH * PIXEL_BYTES;
    ReadCfg.Stride             = IMAGE_WIDTH * PIXEL_BYTES;
    ReadCfg.EnableCircularBuf  = 1; // 啟用循環緩衝

    Status = XAxiVdma_DmaConfig(&VdmaInstance, XAXIVDMA_READ, &ReadCfg);
    if (Status != XST_SUCCESS) { xil_printf("Read config failed: %d\r\n", Status); return XST_FAILURE; }

    // 4. 將 3 個獨立的 Buffer 位址綁定到 VDMA 的 Framestore 暫存器
    for (int i = 0; i < XAXIVDMA_MAX_FRAMESTORE; i++)
        BufAddrs[i] = FrameAddr(i < NUM_FRAMES ? i : 0);

    Status = XAxiVdma_DmaSetBufferAddr(&VdmaInstance, XAXIVDMA_READ, BufAddrs);
    if (Status != XST_SUCCESS) { xil_printf("Set buffer addr failed: %d\r\n", Status); return XST_FAILURE; }

    // 5. 啟動 VDMA 讀取傳輸
    Status = XAxiVdma_DmaStart(&VdmaInstance, XAXIVDMA_READ);
    if (Status != XST_SUCCESS) { xil_printf("Start failed: %d\r\n", Status); return XST_FAILURE; }

    // 6. 進入 Park 模式：強制 VDMA 不斷重複讀取 Buffer 0 (顯示第一張靜態畫面)，等待後續程式下達切換指令
    Status = XAxiVdma_StartParking(&VdmaInstance, 0, XAXIVDMA_READ);
    if (Status != XST_SUCCESS) { xil_printf("Start parking failed: %d\r\n", Status); return XST_FAILURE; }

    return XST_SUCCESS;
}

int main(void)
{
    xil_printf("Starting bouncing square...\r\n");

    // 遊戲初始化：將 3 個 Buffer 都塗滿紅色背景，並重置方塊紀錄
    for (int i = 0; i < NUM_FRAMES; i++) {
        FillFrame(i, COLOR_BG);
        lastRect[i].valid = 0;
    }

    if (InitVDMA() != XST_SUCCESS) {
        xil_printf("VDMA init error\r\n");
        return -1;
    }

    // 設定方塊的初始座標與速度
    int x = 100, y = 100;
    int vx = SPEED_X, vy = SPEED_Y;
    int color_idx = 0;                  // 初始方塊顏色索引 (指向白色)
    int disp = 0;                       // 記錄 VDMA 目前正在將哪個 Buffer 顯示在螢幕上

    // 主繪圖迴圈 (不斷計算座標、畫圖、切換畫面)
    while (1) {
        // 決定 CPU 這一回合要在哪個「未被顯示」的 Buffer 上畫圖 (Back Buffer)
        // 例如：若螢幕正在播 0，我們就在 1 上面畫圖
        int back = (disp + 1) % NUM_FRAMES;   

        // 1. 更新下一幀的方塊座標，並偵測邊界碰撞
        x += vx;
        y += vy;
        int bounced = 0; // 碰撞標記

        // 若撞到左邊或右邊界，就將 X 速度反轉 (vx = -vx)，並標示已碰撞
        if (x <= 0)                         { x = 0;                        vx = -vx; bounced = 1; }
        if (x + SQ_SIZE >= IMAGE_WIDTH)     { x = IMAGE_WIDTH - SQ_SIZE;    vx = -vx; bounced = 1; }
        // 若撞到上邊或下邊界，就將 Y 速度反轉
        if (y <= 0)                         { y = 0;                        vy = -vy; bounced = 1; }
        if (y + SQ_SIZE >= IMAGE_HEIGHT)    { y = IMAGE_HEIGHT - SQ_SIZE;   vy = -vy; bounced = 1; }

        // 如果發生反彈，切換到陣列中的下一個顏色
        if (bounced) color_idx = (color_idx + 1) % PALETTE_LEN;

        // 2. 進行繪圖更新 (在 Back Buffer 上操作)
        // 2a. 先把「上一輪在這個 Buffer 畫的舊方塊」用背景色 (紅色) 蓋掉
        if (lastRect[back].valid)
            FillRect(back, lastRect[back].x, lastRect[back].y, SQ_SIZE, SQ_SIZE, COLOR_BG);
            
        // 2b. 在新的座標位置，畫上新的顏色方塊
        FillRect(back, x, y, SQ_SIZE, SQ_SIZE, palette[color_idx]);
        
        // 2c. 記錄這回合畫的座標，留給未來擦除用
        lastRect[back].x = x;
        lastRect[back].y = y;
        lastRect[back].valid = 1;

        // 3. 透過 Parking 模式，告訴 VDMA 顯示剛剛畫好的這張 Buffer (Flip / 翻頁)
        XAxiVdma_StartParking(&VdmaInstance, back, XAXIVDMA_READ);
        disp = back; // 更新當前顯示的索引

        // 4. 等待硬體掃描完整張畫面 (V-Sync 鎖定)
        // 確保 CPU 不會畫得比螢幕更新還快，避免畫面撕裂，也能讓移動速度一致
        WaitFrameDone();
    }
    return 0;
}
