`timescale 1ns / 1ps
// 影像控制：用 4 個 LB（lineBuffer）存像素，湊滿 3 行後輸出 3x3 像素方塊
module imageControl(
input                    i_clk,
input                    i_rst,
input [7:0]              i_pixel_data,       // 輸入像素
input                    i_pixel_data_valid, // 輸入有效
output reg [71:0]        o_pixel_data,       // 輸出 3x3 方塊（9 個像素）
output                   o_pixel_data_valid, // 輸出有效
output reg               o_intr              // 處理完一行時通知 CPU
);

reg [8:0] pixelCounter;          // 這一行寫了幾個像素
reg [1:0] currentWrLineBuffer;   // 現在寫哪個 LB
reg [3:0] lineBuffDataValid;     // 各 LB 的寫入開關
reg [3:0] lineBuffRdData;        // 各 LB 的讀取開關
reg [1:0] currentRdLineBuffer;   // 現在從哪個 LB 開始讀
wire [23:0] lb0data;
wire [23:0] lb1data;
wire [23:0] lb2data;
wire [23:0] lb3data;
reg [8:0] rdCounter;             // 這一行讀了幾次
reg rd_line_buffer;              // 為 1 表示正在讀
reg [11:0] totalPixelCounter;    // 還沒處理的像素數量
reg rdState;

localparam IDLE = 'b0,           // 等待
           RD_BUFFER = 'b1;      // 讀取中

assign o_pixel_data_valid = rd_line_buffer;

// 計算還沒處理的像素：寫入 +1，讀出 -1
always @(posedge i_clk)
begin
    if(i_rst)
        totalPixelCounter <= 0;
    else
    begin
        if(i_pixel_data_valid & !rd_line_buffer)
            totalPixelCounter <= totalPixelCounter + 1;
        else if(!i_pixel_data_valid & rd_line_buffer)
            totalPixelCounter <= totalPixelCounter - 1;
    end
end

// 狀態機：存滿 3 行就開始讀，讀完一行就發中斷
always @(posedge i_clk)
begin
    if(i_rst)
    begin
        rdState <= IDLE;
        rd_line_buffer <= 1'b0;
        o_intr <= 1'b0;
    end
    else
    begin
        case(rdState)
            IDLE:begin
                o_intr <= 1'b0;
                if(totalPixelCounter >= 1536)   // 存滿 3 行（3 x 512）
                begin
                    rd_line_buffer <= 1'b1;     // 開始讀
                    rdState <= RD_BUFFER;
                end
            end
            RD_BUFFER:begin
                if(rdCounter == 511)            // 讀完一行
                begin
                    rdState <= IDLE;
                    rd_line_buffer <= 1'b0;     // 停止讀
                    o_intr <= 1'b1;             // 通知 CPU
                end
            end
        endcase
    end
end

// 計算這一行寫了幾個像素
always @(posedge i_clk)
begin
    if(i_rst)
        pixelCounter <= 0;
    else
    begin
        if(i_pixel_data_valid)
            pixelCounter <= pixelCounter + 1;
    end
end


// 寫滿一行，換下一個 LB
always @(posedge i_clk)
begin
    if(i_rst)
        currentWrLineBuffer <= 0;
    else
    begin
        if(pixelCounter == 511 & i_pixel_data_valid)
            currentWrLineBuffer <= currentWrLineBuffer+1;
    end
end


// 只打開目前要寫的那個 LB
always @(*)
begin
    lineBuffDataValid = 4'h0;
    lineBuffDataValid[currentWrLineBuffer] = i_pixel_data_valid;
end

// 計算這一行讀了幾次
always @(posedge i_clk)
begin
    if(i_rst)
        rdCounter <= 0;
    else
    begin
        if(rd_line_buffer)
            rdCounter <= rdCounter + 1;
    end
end

// 讀完一行，往下換一行讀
always @(posedge i_clk)
begin
    if(i_rst)
    begin
        currentRdLineBuffer <= 0;
    end
    else
    begin
        if(rdCounter == 511 & rd_line_buffer)
            currentRdLineBuffer <= currentRdLineBuffer + 1;
    end
end


// 把 3 個 LB 的輸出接成 3x3 方塊
always @(*)
begin
    case(currentRdLineBuffer)
        0:begin
            o_pixel_data = {lb2data,lb1data,lb0data};   // 用 LB0、LB1、LB2
        end
        1:begin
            o_pixel_data = {lb3data,lb2data,lb1data};   // 用 LB1、LB2、LB3
        end
        2:begin
            o_pixel_data = {lb0data,lb3data,lb2data};   // 用 LB2、LB3、LB0
        end
        3:begin
            o_pixel_data = {lb1data,lb0data,lb3data};   // 用 LB3、LB0、LB1
        end
    endcase
end

// 打開要讀的 3 個 LB，剩下 1 個留著寫新的一行
always @(*)
begin
    case(currentRdLineBuffer)
        0:begin
            lineBuffRdData[0] = rd_line_buffer;
            lineBuffRdData[1] = rd_line_buffer;
            lineBuffRdData[2] = rd_line_buffer;
            lineBuffRdData[3] = 1'b0;
        end
       1:begin
            lineBuffRdData[0] = 1'b0;
            lineBuffRdData[1] = rd_line_buffer;
            lineBuffRdData[2] = rd_line_buffer;
            lineBuffRdData[3] = rd_line_buffer;
        end
       2:begin
             lineBuffRdData[0] = rd_line_buffer;
             lineBuffRdData[1] = 1'b0;
             lineBuffRdData[2] = rd_line_buffer;
             lineBuffRdData[3] = rd_line_buffer;
       end
      3:begin
             lineBuffRdData[0] = rd_line_buffer;
             lineBuffRdData[1] = rd_line_buffer;
             lineBuffRdData[2] = 1'b0;
             lineBuffRdData[3] = rd_line_buffer;
       end
    endcase
end

// 4 個 LB（lineBuffer）
lineBuffer lB0(
    .i_clk(i_clk),
    .i_rst(i_rst),
    .i_data(i_pixel_data),
    .i_data_valid(lineBuffDataValid[0]),
    .o_data(lb0data),
    .i_rd_data(lineBuffRdData[0])
 );

 lineBuffer lB1(
     .i_clk(i_clk),
     .i_rst(i_rst),
     .i_data(i_pixel_data),
     .i_data_valid(lineBuffDataValid[1]),
     .o_data(lb1data),
     .i_rd_data(lineBuffRdData[1])
  );

  lineBuffer lB2(
      .i_clk(i_clk),
      .i_rst(i_rst),
      .i_data(i_pixel_data),
      .i_data_valid(lineBuffDataValid[2]),
      .o_data(lb2data),
      .i_rd_data(lineBuffRdData[2])
   );

   lineBuffer lB3(
       .i_clk(i_clk),
       .i_rst(i_rst),
       .i_data(i_pixel_data),
       .i_data_valid(lineBuffDataValid[3]),
       .o_data(lb3data),
       .i_rd_data(lineBuffRdData[3])
    );

endmodule
