// The UART of the Saturn's NetLink modem cartridge: a 16550 at 0x25895001, one register every 4 bytes.
// There is no serial line here. What the Saturn sends waits in a FIFO for the STM32; what the STM32 writes
// waits in another for the Saturn. The modem (AT commands, the call) is software beyond the STM32.
//
// Saturn side, register = SS_ADDR[4:2]:
//   0 RBR/THR (DLL with LCR bit 7)   1 IER (DLM)   2 IIR / FCR   3 LCR   4 MCR   5 LSR   6 MSR   7 SCR
// STM32 side (SSMaster.v puts it at 0x60000030 and 0x60000032):
//   data  read : {valid, 7'b0, byte}  the next byte the Saturn sent; reading takes it
//         write: byte for the Saturn (check room first)
//   stat  read : {room[8:0], 5'b0, RTS, DTR}                 room: free places towards the Saturn, 0 to 256
//         write: {enable, 11'b0, DCD, RI, DSR, CTS}          the modem's lines as the Saturn sees them
// The FIFOs hold 256 bytes each: the STM32 comes by a hundred times a second at best (its RTOS tick), and a
// 28800 bit/s line moves 29 bytes in that time. Sixteen, as in a real 16550, would cap the line at 1600 bytes/s.
// Disabled (after reset) it answers nothing and interrupts nothing: the cartridge behaves as before.
//
// THRE is "there is room", not "empty": programs write one byte per THRE, so this is what lets them fill the
// FIFO between two visits of the STM32. It drops for a clock after each byte, so a program that waits for the
// THRE interrupt gets one per byte as with a real 16550.
module netuart(
	input clk, input nreset,
	input ss_rd, input ss_wr,       // one clock each, already qualified with this block's chip select
	input [2:0] ss_reg,
	input [7:0] ss_din,
	output reg [7:0] ss_dout,       // held from ss_rd until the next one
	output ss_irq,
	input st_data_rd, input st_data_wr, input st_stat_wr,   // one clock each
	input [15:0] st_din,
	output reg [15:0] st_data,      // held from st_data_rd until the next one
	output [15:0] st_stat,
	output enabled
);
	reg [7:0] ier, lcr, mcr, scr, dll, dlm;
	reg fifo_on, en, thre, thre_pend;
	reg [3:0] lines, lines_seen, delta;   // DCD RI DSR CTS
	wire dlab = lcr[7];

	wire [8:0] rx_n, tx_n;          // towards the Saturn, from it
	wire [7:0] rx_head, tx_head;
	wire rx_any = rx_n != 0, tx_any = tx_n != 0, tx_full = tx_n[8];

	wire take_rx = ss_rd && ss_reg == 0 && !dlab && rx_any;
	wire give_rx = st_data_wr && !rx_n[8];
	wire give_tx = ss_wr && ss_reg == 0 && !dlab && !tx_full;
	wire take_tx = st_data_rd && tx_any;
	netfifo rx(clk, nreset, give_rx, st_din[7:0], take_rx, rx_head, rx_n);
	netfifo tx(clk, nreset, give_tx, ss_din, take_tx, tx_head, tx_n);

	// What is asking for attention, most urgent first: a byte to read, room to write, a modem line moved.
	wire irq_rx = ier[0] && rx_any, irq_tx = ier[1] && thre_pend, irq_ms = ier[3] && delta != 0;
	wire [7:0] iir = {fifo_on, fifo_on, 2'b0, irq_rx ? 4'h4 : irq_tx ? 4'h2 : irq_ms ? 4'h0 : 4'h1};
	assign ss_irq = en && (irq_rx || irq_tx || irq_ms);
	assign enabled = en;

	wire [7:0] lsr = {1'b0, !tx_any, thre, 4'b0, rx_any};
	wire [7:0] msr = {lines, delta};
	wire [7:0] rd = ss_reg == 0 ? (dlab ? dll : rx_any ? rx_head : 8'h00) :
	                ss_reg == 1 ? (dlab ? dlm : ier) :
	                ss_reg == 2 ? iir : ss_reg == 3 ? lcr : ss_reg == 4 ? mcr : ss_reg == 5 ? lsr : ss_reg == 6 ? msr : scr;

	assign st_stat = {9'd256 - rx_n, 5'b0, mcr[1], mcr[0]};

	always @(negedge nreset or posedge clk)
	begin
		if (nreset == 0) begin
			ier <= 0; lcr <= 0; mcr <= 0; scr <= 0; dll <= 0; dlm <= 0; fifo_on <= 0; en <= 0;
			thre <= 1; thre_pend <= 0; lines <= 0; lines_seen <= 0; delta <= 0;
			ss_dout <= 0; st_data <= 0;
		end else begin
			if (st_data_rd) st_data <= {tx_any, 7'b0, tx_any ? tx_head : 8'h00};

			// room to write: gone for a clock after each byte, back when there is room
			if (give_tx) thre <= 0;
			else if (!tx_full) thre <= 1;
			if ((!thre && !tx_full && !give_tx) || (ss_wr && ss_reg == 1 && !dlab && ss_din[1] && !ier[1] && thre))
				thre_pend <= 1;                       // it came back, or its interrupt was just enabled
			else if (give_tx || (ss_rd && ss_reg == 2 && !irq_rx && irq_tx))
				thre_pend <= 0;                       // answered by writing, or by reading IIR while it is the one shown

			// the modem's lines, and which of them moved since MSR was last read (RI counts when it ends)
			if (st_stat_wr) begin lines <= st_din[3:0]; en <= st_din[15]; end
			lines_seen <= lines;
			if (ss_rd && ss_reg == 6) delta <= 0;
			else delta <= delta | {lines[3] ^ lines_seen[3], lines_seen[2] & ~lines[2], lines[1] ^ lines_seen[1], lines[0] ^ lines_seen[0]};

			if (ss_rd) ss_dout <= rd;
			if (ss_wr) begin
				case (ss_reg)
					0: if (dlab) dll <= ss_din;
					1: if (dlab) dlm <= ss_din; else ier <= {4'b0, ss_din[3:0]};
					2: fifo_on <= ss_din[0];
					3: lcr <= ss_din;
					4: mcr <= {3'b0, ss_din[4:0]};
					7: scr <= ss_din;
				endcase
			end
		end
	end
endmodule

// A FIFO of 256 in block RAM whose oldest byte can be read at once. The RAM answers a clock after it is asked,
// so it is always asked for the byte that will be the oldest; a byte written into an empty FIFO is shown from a
// register for the one clock the RAM needs. put and take come already checked against full and empty.
module netfifo(input clk, input nreset, input put, input [7:0] din, input take, output [7:0] head, output reg [8:0] n);
	reg [7:0] mem[0:255];
	reg [7:0] q, last, r, w;
	reg fresh;
	wire [7:0] r_next = r + (take ? 8'd1 : 8'd0);
	assign head = fresh ? last : q;

	always @(posedge clk)             // no reset in this one: it is the form Quartus turns into block RAM
	begin
		if (put) mem[w] <= din;
		q <= mem[r_next];
	end

	always @(negedge nreset or posedge clk)
	begin
		if (nreset == 0) begin
			r <= 0; w <= 0; n <= 0; fresh <= 0; last <= 0;
		end else begin
			if (put) w <= w + 8'd1;
			r <= r_next;
			n <= n + (put ? 9'd1 : 9'd0) - (take ? 9'd1 : 9'd0);
			fresh <= put && w == r_next;
			last <= din;
		end
	end
endmodule
