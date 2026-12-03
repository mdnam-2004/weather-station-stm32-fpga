// Self-checking testbench for fpga_packet_bridge (Icarus Verilog).
//
//   iverilog -g2005 -o tb.vvp sim/tb_fpga_packet_bridge.v src/*.v && vvp tb.vvp
//
// Expected frames were generated with tools/frame_tool.py for the payload
// T = 27.5 C, H = 61.0 %, MQ = 1234, PM = 35.27 ug/m3, STATUS = MQ_WARMUP.
`timescale 1ns / 1ps

module tb_fpga_packet_bridge;
    // Scaled clock so that a bit is 10 clocks and the watchdog fires after 50 ms
    localparam CLK_HZ = 1_152_000;
    localparam BAUD   = 115_200;
    localparam BIT    = CLK_HZ / BAUD;
    localparam WDT_MS = 50;

    reg  clk = 1'b0;
    reg  rst_n = 1'b0;
    reg  rx = 1'b1;
    wire tx;
    wire [2:0] led_n;

    always #5 clk = ~clk;

    fpga_packet_bridge #(.CLK_HZ(CLK_HZ), .BAUD(BAUD), .WDT_MS(WDT_MS)) dut (
        .clk(clk), .rst_n(rst_n), .rx_from_stm32(rx), .tx_to_esp32(tx), .led_n(led_n));

    // ---------------- Stimulus: UART byte to the DUT ----------------
    task send_byte(input [7:0] b);
        integer i;
        begin
            rx = 1'b0;
            repeat (BIT) @(posedge clk);
            for (i = 0; i < 8; i = i + 1) begin
                rx = b[i];
                repeat (BIT) @(posedge clk);
            end
            rx = 1'b1;
            repeat (BIT) @(posedge clk);
        end
    endtask

    reg [7:0] node_ok  [0:12];
    reg [7:0] exp_data0[0:15];
    reg [7:0] exp_data1[0:15];
    reg [7:0] exp_tmo  [0:15];

    task send_node_frame(input corrupt);
        integer i;
        begin
            for (i = 0; i < 13; i = i + 1)
                send_byte((corrupt && i == 5) ? (node_ok[i] ^ 8'h01) : node_ok[i]);
        end
    endtask

    // ---------------- Monitor: UART bytes from the DUT ----------------
    reg [7:0] cap [0:63];
    integer   cap_n = 0;

    always @(negedge tx) begin : uart_monitor
        integer i;
        reg [7:0] b;
        if (rst_n) begin
            repeat (BIT / 2) @(posedge clk);
            for (i = 0; i < 8; i = i + 1) begin
                repeat (BIT) @(posedge clk);
                b[i] = tx;
            end
            repeat (BIT) @(posedge clk);
            cap[cap_n] = b;
            cap_n = cap_n + 1;
        end
    end

    integer errors = 0;

    task check_frame(input integer start, input integer which);
        integer i;
        reg [7:0] e;
        begin
            for (i = 0; i < 16; i = i + 1) begin
                e = (which == 0) ? exp_data0[i] : (which == 1) ? exp_data1[i] : exp_tmo[i];
                if (cap[start + i] !== e) begin
                    $display("FAIL frame %0d byte %0d: got %02h expected %02h", which, i, cap[start + i], e);
                    errors = errors + 1;
                end
            end
        end
    endtask

    task wait_bytes(input integer n, input integer max_clks);
        integer t;
        begin
            t = 0;
            while (cap_n < n && t < max_clks) begin
                @(posedge clk);
                t = t + 1;
            end
        end
    endtask

    initial begin
        // aa 55 09 01 13 02 62 04 d2 0d c7 08 bd
        node_ok[0] = 8'hAA; node_ok[1] = 8'h55; node_ok[2] = 8'h09; node_ok[3] = 8'h01;
        node_ok[4] = 8'h13; node_ok[5] = 8'h02; node_ok[6] = 8'h62; node_ok[7] = 8'h04;
        node_ok[8] = 8'hD2; node_ok[9] = 8'h0D; node_ok[10] = 8'hC7; node_ok[11] = 8'h08;
        node_ok[12] = 8'hBD;
        // aa 01 0a 01 13 02 62 04 d2 0d c7 08 00 ae 99 55
        exp_data0[0] = 8'hAA; exp_data0[1] = 8'h01; exp_data0[2] = 8'h0A; exp_data0[3] = 8'h01;
        exp_data0[4] = 8'h13; exp_data0[5] = 8'h02; exp_data0[6] = 8'h62; exp_data0[7] = 8'h04;
        exp_data0[8] = 8'hD2; exp_data0[9] = 8'h0D; exp_data0[10] = 8'hC7; exp_data0[11] = 8'h08;
        exp_data0[12] = 8'h00; exp_data0[13] = 8'hAE; exp_data0[14] = 8'h99; exp_data0[15] = 8'h55;
        // Same payload, LINK_ERR = 1: ... 01 be b8 55
        exp_data1[0] = 8'hAA; exp_data1[1] = 8'h01; exp_data1[2] = 8'h0A; exp_data1[3] = 8'h01;
        exp_data1[4] = 8'h13; exp_data1[5] = 8'h02; exp_data1[6] = 8'h62; exp_data1[7] = 8'h04;
        exp_data1[8] = 8'hD2; exp_data1[9] = 8'h0D; exp_data1[10] = 8'hC7; exp_data1[11] = 8'h08;
        exp_data1[12] = 8'h01; exp_data1[13] = 8'hBE; exp_data1[14] = 8'hB8; exp_data1[15] = 8'h55;
        // Node timeout, ID = 02: aa 02 0a ... 01 bb 27 55
        exp_tmo[0] = 8'hAA; exp_tmo[1] = 8'h02; exp_tmo[2] = 8'h0A; exp_tmo[3] = 8'h01;
        exp_tmo[4] = 8'h13; exp_tmo[5] = 8'h02; exp_tmo[6] = 8'h62; exp_tmo[7] = 8'h04;
        exp_tmo[8] = 8'hD2; exp_tmo[9] = 8'h0D; exp_tmo[10] = 8'hC7; exp_tmo[11] = 8'h08;
        exp_tmo[12] = 8'h01; exp_tmo[13] = 8'hBB; exp_tmo[14] = 8'h27; exp_tmo[15] = 8'h55;

        repeat (20) @(posedge clk);
        rst_n = 1'b1;
        repeat (20) @(posedge clk);

        // 1) Valid frame is forwarded with CRC-16
        send_node_frame(1'b0);
        wait_bytes(16, 400 * BIT);
        if (cap_n != 16) begin
            $display("FAIL test 1: %0d bytes received", cap_n);
            errors = errors + 1;
        end
        check_frame(0, 0);

        // 2) Corrupted frame is dropped and counted
        send_node_frame(1'b1);
        repeat (300 * BIT) @(posedge clk);
        if (cap_n != 16) begin
            $display("FAIL test 2: corrupted frame forwarded");
            errors = errors + 1;
        end
        if (led_n[1] !== 1'b0) begin
            $display("FAIL test 2: error LED not lit");
            errors = errors + 1;
        end

        // 3) Next valid frame carries LINK_ERR = 1
        send_node_frame(1'b0);
        wait_bytes(32, 400 * BIT);
        check_frame(16, 1);

        // 4) Silent node: watchdog sends ID 0x02 with the last payload
        wait_bytes(48, (WDT_MS + 10) * (CLK_HZ / 1000));
        if (cap_n < 48) begin
            $display("FAIL test 4: no timeout frame");
            errors = errors + 1;
        end
        check_frame(32, 2);
        if (led_n[2] !== 1'b0) begin
            $display("FAIL test 4: timeout LED not lit");
            errors = errors + 1;
        end

        if (errors == 0) $display("PASS: all fpga_packet_bridge tests");
        else             $display("FAILED: %0d errors", errors);
        $finish;
    end
endmodule
