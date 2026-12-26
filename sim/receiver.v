// SPDX-License-Identifier: GPL-2.0-only
// Logic after the hypothetical input registers. No physical pin assignments.
module receiver #(
	parameter BPP = 16,
	parameter WIDTH = 2
) (
	input wire clk,
	input wire reset,
	input wire take,
	input wire [WIDTH-1:0] symbol,
	output reg [BPP-1:0] pixel,
	output reg valid
);
	localparam GROUPS = BPP / WIDTH;
	reg [$clog2(GROUPS)-1:0] count;
	reg [BPP-WIDTH-1:0] data;

	always @(posedge clk) begin
		valid <= 0;
		if (reset) begin
			count <= 0;
			data <= 0;
			pixel <= 0;
		end else if (take) begin
			data <= {data[BPP-2*WIDTH-1:0], symbol};
			if (count == GROUPS-1) begin
				count <= 0;
				pixel <= {data, symbol};
				valid <= 1;
			end else begin
				count <= count + 1'b1;
			end
		end
	end
endmodule
