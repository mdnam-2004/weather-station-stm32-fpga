// Sensor packet bridge: STM32 sensor node -> FPGA -> ESP32 gateway.
//
// Input frame from the STM32 (13 bytes, checked with CRC-8, poly 0x07, init 0x00,
// computed over LEN..STATUS):
//   [AA][55][LEN=9][T_H][T_L][H_H][H_L][MQ_H][MQ_L][PM_H][PM_L][STATUS][CRC8]
//
// Output frame to the ESP32 (16 bytes, CRC-16/CCITT-FALSE over ID..LINK_ERR):
//   [AA][ID][LEN=10][9 payload bytes][LINK_ERR][CRC_H][CRC_L][55]
//   ID = 0x01  fresh data from the sensor node
//   ID = 0x02  sensor node timeout: no valid frame for WDT_MS, last payload repeated
//   LINK_ERR   saturating count of input frames rejected by the CRC-8 check
//
// Frames with a bad CRC-8 are dropped and never forwarded. A partial frame is
// discarded after 10 ms without a byte, so the parser always resynchronizes.
module fpga_packet_bridge #(
    parameter CLK_HZ = 27_000_000,
    parameter BAUD   = 115_200,
    parameter WDT_MS = 5000
)(
    input  wire       clk,             // 27 MHz on-board oscillator
    input  wire       rst_n,           // S1 button, active low
    input  wire       rx_from_stm32,
    output wire       tx_to_esp32,
    output wire [2:0] led_n            // Active low: [0] frame toggle, [1] CRC error, [2] node timeout
);
    localparam CLKS_PER_BIT = CLK_HZ / BAUD;
    localparam BYTE_TIMEOUT = CLK_HZ / 100;                  // 10 ms
    localparam WDT_CYCLES   = (CLK_HZ / 1000) * WDT_MS;
    localparam ERR_LED_CYC  = CLK_HZ / 4;                    // 250 ms flash
    localparam [7:0] IN_LEN  = 8'd9;
    localparam [7:0] OUT_LEN = 8'd10;
    localparam [7:0] ID_DATA    = 8'h01;
    localparam [7:0] ID_TIMEOUT = 8'h02;

    // CRC-16/CCITT-FALSE, one byte
    function [15:0] crc16_byte(input [15:0] crc, input [7:0] d);
        integer i;
        reg [15:0] c;
        begin
            c = crc ^ {d, 8'h00};
            for (i = 0; i < 8; i = i + 1)
                c = c[15] ? ((c << 1) ^ 16'h1021) : (c << 1);
            crc16_byte = c;
        end
    endfunction

    // CRC-8 (poly 0x07), one byte
    function [7:0] crc8_byte(input [7:0] crc, input [7:0] d);
        integer i;
        reg [7:0] c;
        begin
            c = crc ^ d;
            for (i = 0; i < 8; i = i + 1)
                c = c[7] ? ((c << 1) ^ 8'h07) : (c << 1);
            crc8_byte = c;
        end
    endfunction

    // UART
    wire [7:0] rx_data;
    wire       rx_valid;
    reg  [7:0] tx_data;
    reg        tx_start;
    wire       tx_busy;

    uart_rx #(.CLKS_PER_BIT(CLKS_PER_BIT)) u_rx (
        .clk(clk), .rst_n(rst_n), .rx(rx_from_stm32), .data(rx_data), .valid(rx_valid));
    uart_tx #(.CLKS_PER_BIT(CLKS_PER_BIT)) u_tx (
        .clk(clk), .rst_n(rst_n), .data(tx_data), .start(tx_start), .busy(tx_busy), .tx(tx_to_esp32));

    // Parser / packager state machine
    localparam S_H1 = 3'd0, S_H2 = 3'd1, S_LEN = 3'd2, S_PAYLOAD = 3'd3,
               S_CHK = 3'd4, S_CRC = 3'd5, S_SEND = 3'd6;

    reg [2:0]  state;
    reg [7:0]  rx_buf  [0:8];          // Frame being received
    reg [7:0]  payload [0:8];          // Last valid payload
    reg [4:0]  idx;
    reg [7:0]  crc8;
    reg [15:0] crc;
    reg [7:0]  pkt_id;
    reg [7:0]  link_err;
    reg [18:0] idle_cnt;
    reg [27:0] wdt_cnt;
    reg        node_timeout;
    reg        led_frame;
    reg [23:0] err_led_cnt;
    integer    k;

    wire receiving = (state == S_H2) || (state == S_LEN) || (state == S_PAYLOAD) || (state == S_CHK);

    // CRC-16 input sequence: ID, LEN, payload[0..8], LINK_ERR
    reg [7:0] crc_in;
    always @(*) begin
        case (idx)
            5'd0:    crc_in = pkt_id;
            5'd1:    crc_in = OUT_LEN;
            5'd11:   crc_in = link_err;
            default: crc_in = payload[idx - 5'd2];
        endcase
    end

    // Output byte sequence
    reg [7:0] cur_byte;
    always @(*) begin
        case (idx)
            5'd0:    cur_byte = 8'hAA;
            5'd1:    cur_byte = pkt_id;
            5'd2:    cur_byte = OUT_LEN;
            5'd12:   cur_byte = link_err;
            5'd13:   cur_byte = crc[15:8];
            5'd14:   cur_byte = crc[7:0];
            5'd15:   cur_byte = 8'h55;
            default: cur_byte = payload[idx - 5'd3];
        endcase
    end

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state <= S_H1; idx <= 0; crc8 <= 0; crc <= 16'hFFFF; pkt_id <= ID_DATA;
            link_err <= 0; idle_cnt <= 0; wdt_cnt <= 0; node_timeout <= 1'b0;
            led_frame <= 1'b0; err_led_cnt <= 0; tx_start <= 1'b0; tx_data <= 8'h00;
            for (k = 0; k < 9; k = k + 1) begin
                rx_buf[k]  <= 8'h00;
                payload[k] <= 8'h00;
            end
        end else begin
            // Inter-byte timeout
            if (rx_valid)                     idle_cnt <= 0;
            else if (idle_cnt != BYTE_TIMEOUT) idle_cnt <= idle_cnt + 1'b1;

            // Sensor node watchdog (saturates until a valid frame arrives)
            if (wdt_cnt != WDT_CYCLES - 1) wdt_cnt <= wdt_cnt + 1'b1;

            if (err_led_cnt != 0) err_led_cnt <= err_led_cnt - 1'b1;

            case (state)
                S_H1:
                    if (rx_valid && rx_data == 8'hAA) begin
                        state <= S_H2;
                    end else if (wdt_cnt == WDT_CYCLES - 1) begin
                        // Node silent: report it with the last known payload
                        node_timeout <= 1'b1;
                        wdt_cnt <= 0;
                        pkt_id  <= ID_TIMEOUT;
                        idx     <= 0;
                        crc     <= 16'hFFFF;
                        state   <= S_CRC;
                    end

                S_H2:
                    if (rx_valid) begin
                        if (rx_data == 8'h55)      state <= S_LEN;
                        else if (rx_data != 8'hAA) state <= S_H1;
                    end

                S_LEN:
                    if (rx_valid) begin
                        if (rx_data == IN_LEN) begin
                            idx   <= 0;
                            crc8  <= crc8_byte(8'h00, rx_data);
                            state <= S_PAYLOAD;
                        end else begin
                            state <= S_H1;
                        end
                    end

                S_PAYLOAD:
                    if (rx_valid) begin
                        rx_buf[idx[3:0]] <= rx_data;
                        crc8 <= crc8_byte(crc8, rx_data);
                        if (idx == IN_LEN - 1) state <= S_CHK;
                        else idx <= idx + 1'b1;
                    end

                S_CHK:
                    if (rx_valid) begin
                        if (rx_data == crc8) begin
                            for (k = 0; k < 9; k = k + 1) payload[k] <= rx_buf[k];
                            node_timeout <= 1'b0;
                            wdt_cnt   <= 0;
                            led_frame <= ~led_frame;
                            pkt_id    <= ID_DATA;
                            idx       <= 0;
                            crc       <= 16'hFFFF;
                            state     <= S_CRC;
                        end else begin
                            if (link_err != 8'hFF) link_err <= link_err + 1'b1;
                            err_led_cnt <= ERR_LED_CYC;
                            state <= S_H1;
                        end
                    end

                S_CRC: begin                                   // 12 bytes, one per clock
                    crc <= crc16_byte(crc, crc_in);
                    if (idx == 5'd11) begin
                        idx   <= 0;
                        state <= S_SEND;
                    end else begin
                        idx <= idx + 1'b1;
                    end
                end

                S_SEND:
                    if (tx_start) begin
                        tx_start <= 1'b0;
                        if (idx == 5'd15) begin
                            idx   <= 0;
                            state <= S_H1;
                        end else begin
                            idx <= idx + 1'b1;
                        end
                    end else if (!tx_busy) begin
                        tx_data  <= cur_byte;
                        tx_start <= 1'b1;
                    end

                default: state <= S_H1;
            endcase

            // A stalled partial frame is dropped (placed last: overrides the case)
            if (receiving && !rx_valid && idle_cnt == BYTE_TIMEOUT) state <= S_H1;
        end
    end

    assign led_n[0] = ~led_frame;
    assign led_n[1] = ~(err_led_cnt != 0);
    assign led_n[2] = ~node_timeout;
endmodule
