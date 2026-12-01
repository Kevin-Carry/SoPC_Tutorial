`timescale 1ns / 1ps
// 頂層：像素進來 → 組 3x3 方塊 → 算平均 → 存進 FIFO → 送出去
module imageProcessTop(
input   axi_clk,
input   axi_reset_n,      // 重置（0 有效）
//slave interface：收像素
input   i_data_valid,
input [7:0] i_data,
output  o_data_ready,
//master interface：送出結果
output  o_data_valid,
output [7:0] o_data,
input   i_data_ready,
//interrupt
output  o_intr            // 處理完一行時通知 CPU

    );

wire [71:0] pixel_data;
wire pixel_data_valid;
wire axis_prog_full;      // FIFO 快滿了
wire [7:0] convolved_data;
wire convolved_data_valid;

// FIFO 快滿時，暫停收資料
assign o_data_ready = !axis_prog_full;

// 存像素、組成 3x3 方塊
imageControl IC(
    .i_clk(axi_clk),
    .i_rst(!axi_reset_n),
    .i_pixel_data(i_data),
    .i_pixel_data_valid(i_data_valid),
    .o_pixel_data(pixel_data),
    .o_pixel_data_valid(pixel_data_valid),
    .o_intr(o_intr)
  );

// 算平均
 conv conv(
     .i_clk(axi_clk),
     .i_pixel_data(pixel_data),
     .i_pixel_data_valid(pixel_data_valid),
     .o_convolved_data(convolved_data),
     .o_convolved_data_valid(convolved_data_valid)
 );

// 輸出 FIFO（Vivado 的 FIFO IP），暫存結果再送出去
 outputBuffer OB (
   .wr_rst_busy(),
   .rd_rst_busy(),
   .s_aclk(axi_clk),
   .s_aresetn(axi_reset_n),
   .s_axis_tvalid(convolved_data_valid),
   .s_axis_tready(),
   .s_axis_tdata(convolved_data),
   .m_axis_tvalid(o_data_valid),
   .m_axis_tready(i_data_ready),
   .m_axis_tdata(o_data),
   .axis_prog_full(axis_prog_full)
 );

endmodule
