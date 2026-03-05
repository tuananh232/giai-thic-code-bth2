/* ============================================================================
 * KHỐI 1: KHAI BÁO THƯ VIỆN VÀ ĐỊNH NGHĨA PHẦN CỨNG
 * Ý nghĩa: Thiết lập môi trường và ánh xạ chân vật lý vào phần mềm.
 * ============================================================================ */
#include "stm32f10x.h"                  // Thư viện quản lý thanh ghi core Cortex-M3
#include "stm32f10x_gpio.h"             // Thư viện điều khiển xuất/nhập chân I/O [cite: 791]
#include "stm32f10x_rcc.h"              // Thư viện quản lý xung nhịp (Clock) [cite: 747]
#include "stm32f10x_usart.h"            // Thư viện giao tiếp nối tiếp UART
#include "stm32f10x_tim.h"              // Thư viện quản lý bộ định thời Timer [cite: 746]
#include <stdio.h>                      // Thư viện C chuẩn để dùng hàm sprintf

#define DHT_PORT GPIOA                  // Định nghĩa Port A cho cảm biến
#define DHT_PIN  GPIO_Pin_1              // Định nghĩa chân PA1 để đọc dữ liệu

/* ============================================================================
 * KHỐI 2: CẤU HÌNH NHỊP TIM HỆ THỐNG (TIMER 2)
 * Ý nghĩa: Tạo ra thước đo thời gian micro giây (us) chính xác tuyệt đối.
 * ============================================================================ */
void TIM2_Init(void)
{
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE); // Cấp điện cho khối Timer 2 [cite: 756]
    TIM_TimeBaseInitTypeDef tim;
    tim.TIM_Prescaler = 72 - 1;         // Chia clock 72MHz cho 72 để có tần số 1MHz (1us/tick) [cite: 763]
    tim.TIM_Period = 0xFFFF;            // Cho phép đếm tối đa đến 65535 [cite: 761]
    tim.TIM_CounterMode = TIM_CounterMode_Up; // Đếm tiến từ 0 lên [cite: 759]
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseInit(TIM2, &tim);       // Nạp cấu hình vào thanh ghi Timer 2 [cite: 765]
    TIM_Cmd(TIM2, ENABLE);              // Bắt đầu cho phép Timer chạy [cite: 767]
}

// Hàm tạo trễ micro giây: Reset counter về 0 và đợi đến khi đạt mốc us
void Delay_us(uint16_t us) {
    TIM_SetCounter(TIM2, 0); [cite: 806]
    while (TIM_GetCounter(TIM2) < us); [cite: 807]
}

// Hàm tạo trễ mili giây: Lặp lại hàm Delay_us 1000 lần
void Delay_ms(uint32_t ms) {
    while (ms--) { Delay_us(1000); } [cite: 771]
}

/* ============================================================================
 * KHỐI 3: ĐIỀU KHIỂN CHÂN GPIO VÀ GIAO THỨC BẮT TAY (START)
 * Ý nghĩa: Quản lý hướng dữ liệu và đánh thức cảm biến.
 * ============================================================================ */
void DHT_Pin_Output(void) { // Cấu hình chân PA1 làm đầu ra
    GPIO_InitTypeDef gpio;
    gpio.GPIO_Pin = DHT_PIN; [cite: 791]
    gpio.GPIO_Mode = GPIO_Mode_Out_OD;  // Dùng Open-Drain để bảo vệ bus dữ liệu [cite: 791]
    gpio.GPIO_Speed = GPIO_Speed_50MHz; [cite: 791]
    GPIO_Init(DHT_PORT, &gpio); [cite: 791]
}

void DHT_Pin_Input(void) { // Cấu hình chân PA1 làm đầu vào
    GPIO_InitTypeDef gpio;
    gpio.GPIO_Pin = DHT_PIN;
    gpio.GPIO_Mode = GPIO_Mode_IPU;     // Dùng điện trở kéo lên nội để ổn định mức logic
    GPIO_Init(DHT_PORT, &gpio);
}

uint8_t DHT_Start(void) {
    DHT_Pin_Output();
    GPIO_ResetBits(DHT_PORT, DHT_PIN);  // Kéo bus xuống LOW để báo hiệu Start [cite: 796]
    Delay_ms(18);                       // Giữ mức LOW 18ms (đặc thù DHT22) [cite: 797]
    GPIO_SetBits(DHT_PORT, DHT_PIN);    // Thả bus lên HIGH [cite: 798]
    Delay_us(30);                       // Chờ 30us để cảm biến chuẩn bị phản hồi [cite: 794]
    DHT_Pin_Input();                    // Chuyển sang nghe phản hồi
    
    Delay_us(40);                       // Kiểm tra phản hồi LOW đầu tiên từ DHT22
    if (GPIO_ReadInputDataBit(DHT_PORT, DHT_PIN)) return 1; 

    Delay_us(80);                       // Kiểm tra phản hồi HIGH tiếp theo
    if (!GPIO_ReadInputDataBit(DHT_PORT, DHT_PIN)) return 1; 

    Delay_us(80);                       // Đợi kết thúc xung phản hồi
    return 0; 
}

/* ============================================================================
 * KHỐI 4: GIẢI MÃ DỮ LIỆU NHỊ PHÂN VÀ TÍNH TOÁN (LOGIC LÕI)
 * Ý nghĩa: Chuyển đổi xung điện thành con số nhiệt độ, độ ẩm thực tế.
 * ============================================================================ */
uint8_t DHT_ReadByte(void) {
    uint8_t i, data = 0;
    uint16_t timeout;
    for (i = 0; i < 8; i++) {           // Lặp 8 lần để lấy đủ 8 bit (1 byte) [cite: 890]
        timeout = 10000;
        // Chờ bus lên HIGH: Bắt đầu một bit dữ liệu mới [cite: 881]
        while (!GPIO_ReadInputDataBit(DHT_PORT, DHT_PIN) && timeout > 0) timeout--;
        
        Delay_us(40);                   // Mốc 40us: Bit 0 (28us) đã kết thúc, Bit 1 (70us) vẫn đang HIGH [cite: 923]
        if (GPIO_ReadInputDataBit(DHT_PORT, DHT_PIN)) {
            data |= (1 << (7 - i));     // Nếu vẫn HIGH -> Ghi bit 1 vào biến [cite: 922, 925]
            timeout = 10000;
            // Chờ bus xuống LOW để kết thúc chu kỳ bit [cite: 885]
            while (GPIO_ReadInputDataBit(DHT_PORT, DHT_PIN) && timeout > 0) timeout--;
        }
    }
    return data;
}

uint8_t DHT_Read(float *temp, float *humi) {
    uint8_t rh_int, rh_dec, t_int, t_dec, checksum;
    if (DHT_Start()) return 1;          // Thất bại nếu cảm biến không phản hồi

    rh_int   = DHT_ReadByte();          // 8 bit độ ẩm nguyên [cite: 874]
    rh_dec   = DHT_ReadByte();          // 8 bit độ ẩm thập phân [cite: 875]
    t_int    = DHT_ReadByte();          // 8 bit nhiệt độ nguyên [cite: 876]
    t_dec    = DHT_ReadByte();          // 8 bit nhiệt độ thập phân [cite: 877]
    checksum = DHT_ReadByte();          // 8 bit checksum để kiểm tra lỗi [cite: 878]

    // Kiểm tra tính toàn vẹn: Tổng 4 byte đầu phải bằng byte 5 [cite: 936]
    if ((uint8_t)(rh_int + rh_dec + t_int + t_dec) != checksum) return 2;

    // Ghép 2 byte và chia 10 (Công thức riêng của DHT22)
    *humi = (float)((rh_int << 8) | rh_dec) / 10.0f;
    uint16_t raw_temp = ((t_int & 0x7F) << 8) | t_dec;
    *temp = (float)raw_temp / 10.0f;
    if (t_int & 0x80) *temp *= -1.0f;    // Xử lý nếu bit dấu là 1 (Nhiệt độ âm)

    return 0;
}

/* ============================================================================
 * KHỐI 5: TRUYỀN DỮ LIỆU (UART) VÀ VÒNG LẶP CHÍNH
 * Ý nghĩa: Hiển thị kết quả lên màn hình máy tính.
 * ============================================================================ */
void USART1_Init(void) {
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1 | RCC_APB2Periph_GPIOA, ENABLE);
    GPIO_InitTypeDef gpio;
    gpio.GPIO_Pin = GPIO_Pin_9; gpio.GPIO_Mode = GPIO_Mode_AF_PP; gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);            // TX PA9
    gpio.GPIO_Pin = GPIO_Pin_10; gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);            // RX PA10

    USART_InitTypeDef us;
    us.USART_BaudRate = 115200; us.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
    us.USART_WordLength = USART_WordLength_8b; us.USART_StopBits = USART_StopBits_1;
    us.USART_Parity = USART_Parity_No; us.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_Init(USART1, &us); USART_Cmd(USART1, ENABLE);
}

void UART_SendString(char *str) {
    while (*str) {
        USART_SendData(USART1, *str++);
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
    }
}

int main(void) {
    float temp, humi; char buf[50];
    SystemInit(); TIM2_Init(); USART1_Init(); // Khởi tạo toàn bộ hệ thống
    while (1) {
        if (DHT_Read(&temp, &humi) == 0) { // Nếu đọc thành công
            sprintf(buf, "Temp: %.1f C | Humi: %.1f %%\r\n", temp, humi);
            UART_SendString(buf);
        } else {
            UART_SendString("Sensor Error!\r\n");
        }
        Delay_ms(2000); // DHT22 cần nghỉ 2 giây giữa các lần đo để đảm bảo độ chính xác
    }
}