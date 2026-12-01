`timescale 1ns / 1ps
// 卷積：把 3x3 方塊的 9 個像素加起來除以 9（平均 → 模糊效果）
module conv(
input        i_clk,
input [71:0] i_pixel_data,             // 3x3 方塊（9 個像素）
input        i_pixel_data_valid,       // 輸入有效
output reg [7:0] o_convolved_data,     // 輸出像素
output reg   o_convolved_data_valid    // 輸出有效
    );

integer i;
reg [7:0] kernel [8:0];       // 9 個權重
reg [15:0] multData[8:0];     // 乘完的結果
reg [15:0] sumDataInt;        // 加總（暫時）
reg [15:0] sumData;           // 加總結果
reg multDataValid;
reg sumDataValid;
reg convolved_data_valid;

// 權重全部設成 1
initial
begin
    for(i=0;i<9;i=i+1)
    begin
        kernel[i] = 1;
    end
end

// 第 1 步：每個像素乘上權重
always @(posedge i_clk)
begin
    for(i=0;i<9;i=i+1)
    begin
        multData[i] <= kernel[i]*i_pixel_data[i*8+:8];
    end
    multDataValid <= i_pixel_data_valid;
end


// 第 2 步：9 個結果加起來
always @(*)
begin
    sumDataInt = 0;
    for(i=0;i<9;i=i+1)
    begin
        sumDataInt = sumDataInt + multData[i];
    end
end

always @(posedge i_clk)
begin
    sumData <= sumDataInt;
    sumDataValid <= multDataValid;
end

// 第 3 步：除以 9 得到平均
always @(posedge i_clk)
begin
    o_convolved_data <= sumData/9;
    o_convolved_data_valid <= sumDataValid;
end

endmodule
