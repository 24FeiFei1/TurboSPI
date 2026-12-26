// SPDX-License-Identifier: GPL-2.0-only
module check;
	parameter BPP = 16;
	parameter WIDTH = 2;
	reg clk = 0, reset = 1, take = 0;
	reg [WIDTH-1:0] symbol;
	reg [BPP-1:0] expected;
	wire [BPP-1:0] pixel;
	wire valid;
	integer i, j, accepted = 0, stalls = 0;

	receiver #(.BPP(BPP), .WIDTH(WIDTH)) dut(.*);
	task tick;
		begin
			#1 clk = 1;
			#1 clk = 0;
		end
	endtask

	initial begin
		if (BPP % WIDTH != 0)
			$fatal(1,"unaligned test");
		tick();
		reset = 0;
		take = 1;
		symbol = '1;
		tick();
		reset = 1;
		tick();
		reset = 0;
		for (i = 0; i < 480*320; i = i + 1) begin
			expected = (i * 32'h9e3779b1) ^ (i >> 5);
			for (j = BPP-WIDTH; j >= 0; j = j-WIDTH) begin
				if ((i + j) % 257 == 0) begin
					take = 0;
					symbol = 'x;
					tick();
					stalls = stalls + 1;
					if (valid !== 0)
						$fatal(1,"stall");
				end
				take = 1;
				symbol = expected >> j;
				tick();
				if (valid !== (j == 0))
					$fatal(1,"framing");
				if (valid) begin
					if (pixel !== expected)
						$fatal(1,"pixel %0d", i);
					accepted = accepted + 1;
				end
			end
		end
		if (accepted != 480*320)
			$fatal(1,"incomplete");
		$display("bpp=%0d group=%0d pixels=%0d stalls=%0d errors=0",BPP,WIDTH,accepted,stalls);
	end
endmodule
