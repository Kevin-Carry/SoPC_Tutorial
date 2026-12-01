`timescale 1ns / 1ps
// LB（lineBuffer）：存一行像素（512 個），每次讀出相鄰 3 個像素
module lineBuffer(
input                  i_clk,
input                  i_rst,
input   [7:0]          i_data,       // 寫入的像素
input                  i_data_valid, // 為 1 時寫入
output  [23:0]         o_data,       // 輸出相鄰 3 個像素
input                  i_rd_data     // 為 1 時讀指標往右移一格
);

reg [7:0] line [511:0]; // 存一行像素
reg [8:0] wrPntr;       // 寫指標
reg [8:0] rdPntr;       // 讀指標

// 寫入像素
always @(posedge i_clk)
begin
    if(i_data_valid)
        line[wrPntr] <= i_data;
end

// 寫一個，寫指標 +1
always @(posedge i_clk)
begin
    if(i_rst)
        wrPntr <= 'd0;
    else if(i_data_valid)
        wrPntr <= wrPntr+1;
end

// 一次輸出 3 個相鄰像素
assign o_data = {line[rdPntr],line[rdPntr+1],line[rdPntr+2]};

// 讀一次，讀指標 +1
always @(posedge i_clk)
begin
    if(i_rst)
        rdPntr <= 'd0;
    else if(i_rd_data)
        rdPntr <= rdPntr + 'd1;
end


endmodule
