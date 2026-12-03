// UART receiver, 8N1, LSB first. Samples each bit at its centre.
// CLKS_PER_BIT = f_clk / baud (27 MHz / 115200 = 234).
module uart_rx #(
    parameter CLKS_PER_BIT = 234
)(
    input  wire       clk,
    input  wire       rst_n,
    input  wire       rx,
    output reg  [7:0] data,
    output reg        valid      // One-cycle strobe per received byte
);
    // Two-flop synchronizer against metastability
    reg rx_s1, rx_s2;
    always @(posedge clk) begin
        rx_s1 <= rx;
        rx_s2 <= rx_s1;
    end

    localparam S_IDLE = 2'd0, S_START = 2'd1, S_DATA = 2'd2, S_STOP = 2'd3;
    reg [1:0]  st;
    reg [15:0] cnt;
    reg [2:0]  bit_i;
    reg [7:0]  sh;

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            st <= S_IDLE; cnt <= 0; bit_i <= 0; sh <= 0; data <= 0; valid <= 1'b0;
        end else begin
            valid <= 1'b0;
            case (st)
                S_IDLE:
                    if (!rx_s2) begin st <= S_START; cnt <= 0; end
                S_START:                                   // Re-check at mid start bit
                    if (cnt == CLKS_PER_BIT / 2 - 1) begin
                        cnt <= 0;
                        if (!rx_s2) begin bit_i <= 0; st <= S_DATA; end
                        else st <= S_IDLE;                 // Glitch
                    end else cnt <= cnt + 1'b1;
                S_DATA:
                    if (cnt == CLKS_PER_BIT - 1) begin
                        cnt <= 0;
                        sh  <= {rx_s2, sh[7:1]};
                        if (bit_i == 3'd7) st <= S_STOP;
                        else bit_i <= bit_i + 1'b1;
                    end else cnt <= cnt + 1'b1;
                S_STOP:
                    if (cnt == CLKS_PER_BIT - 1) begin
                        if (rx_s2) begin data <= sh; valid <= 1'b1; end   // Framing error: drop
                        st <= S_IDLE;
                    end else cnt <= cnt + 1'b1;
            endcase
        end
    end
endmodule
