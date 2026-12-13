// The whole SSMaster.v with the NetLink UART patched in, driven as the Saturn's A-bus and the STM32's FSMC
// drive it: is the UART where the Saturn expects it, on the right half of the bus, reachable from the STM32 at
// 0x30/0x32, silent while switched off, and are the cartridge's own registers where they were.
// Needs Altera's simulation models (altera_mf.v, from a Quartus install): make top SIMLIB=<folder with it>.
`timescale 1ns/1ps
module top_tb;
	reg clk50 = 0, st_gpio0 = 0;
	reg ss_fc1 = 1, ss_cs0 = 1, ss_cs1 = 1, ss_cs2 = 1, ss_rd = 1, ss_wr0 = 1, ss_wr1 = 1;
	reg [23:0] ss_addr = 0;
	reg [15:0] ss_drive = 0; reg ss_driving = 0;
	wire [15:0] ss_data = ss_driving ? ss_drive : 16'hzzzz;
	reg st_cs = 1, st_rd = 1, st_wr = 1, st_ale = 0;
	reg [7:0] st_addr = 0;
	reg [15:0] st_drive = 0; reg st_driving = 0;
	wire [15:0] st_ad = st_driving ? st_drive : 16'hzzzz;
	wire [15:0] sd_dq;
	wire ss_irq, ss_wait, st_wait;

	SSMaster dut(
		.CLK_50M(clk50), .SD_DQ(sd_dq),
		.SS_MCLK(1'b0), .SS_RST(1'b1), .SS_SCLK(1'b0),
		.SS_FC0(1'b1), .SS_FC1(ss_fc1), .SS_TIM0(1'b1), .SS_TIM1(1'b1), .SS_TIM2(1'b1), .SS_AAS(1'b1),
		.SS_ADDR(ss_addr), .SS_DATA(ss_data), .SS_CS0(ss_cs0), .SS_CS1(ss_cs1), .SS_CS2(ss_cs2), .SS_RD(ss_rd), .SS_WR0(ss_wr0), .SS_WR1(ss_wr1),
		.SS_WAIT(ss_wait), .SS_IRQ(ss_irq),
		.ST_CLK(1'b0), .ST_AD(st_ad), .ST_ADDR(st_addr), .ST_CS(st_cs), .ST_RD(st_rd), .ST_WR(st_wr), .ST_BL0(1'b0), .ST_BL1(1'b0), .ST_ALE(st_ale), .ST_WAIT(st_wait),
		.ST_GPIO0(st_gpio0), .ST_GPIO3(1'b0), .ST_MCLK(1'b0), .ST_BCK(1'b0), .ST_LRCK(1'b0), .ST_SDO(1'b0), .EPCS_DO(1'b0)
	);
	always #10 clk50 = ~clk50;

	integer checks = 0;
	reg [15:0] got;
	task expect_(input [255:0] what, input [31:0] a, input [31:0] b);
		begin
			checks = checks + 1;
			if (a !== b) begin $display("FAIL %0s: %h, expected %h", what, a, b); $finish; end
		end
	endtask

	// The STM32's multiplexed bus: the address while ALE is low, latched as it rises, then the data.
	task st_write(input [7:0] regaddr, input [15:0] v);
		begin
			st_cs = 0; st_addr = 0; st_drive = regaddr >> 1; st_driving = 1; st_ale = 0; #20;
			st_ale = 1; #5; st_drive = v; st_wr = 0; #80; st_wr = 1; #10; st_driving = 0; st_cs = 1; #40;
		end
	endtask
	task st_read(input [7:0] regaddr);
		begin
			st_cs = 0; st_addr = 0; st_drive = regaddr >> 1; st_driving = 1; st_ale = 0; #20;
			st_ale = 1; #5; st_driving = 0; st_rd = 0; #80; got = st_ad; st_rd = 1; st_cs = 1; #40;
		end
	endtask
	// The Saturn's A-bus, CS2 (0x25800000): a byte at an odd address is the low half of the bus.
	task ss_write(input [23:0] a, input [15:0] v);
		begin
			ss_addr = a; ss_drive = v; ss_driving = 1; #10; ss_cs2 = 0; ss_wr1 = 0; ss_wr0 = 0; #120; ss_wr1 = 1; ss_wr0 = 1; ss_cs2 = 1; #10; ss_driving = 0; #60;
		end
	endtask
	task ss_read(input [23:0] a);
		begin
			ss_addr = a; #10; ss_cs2 = 0; ss_rd = 0; #120; got = ss_data; ss_rd = 1; ss_cs2 = 1; #70;
		end
	endtask
	localparam [23:0] NET = 24'h895001, BCR = 24'h897000, CDC = 24'h890000;

	initial begin
		#200; st_gpio0 = 1;
		#3000;                                         // the PLL's lock
		// the cartridge as it was: its id on both buses
		st_read(8'h00); expect_("STM32 reads the id", got, 16'h5253);
		st_read(8'h02); expect_("and the version", got, 16'h1207);
		ss_read(BCR); expect_("the Saturn reads the id", got, 16'h5253);
		// the UART: there for the STM32, absent for the Saturn until switched on
		st_read(8'h32); expect_("UART idle: 256 places", got, 16'h8000);
		ss_read(NET + 5 * 4); expect_("off: nothing drives the bus", got, 16'hzzzz);
		expect_("off: no interrupt", ss_irq, 0);
		st_write(8'h32, 16'h8003);                     // on, DSR and CTS
		ss_read(NET + 5 * 4); expect_("LSR, on both halves", got, 16'h6060);
		ss_read(NET + 6 * 4); expect_("MSR", got[7:0], 8'h33);
		// the Saturn sends a byte, the STM32 takes it
		ss_write(NET, 16'h0041);
				st_read(8'h30); expect_("the byte", got, 16'h8041);
		st_read(8'h30); expect_("then none", got[15], 0);
		// the STM32 sends one, the Saturn is interrupted and takes it
		ss_write(NET + 1 * 4, 16'h0001);               // IER: data ready
		expect_("no interrupt yet", ss_irq, 0);
		st_write(8'h30, 16'h004f);
		expect_("interrupt on the cartridge's line", ss_irq, 1);
		ss_read(NET + 2 * 4); expect_("IIR", got[7:0], 8'h04);
		ss_read(NET); expect_("the byte", got, 16'h4f4f);
		expect_("interrupt gone", ss_irq, 0);
		ss_read(NET + 5 * 4); expect_("nothing more", got[0], 0);
		// one access is one byte: a second read does not repeat or skip
		st_write(8'h30, 16'h0031); st_write(8'h30, 16'h0032);
		ss_read(NET); expect_("first", got[7:0], 8'h31);
		ss_read(NET); expect_("second", got[7:0], 8'h32);
		// the CD block's registers did not move: its interrupt mask still reads back, its HIRQ still interrupts
		ss_write(NET + 1 * 4, 16'h0000);
		ss_write(CDC + 3 * 4, 16'h0bef); ss_read(CDC + 3 * 4); expect_("HIRQ mask", got, 16'h0bef);
		st_write(8'h28, 16'h0001); expect_("HIRQ interrupt", ss_irq, 1);
		st_write(8'h2c, 16'h0001); expect_("cleared", ss_irq, 0);
		// switched off again
		st_write(8'h30, 16'h0055); ss_write(NET + 1 * 4, 16'h0001);
		expect_("interrupt while on", ss_irq, 1);
		st_write(8'h32, 16'h0000);
		expect_("none while off", ss_irq, 0);
		ss_read(NET + 5 * 4); expect_("and the bus is left alone", got, 16'hzzzz);

		$display("top test: pass (%0d checks)", checks);
		$finish;
	end
	initial begin #400000; $display("FAIL: timeout"); $finish; end
endmodule
