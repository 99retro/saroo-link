# make -C fpga                          the NetLink UART against its test (Icarus Verilog, in docker)
# make -C fpga top UPSTREAM=<SAROO/FPGA> SIMLIB=<folder with Quartus' altera_mf.v>
#                                       the whole upstream design with the UART patched in, on both buses
# make -C fpga rbf UPSTREAM=<SAROO/FPGA>   the bitstream (Quartus 22.1 Lite in docker, about 6 GB to download)
SIM = docker run --rm -v "$(CURDIR)":/work $(if $(SIMLIB),-v "$(SIMLIB)":/simlib:ro) saroo-iverilog
QUARTUS = didiermalenfant/quartus:22.1-apple-silicon

test: image
	$(SIM) sh -c "iverilog -g2005 -Wall -o /tmp/tb netuart_tb.v netuart.v && vvp -n /tmp/tb"

build/src: patch_ssmaster.py netuart.v
	rm -rf build/src && mkdir -p build && cp -R "$(UPSTREAM)" build/src && python3 patch_ssmaster.py build/src

top: image build/src
	$(SIM) sh -c "cd build/src && iverilog -g2005 -o /tmp/top ../../top_tb.v SSMaster.v netuart.v memhub.v cachebus.v cacheblk.v tsdram.v cdcfifo.v mainpll.v /simlib/altera_mf.v && vvp -n /tmp/top"

rbf: build/src
	docker run --rm --platform linux/amd64 -v "$(CURDIR)/build/src":/build -w /build $(QUARTUS) quartus_sh --flow compile SSMaster > build/quartus.log 2>&1
	cp build/src/output_files/SSMaster.rbf build/SSMaster-netlink.rbf
	grep -E "Total logic elements|Total registers" build/src/output_files/SSMaster.fit.summary
	grep -E "Worst-case (setup|hold) slack" build/quartus.log

image:
	docker build -q -t saroo-iverilog -f Dockerfile.sim . >/dev/null
.PHONY: test top rbf image
