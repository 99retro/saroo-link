#!/usr/bin/env python3
"""Adds the NetLink UART (netuart.v) to the SAROO's FPGA project. Works on a copy of upstream's FPGA folder
(github.com/tpunix/SAROO, FPGA/): python3 patch_ssmaster.py <that folder>. Every edit must find its place
exactly once, so an upstream that has moved on stops this instead of getting a wrong patch.

What changes for the rest of the design: one more term in the Saturn's read mux and in its interrupt line,
two more registers for the STM32 (0x30, 0x32). Until the STM32 switches the UART on, neither is ever active."""
import pathlib, shutil, sys

folder = pathlib.Path(sys.argv[1])
here = pathlib.Path(__file__).resolve().parent


def edit(name, pairs):
    path = folder / name
    text = path.read_text(encoding="latin-1")          # upstream's comments are GBK; keep the bytes as they are
    for old, new in pairs:
        assert text.count(old) == 1, f"{name}: expected once: {old!r}"
        text = text.replace(old, new)
    path.write_text(text, encoding="latin-1")


edit("SSMaster.v", [
    # the Saturn reads it at 0x25895000 (CS2, A14:12 = 101), the byte on both halves of the bus
    ("\t\t\t\t\t(SS_RD==0 && ss_cdc_cs==1)? ss_cdc_data_out :\n",
     "\t\t\t\t\t(SS_RD==0 && ss_cdc_cs==1)? ss_cdc_data_out :\n"
     "\t\t\t\t\t(SS_RD==0 && ss_net_cs==1 && ss_net_en==1)? {ss_net_dout, ss_net_dout} :\n"),
    # its interrupt shares the cartridge's line with the CD block's
    ("\tassign SS_IRQ = (ss_hirq&ss_hirq_mask)==0? 1'b0: 1'b1;\n",
     "\tassign SS_IRQ = ((ss_hirq&ss_hirq_mask)==0 && ss_net_irq==0)? 1'b0: 1'b1;\n"),
    # the STM32 reads it at 0x60000030 and 0x60000032
    ("\t\t\t\t\t\t(fsmc_addr[7:0]==8'h2a)? ss_hirq_mask :\n",
     "\t\t\t\t\t\t(fsmc_addr[7:0]==8'h2a)? ss_hirq_mask :\n"
     "\t\t\t\t\t\t(fsmc_addr[7:0]==8'h30)? st_net_data :\n"
     "\t\t\t\t\t\t(fsmc_addr[7:0]==8'h32)? st_net_stat :\n"),
    ("\tassign SS_WAIT = ss_ram_wait;\n",
     "\tassign SS_WAIT = ss_ram_wait;\n\n\n"
     "///////////////////////////////////////////////////////\n"
     "// NetLink UART (netuart.v)                          //\n"
     "///////////////////////////////////////////////////////\n\n"
     "\t// 0x25895000\n"
     "\twire ss_net_cs = (SS_CS2==0 && SS_ADDR[14:12]==3'b101);\n"
     "\twire[7:0] ss_net_dout;\n"
     "\twire[15:0] st_net_data;\n"
     "\twire[15:0] st_net_stat;\n"
     "\twire ss_net_irq;\n"
     "\twire ss_net_en;\n\n"
     "\tnetuart _net(\n"
     "\t\tmclk, NRESET,\n"
     "\t\t(ss_rd_start==1 && ss_net_cs==1), (ss_wr_start==1 && ss_net_cs==1), SS_ADDR[4:2], SS_DATA[7:0], ss_net_dout, ss_net_irq,\n"
     "\t\t(st_rd_start==1 && fsmc_addr[24]==0 && fsmc_addr[7:0]==8'h30),\n"
     "\t\t(st_wr_start==1 && fsmc_addr[24]==0 && fsmc_addr[7:0]==8'h30),\n"
     "\t\t(st_wr_start==1 && fsmc_addr[24]==0 && fsmc_addr[7:0]==8'h32),\n"
     "\t\tST_AD, st_net_data, st_net_stat, ss_net_en\n"
     "\t);\n"),
])
edit("SSMaster.qsf", [("set_global_assignment -name VERILOG_FILE SSMaster.v\n",
                       "set_global_assignment -name VERILOG_FILE SSMaster.v\nset_global_assignment -name VERILOG_FILE netuart.v\n")])
shutil.copy(here / "netuart.v", folder / "netuart.v")
print("NetLink UART added to", folder)
