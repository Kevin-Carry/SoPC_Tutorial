/*
* ioctl.c - 提供使用者在終端機操作的應用程式
*
* 它的作用是透過 ioctl (Input/Output Control) 系統呼叫，
* 將使用者的控制指令發送給底層的驅動程式 (blink.c)。
*/

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h> 		/* 提供 open 相關的常數 (如 O_RDWR) */
#include <unistd.h> 	/* 提供 exit 與 close 函式 */
#include <sys/ioctl.h> 	/* 提供 ioctl 系統呼叫 */

#include "blink.h" // 包含與驅動程式共用的巨集定義 (如 IOCTL_ON_LED, DEVICE_FILE_NAME 等)

/*
* 封裝 ioctl 呼叫的函式
*/

// 這個函式負責發送「開啟 LED」的指令給驅動程式
void ioctl_ON_LED(int file_desc)
{
	int ret_val;
	// 透過 ioctl 將 IOCTL_ON_LED 指令送入指定的裝置檔案 (file_desc)
	ret_val = ioctl(file_desc, IOCTL_ON_LED, NULL);
	// 如果回傳值小於 0，代表發生錯誤 (可能驅動沒接好或權限不足)
	if (ret_val < 0)
	{
		printf("ioctl_ON_LED failed:%d\n", ret_val);
		exit(-1); // 強制結束程式
	}
}

// 這個函式負責發送「關閉 LED」的指令給驅動程式
void ioctl_OFF_LED(int file_desc)
{
	int ret_val;
	// 透過 ioctl 將 IOCTL_STOP_LED 指令送入指定的裝置檔案
	ret_val = ioctl(file_desc, IOCTL_STOP_LED,NULL);
	// 錯誤處理
	if (ret_val < 0)
	{
		printf("ioctl_OFF_LED failed:%d\n", ret_val);
		exit(-1);
	}
}

/*
* 主程式 - 負責顯示選單與呼叫對應的 ioctl 函式
*/
int main()
{
	int Choice;         // 用來儲存使用者的輸入選項
	int exitflag = 1;   // 控制 while 迴圈是否繼續執行的旗標
	int file_desc;      // 儲存開啟裝置檔案後的 File Descriptor (檔案描述符)


	printf("################################ \n\r");
	printf("      Blink LED Application  \n\r");
	printf("################################ \n\r");
	
	// 嘗試開啟驅動程式所建立的裝置檔案 (DEVICE_FILE_NAME)
	// O_RDWR 代表以可讀可寫模式開啟，O_SYNC 代表同步 I/O
	file_desc = open(DEVICE_FILE_NAME, O_RDWR | O_SYNC);
	
	// 如果開啟失敗 (例如模組沒掛載、node 沒建立或沒有 root 權限)
	if (file_desc < 0) 
	{
		printf("Can't open device file: %s\n", DEVICE_FILE_NAME);
		exit(-1); // 報錯並結束
	}
	
	// 進入無限迴圈，直到 exitflag 被設為 0
	while (exitflag)
	{
		// 印出文字互動選單
		printf("************************************************ \n\r");
		printf("Press '1' to Start Blink LED TEST \n\r"); // 輸入 1 亮燈
		printf("Press '0' to Stop Blink LED TEST \n\r");  // 輸入 0 關燈
		printf("Press '2' to Quit this TEST \n\r");       // 輸入 2 離開程式
		printf("************************************************ \n\r");
		
		// 讀取使用者輸入的數字
		scanf("%d", &Choice);
		printf("Choice  :: %d \n\r", Choice);
		
		// 根據使用者的選擇執行動作
		if(Choice == 1)
		{
			ioctl_ON_LED(file_desc); // 呼叫亮燈函式
			exitflag = 1;            // 繼續迴圈
		}
		else if (Choice == 0)
		{
			ioctl_OFF_LED(file_desc); // 呼叫關燈函式
			exitflag = 1;             // 繼續迴圈
		}
		else
		{
			// 如果輸入其他數字 (如 2)，則將旗標設為 0 以跳出迴圈
			exitflag = 0;
		}
	}

	// 程式結束前，關閉裝置檔案，釋放系統資源
	close(file_desc);
	
	printf("################################ \n\r");
	printf("      Bye Blink LED Application  \n\r");
	printf("################################ \n\r");
	
	return 0; // 程式正常結束
}
