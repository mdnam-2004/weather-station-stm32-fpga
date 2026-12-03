// UART transmitter, 8N1, LSB first.
module uart_tx #(
    parameter CLKS_PER_BIT = 234
)(
    input  wire       clk,
    input  wire       rst_n,
    input  wire [7:0] data,
    input  wire       start,     // Accepted when busy = 0
    output reg        busy,
    output reg        tx
);
    reg [9:0]  sh;               // {stop, data, start}
    reg [3:0]  n;
    reg [15:0] cnt;

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            tx <= 1'b1; busy <= 1'b0; cnt <= 0; n <= 0; sh <= 10'h3FF;
        end else if (!busy) begin
            if (start) begin
                sh   <= {1'b1, data, 1'b0};
                busy <= 1'b1;
                cnt  <= 0;
                n    <= 0;
                tx   <= 1'b0;                          // Start bit
            end
        end else if (cnt == CLKS_PER_BIT - 1) begin
            cnt <= 0;
            if (n == 4'd9) begin
                busy <= 1'b0;
                tx   <= 1'b1;
            end else begin
                tx <= sh[n + 1'b1];
                n  <= n + 1'b1;
            end
        end else begin
            cnt <= cnt + 1'b1;
        end
    end
endmodule
