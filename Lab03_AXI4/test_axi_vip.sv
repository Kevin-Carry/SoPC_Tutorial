`timescale 1ns / 1ps

// 匯入標準 AXI VIP 套件
import axi_vip_pkg::*;
// 匯入 Vivado 自動為該 VIP 實例生成的特定套件
import test_axi_vip_axi_vip_0_0_pkg::*;

module tb_test_axi_vip();

    // 宣告輸入與輸出訊號
    logic sys_clock;
    logic reset_rtl;
    wire [3:0] leds_4bits;
    logic [1:0] sw_2bits;

    // 宣告 AXI VIP Master Agent
    test_axi_vip_axi_vip_0_0_mst_t master_agent;

    // 變數宣告
    xil_axi_resp_t resp;
    xil_axi_ulong  base_addr = 32'h4000_0000;
    xil_axi_ulong  addr;
    bit [31:0]     data;

    // 實例化 Block Design 的 Wrapper
    test_axi_vip_wrapper UUT (
        .sys_clock(sys_clock),
        .reset_rtl(reset_rtl),
        .leds_4bits_tri_io(leds_4bits),
        .sws_2bits_tri_i(sw_2bits)
    );
    
    // 產生 Clock (150MHz)
    initial begin
        sys_clock = 0;
        forever #3.333 sys_clock = ~sys_clock;
    end

    // 產生 Reset 訊號
    initial begin
        reset_rtl = 0;
        sw_2bits = 2'b00;
        #300;
        reset_rtl = 1;
    end

    // 測試流程
    initial begin
        // 1. 建立並連接 Master Agent 到 Block Design 中的 VIP 介面
        master_agent = new("master_agent", UUT.test_axi_vip_i.axi_vip_0.inst.IF);
        
        // 2. 啟動 Agent
        master_agent.start_master();

        // 3. 等待 Reset 釋放
        wait (reset_rtl == 1'b1);
        #50;
        
        // ==============================================================
        // 初始化設定：方向控制 (TRIS)
        // ==============================================================
        
        // --- 將 GPIO Channel 1 (LED) 方向設定為輸出 ---
        addr = 4; // TRIS 暫存器偏移位址為 0x04
        data = 0; // 0 代表 Output
        $display("[%0t] Configuring GPIO Ch1 (LED) as Output...", $time);
        master_agent.AXI4LITE_WRITE_BURST(base_addr + addr, 0, data, resp);
        
        // --- 將 GPIO Channel 2 (Switch) 方向設定為輸入 ---
        addr = 12; // Channel 2 TRIS 暫存器偏移位址為 0x0C (十進位的 12)
        data = 3; // 1 代表 Input, ...0000_0011
        $display("[%0t] Configuring GPIO Ch2 (SW) as Input...", $time);
        master_agent.AXI4LITE_WRITE_BURST(base_addr + addr, 0, data, resp);

        // ==============================================================
        // 執行讀寫操作 (Transactions)
        // ==============================================================

        // 測試 1: 寫入 LED
        #100ns;
        addr = 0; // Channel 1 DATA
        data = 1;
        $display("[%0t] Turning ON LED...", $time);
        master_agent.AXI4LITE_WRITE_BURST(base_addr + addr, 0, data, resp);

        // 測試 2: 偵測 Switch 狀態 (00, 01, 10, 11)
        addr = 8; // Channel 2 DATA 偏移位址為 0x08
        
        // 模擬切換為 2'b00 並讀取
        #100ns;
        sw_2bits = 2'b00; // 在模擬環境中改變實體訊號
        #10ns;            // 等待訊號穩定進入 AXI GPIO
        master_agent.AXI4LITE_READ_BURST(base_addr + addr, 0, data, resp); // 發送讀取指令
        $display("[%0t] Read SW Status: Expected = 00, Actual Read = %0b", $time, data[1:0]);

        // 模擬切換為 2'b01 並讀取
        #100ns;
        sw_2bits = 2'b01; 
        #10ns;            
        master_agent.AXI4LITE_READ_BURST(base_addr + addr, 0, data, resp);
        $display("[%0t] Read SW Status: Expected = 01, Actual Read = %0b", $time, data[1:0]);

        // 模擬切換為 2'b10 並讀取
        #100ns;
        sw_2bits = 2'b10; 
        #10ns;            
        master_agent.AXI4LITE_READ_BURST(base_addr + addr, 0, data, resp);
        $display("[%0t] Read SW Status: Expected = 10, Actual Read = %0b", $time, data[1:0]);

        // 模擬切換為 2'b11 並讀取
        #100ns;
        sw_2bits = 2'b11; 
        #10ns;            
        master_agent.AXI4LITE_READ_BURST(base_addr + addr, 0, data, resp);
        $display("[%0t] Read SW Status: Expected = 11, Actual Read = %0b", $time, data[1:0]);

        // 測試 3: 寫入關閉 LED
        #100ns;
        addr = 0;
        data = 0;
        $display("[%0t] Turning OFF LED...", $time);
        master_agent.AXI4LITE_WRITE_BURST(base_addr + addr, 0, data, resp);

        #200ns;
        $display("Simulation Finished.");
        $finish;
    end

endmodule
