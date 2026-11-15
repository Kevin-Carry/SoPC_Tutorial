`timescale 1 ns/1 ns

module spi_slave(
    input 	 clk,
    input 	 rst,
    input 	 ss,
    input 	 mosi,
    output 	 miso,
    input 	 sck,
    output       ssled,
    output       sckled,
    output 	 done,
    input  [7:0] din,
    output [7:0] dout
  );
 
  reg       mosi_q;
  reg       ss_q;
  reg       sck_q;
  reg       sck_old_q;
  reg [7:0] data_d, data_q;
  reg [7:0] datain_d, datain_q;
  reg       done_d, done_q;
  reg [2:0] bit_ct_d, bit_ct_q;
  reg [7:0] dout_d, dout_q;
  reg       miso_d, miso_q;
 
  assign ssled = ss;
  assign sckled = sck;
  
  assign miso = (ss == 1'b0) ? miso_q : 1'bz;
  assign done = done_q;
  assign dout = dout_q;
 
  always @(*) begin
    miso_d    = miso_q;
    data_d    = data_q;
    done_d    = 1'b0;
    bit_ct_d  = bit_ct_q;
    dout_d    = dout_q;
    datain_d  = datain_q;
 
    if (ss_q) begin                           // if slave select is high (deselcted)
      bit_ct_d = 3'b0;                        // reset bit counter
      datain_d = din;                         // read in data
      miso_d   = din[7];                      // preload output MSB
    end 
    else begin                                // else slave select is low (selected)
      if (!sck_old_q && sck_q) 
      begin                                   // rising edge
        data_d   = {data_q[6:0], mosi_q};     // read data in and shift
        bit_ct_d = bit_ct_q + 1'b1;           // increment the bit counter
        if (bit_ct_q == 3'b111) 
        begin                                 // if we are on the last bit
          dout_d = {data_q[6:0], mosi_q};     // output the byte
          done_d = 1'b1;                      // set transfer done flag
        end
      end 
      else begin
        if (sck_old_q && !sck_q) begin             // falling edge
          datain_d = {datain_q[6:0], datain_q[7]}; // use another independent rotate register
          miso_d = datain_d[7];                    // output MSB
        end
      end
    end
  end
 
  always @(posedge clk) begin
    if (!rst) begin
      done_q 	<= #1 1'b0;
      bit_ct_q	<= #1 3'b0;
      dout_q 	<= #1 8'b0;
      miso_q 	<= #1 din[7];
      datain_q  <= #1 din;
      data_q 	<= #1 8'b0;
      
      sck_q 	<= #1 1'b0;
      sck_old_q	<= #1 1'b0;
      sck_old_q	<= #1 1'b0;
      ss_q 	<= #1 1'b1;
      mosi_q 	<= #1 1'b1;
    end else begin
      done_q 	<= #1 done_d;
      bit_ct_q 	<= #1 bit_ct_d;
      dout_q 	<= #1 dout_d;
      miso_q 	<= #1 miso_d;
      datain_q  <= #1 datain_d;
      data_q 	<= #1 data_d;
      
      sck_q 	<= #1 sck;
      sck_old_q	<= #1 sck_q;
      ss_q 	<= #1 ss;
      mosi_q 	<= #1 mosi;
    end
  end
 
endmodule

