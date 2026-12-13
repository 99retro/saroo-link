// netuart.v against what a NetLink program does with its 16550. Prints "netuart test: pass" or stops at the
// first thing that is not as expected.
`timescale 1ns/1ps
module tb;
	reg clk = 0, nreset = 0, ss_rd = 0, ss_wr = 0, st_data_rd = 0, st_data_wr = 0, st_stat_wr = 0;
	reg [2:0] ss_reg = 0;
	reg [7:0] ss_din = 0;
	reg [15:0] st_din = 0;
	wire [7:0] ss_dout;
	wire [15:0] st_data, st_stat;
	wire ss_irq, enabled;
	netuart dut(clk, nreset, ss_rd, ss_wr, ss_reg, ss_din, ss_dout, ss_irq, st_data_rd, st_data_wr, st_stat_wr, st_din, st_data, st_stat, enabled);
	always #5 clk = ~clk;

	integer i, checks = 0;
	reg [7:0] got;
	reg [15:0] got16;
	localparam RBR = 0, IER = 1, IIR = 2, LCR = 3, MCR = 4, LSR = 5, MSR = 6, SCR = 7;

	task expect_(input [255:0] what, input [31:0] a, input [31:0] b);
		begin
			checks = checks + 1;
			if (a !== b) begin $display("FAIL %0s: %h, expected %h", what, a, b); $finish; end
		end
	endtask
	task ss_write(input [2:0] r, input [7:0] v);   // strobes spaced like bus cycles
		begin @(negedge clk); ss_reg = r; ss_din = v; ss_wr = 1; @(negedge clk); ss_wr = 0; repeat (3) @(negedge clk); end
	endtask
	task ss_read(input [2:0] r);
		begin @(negedge clk); ss_reg = r; ss_rd = 1; @(negedge clk); ss_rd = 0; got = ss_dout; repeat (3) @(negedge clk); end
	endtask
	task st_push(input [7:0] v);
		begin @(negedge clk); st_din = v; st_data_wr = 1; @(negedge clk); st_data_wr = 0; @(negedge clk); end
	endtask
	task st_pop;
		begin @(negedge clk); st_data_rd = 1; @(negedge clk); st_data_rd = 0; got16 = st_data; @(negedge clk); end
	endtask
	task st_lines(input [15:0] v);
		begin @(negedge clk); st_din = v; st_stat_wr = 1; @(negedge clk); st_stat_wr = 0; repeat (2) @(negedge clk); end
	endtask

	initial begin
		repeat (3) @(negedge clk); nreset = 1;
		// after reset: off, nothing waiting, room to write, no interrupt
		expect_("off after reset", enabled, 0);
		ss_read(LSR); expect_("LSR after reset", got, 8'h60);
		ss_read(IIR); expect_("IIR after reset", got, 8'h01);
		expect_("stat after reset", st_stat, {9'd256, 7'd0});
		st_lines(16'h8003);                       // on, DSR and CTS
		expect_("on", enabled, 1);
		ss_read(MSR); expect_("MSR: DSR CTS and their deltas", got, 8'h33);
		ss_read(MSR); expect_("MSR: deltas gone once read", got, 8'h30);

		// scratch, divisor latch behind LCR bit 7, FIFO bits in IIR
		ss_write(SCR, 8'ha5); ss_read(SCR); expect_("SCR", got, 8'ha5);
		ss_write(LCR, 8'h83); ss_write(RBR, 8'h0c); ss_write(IER, 8'h00);
		ss_read(RBR); expect_("DLL", got, 8'h0c);
		st_pop; expect_("a divisor is not a byte to send", got16, 0);
		ss_write(LCR, 8'h03); ss_read(LCR); expect_("LCR", got, 8'h03);
		ss_write(IIR, 8'h01); ss_read(IIR); expect_("FIFO bits", got, 8'hc1);

		// the Saturn sends "AT\r": the STM32 sees three bytes, in order, then none
		ss_write(RBR, "A"); ss_write(RBR, "T"); ss_write(RBR, 8'h0d);
		ss_read(LSR); expect_("LSR with bytes on their way", got, 8'h20);
		st_pop; expect_("first", got16, {1'b1, 7'b0, 8'h41});
		st_pop; expect_("second", got16, {1'b1, 7'b0, 8'h54});
		st_pop; expect_("third", got16, {1'b1, 7'b0, 8'h0d});
		st_pop; expect_("none", got16[15], 0);
		ss_read(LSR); expect_("LSR all sent", got, 8'h60);

		// the modem answers "OK": data ready, read in order, gone
		st_push("O"); st_push("K");
		expect_("room", st_stat[15:7], 254);
		ss_read(LSR); expect_("data ready", got[0], 1);
		ss_read(RBR); expect_("O", got, "O");
		ss_read(RBR); expect_("K", got, "K");
		ss_read(LSR); expect_("no more data", got[0], 0);
		ss_read(RBR); expect_("empty reads 0", got, 0);

		// receive interrupt: there while a byte waits
		ss_write(IER, 8'h01);
		expect_("no irq yet", ss_irq, 0);
		st_push(8'h55);
		expect_("irq on data", ss_irq, 1);
		ss_read(IIR); expect_("IIR says data", got, 8'hc4);
		ss_read(RBR); expect_("the byte", got, 8'h55);
		expect_("irq gone", ss_irq, 0);

		// transmit interrupt: on enabling it, answered by IIR; then one per byte written
		ss_write(IER, 8'h02);
		expect_("irq: room to write", ss_irq, 1);
		ss_read(IIR); expect_("IIR says room", got, 8'hc2);
		expect_("answered by reading IIR", ss_irq, 0);
		ss_write(RBR, "x");
		expect_("again after a byte", ss_irq, 1);
		ss_read(IIR);
		// fill the FIFO: 256 fit, THRE goes, one more is not kept; room comes back when the STM32 takes one
		st_pop;
		for (i = 0; i < 256; i = i + 1) ss_write(RBR, i);
		ss_read(LSR); expect_("no room", got[5], 0);
		ss_read(IIR); expect_("and no interrupt for it", got[3:0], 1);
		ss_write(RBR, 8'hee);
		st_pop; expect_("oldest first", got16, {1'b1, 7'b0, 8'h00});
		ss_read(LSR); expect_("room again", got[5], 1);
		expect_("and its interrupt", ss_irq, 1);
		for (i = 1; i < 256; i = i + 1) begin st_pop; expect_("in order", got16, {1'b1, 7'b0, i[7:0]}); end
		st_pop; expect_("the one too many was dropped", got16, 0);
		ss_read(LSR); expect_("all sent", got[6:5], 3);

		// the other FIFO full: the STM32 sees no room and a push is not kept
		ss_write(IER, 8'h00);
		for (i = 0; i < 256; i = i + 1) st_push(8'h80 + i);
		expect_("no room towards the Saturn", st_stat[15:7], 0);
		st_push(8'hff);
		for (i = 0; i < 256; i = i + 1) begin ss_read(RBR); expect_("in order", got, (8'h80 + i) & 8'hff); end
		ss_read(LSR); expect_("and nothing after", got[0], 0);
		expect_("all the room back", st_stat[15:7], 256);

		// a FIFO that empties and fills at every step, the read and the write pointers side by side: the byte
		// written last clock is the one read (the RAM has not shown it yet); taken and given in the same clock
		for (i = 0; i < 40; i = i + 1) begin st_push(i + 1); ss_read(RBR); expect_("straight through", got, i + 1); end
		st_push(8'h11); st_push(8'h22);
		@(negedge clk); ss_reg = RBR; ss_rd = 1; st_din = 8'h33; st_data_wr = 1;
		@(negedge clk); ss_rd = 0; st_data_wr = 0; got = ss_dout; @(negedge clk);
		expect_("taken while another is given", got, 8'h11);
		expect_("two left", st_stat[15:7], 254);
		ss_read(RBR); expect_("then the second", got, 8'h22);
		@(negedge clk); ss_reg = RBR; ss_rd = 1; st_din = 8'h44; st_data_wr = 1;   // down to one, which is replaced
		@(negedge clk); ss_rd = 0; st_data_wr = 0; got = ss_dout; @(negedge clk);
		expect_("the last one out as a new one comes in", got, 8'h33);
		ss_read(RBR); expect_("and the new one is next", got, 8'h44);
		ss_read(LSR); expect_("empty", got[0], 0);
		// and read on the very clock after it was written, alone and with the one before it leaving
		@(negedge clk); st_din = 8'h77; st_data_wr = 1;
		@(negedge clk); st_data_wr = 0; ss_reg = RBR; ss_rd = 1;
		@(negedge clk); ss_rd = 0; got = ss_dout; @(negedge clk);
		expect_("read the clock after it was written", got, 8'h77);
		st_push(8'h55);
		@(negedge clk); ss_reg = RBR; ss_rd = 1; st_din = 8'h66; st_data_wr = 1;
		@(negedge clk); st_data_wr = 0; got = ss_dout;                            // ss_rd stays: the next one at once
		@(negedge clk); ss_rd = 0; expect_("one out, one in", got, 8'h55); got = ss_dout; @(negedge clk);
		expect_("and that one out on the next clock", got, 8'h66);
		st_push(8'h01); st_push(8'h02); st_push(8'h03);                           // three that the RAM already holds,
		@(negedge clk); ss_reg = RBR; ss_rd = 1;                                  // read on three clocks in a row
		@(negedge clk); got = ss_dout; expect_("back to back, first", got, 8'h01);
		@(negedge clk); got = ss_dout; expect_("second", got, 8'h02);
		@(negedge clk); ss_rd = 0; got = ss_dout; expect_("third", got, 8'h03); @(negedge clk);
		ss_read(LSR); expect_("empty again", got[0], 0);
		for (i = 0; i < 40; i = i + 1) begin ss_write(RBR, 8'ha0 + i); st_pop; expect_("straight through, the other way", got16, {1'b1, 7'b0, 8'ha0 + i[7:0]}); end

		// modem lines: carrier comes up, interrupt when enabled, answered by reading MSR; ring counts when it ends
		ss_write(IER, 8'h08);
		st_lines(16'h800b);                       // DCD too
		expect_("irq on carrier", ss_irq, 1);
		ss_read(IIR); expect_("IIR says modem", got, 8'hc0);
		ss_read(MSR); expect_("MSR", got, 8'hb8);
		expect_("answered", ss_irq, 0);
		st_lines(16'h800f); ss_read(MSR); expect_("ringing: no delta yet", got, 8'hf0);
		st_lines(16'h800b); ss_read(MSR); expect_("ring ended", got, 8'hb4);

		// DTR and RTS reach the STM32
		ss_write(MCR, 8'h03);
		expect_("DTR RTS", st_stat[1:0], 2'b11);

		// switched off: no interrupt whatever is pending
		ss_write(IER, 8'h01); st_push(8'h01);
		expect_("irq while on", ss_irq, 1);
		st_lines(16'h0000);
		expect_("none while off", ss_irq, 0);

		$display("netuart test: pass (%0d checks)", checks);
		$finish;
	end
	initial begin #2000000; $display("FAIL: timeout"); $finish; end
endmodule
