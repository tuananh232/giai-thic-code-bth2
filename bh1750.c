#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_i2c.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_usart.h"
#include "stdio.h"

/* ============================================================================
 * KHỐI 1: ĐỊNH NGHĨA VÀ BIẾN TOÀN CỤC
 * ============================================================================ */
// Địa chỉ I2C của BH1750 khi chân ADDR nối GND là 0x23. 
// STM32 Standard Peripheral yêu cầu địa chỉ 8-bit (0x23 << 1 = 0x46). [cite: 1, 106]
#define BH1750_ADDR 0x46 
#define BH1750_PWR_ON 0x01          // Lệnh bật nguồn cảm biến
#define BH1750_CONT_HRES_MODE 0x10  // Chế độ đo liên tục, độ phân giải 1 Lux

char buffer[50]; // Bộ nhớ đệm để đóng gói chuỗi gửi qua UART

/* ============================================================================
 * KHỐI 2: Cấu hình Delay bằng SysTick
 * Ý nghĩa: Sử dụng bộ đếm hệ thống của lõi Cortex-M để tạo trễ chính xác.
 * ============================================================================ */
void delay_ms(uint16_t time) {
    SysTick->LOAD = 72000 - 1; // 72MHz / 1000 = 72000 tick ứng với 1ms [cite: 746, 750]
    SysTick->VAL = 0;          // Xóa giá trị hiện tại trong thanh ghi đếm
    SysTick->CTRL = 5;         // Bit 0: Enable, Bit 2: Processor Clock (72MHz)
    for(uint16_t i = 0; i < time; i++) {
        // Chờ cờ COUNTFLAG (Bit 16) bật lên 1 khi đếm xong 1ms
        while(!(SysTick->CTRL & (1 << 16))); 
    }
    SysTick->CTRL = 0;         // Tắt SysTick sau khi dùng xong
}

/* ============================================================================
 * KHỐI 3: Cấu hình UART1 (Debug)
 * Ý nghĩa: Xuất dữ liệu cường độ sáng lên màn hình máy tính.
 * ============================================================================ */
void config_uart(void) {
    GPIO_InitTypeDef gpio_pin;
    USART_InitTypeDef usart_init;

    // Cấp clock cho Port A và khối UART1 [cite: 775, 777]
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    // Chân PA9 (TX): Chế độ Alternate Function Push-Pull (Chức năng thay thế đẩy kéo)
    gpio_pin.GPIO_Pin = GPIO_Pin_9;
    gpio_pin.GPIO_Mode = GPIO_Mode_AF_PP;
    gpio_pin.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio_pin);

    // Chân PA10 (RX): Chế độ Floating Input (Đầu vào để trống)
    gpio_pin.GPIO_Pin = GPIO_Pin_10;
    gpio_pin.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio_pin);

    // Cấu hình giao thức UART: 115200 baud, 8 bit dữ liệu, 1 bit dừng [cite: 122, 148]
    usart_init.USART_BaudRate = 115200;
    usart_init.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    usart_init.USART_WordLength = USART_WordLength_8b;
    usart_init.USART_StopBits = USART_StopBits_1;
    usart_init.USART_Parity = USART_Parity_No;
    usart_init.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    
    USART_Init(USART1, &usart_init);
    USART_Cmd(USART1, ENABLE); // Kích hoạt UART1
}

void UART_SendString(char *s) {
    while (*s) {
        USART_SendData(USART1, *s++); // Gửi từng ký tự trong chuỗi
        // Đợi cờ TXE (Transmit Data Register Empty) báo trống mới gửi tiếp
        while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET); 
    }
}

/* ============================================================================
 * KHỐI 4: Cấu hình I2C1 (Giao tiếp cảm biến)
 * Ý nghĩa: Thiết lập chân PB6 (SCL) và PB7 (SDA) để truyền dữ liệu I2C.
 * ============================================================================ */
void Config_I2C(void) {
    GPIO_InitTypeDef GPIO_init;
    I2C_InitTypeDef I2C_init;
    
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE); // Cấp clock cho Port B [cite: 778]
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_I2C1, ENABLE);  // Cấp clock cho khối I2C1 [cite: 756]

    // PB6, PB7: Bắt buộc để chế độ AF_OD (Alternate Function Open Drain) cho I2C
    GPIO_init.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7;
    GPIO_init.GPIO_Mode = GPIO_Mode_AF_OD; 
    GPIO_init.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_init);

    // Cấu hình thông số I2C: Tốc độ chuẩn 100kHz [cite: 67]
    I2C_init.I2C_ClockSpeed = 100000;
    I2C_init.I2C_Mode = I2C_Mode_I2C;
    I2C_init.I2C_DutyCycle = I2C_DutyCycle_2;
    I2C_init.I2C_OwnAddress1 = 0x00;
    I2C_init.I2C_Ack = I2C_Ack_Enable;
    I2C_init.I2C_AcknowledgedAddress = I2C_AcknowledgedAddress_7bit;
    I2C_Init(I2C1, &I2C_init);
    
    I2C_Cmd(I2C1, ENABLE); // Kích hoạt I2C1
}

/* ============================================================================
 * KHỐI 5: Giao tiếp BH1750 (Ghi/Đọc dữ liệu)
 * ============================================================================ */
uint8_t I2C_Write(uint8_t addr, uint8_t cmd) {
    uint32_t timeout = 10000; // Biến đếm chống treo chip [cite: 836, 848]
    
    I2C_GenerateSTART(I2C1, ENABLE); // Tạo điều kiện START
    // Đợi cờ MASTER_MODE_SELECT (EV5) được bật
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_MODE_SELECT)) if(--timeout==0) return 1;

    I2C_Send7bitAddress(I2C1, addr, I2C_Direction_Transmitter); // Gửi địa chỉ ghi
    timeout = 10000;
    // Đợi cờ MASTER_TRANSMITTER_MODE_SELECTED (EV6)
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_TRANSMITTER_MODE_SELECTED)) if(--timeout==0) return 2;

    I2C_SendData(I2C1, cmd); // Gửi lệnh (Power On hoặc Mode)
    timeout = 10000;
    // Đợi cờ MASTER_BYTE_TRANSMITTED (EV8) báo đã gửi xong
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_BYTE_TRANSMITTED)) if(--timeout==0) return 3;

    I2C_GenerateSTOP(I2C1, ENABLE); // Tạo điều kiện STOP
    return 0;
}

void BH1750_Init(void) {
    delay_ms(50); 
    // Gửi lệnh bật nguồn. Nếu lỗi in ra thông báo qua UART.
    if(I2C_Write(BH1750_ADDR, BH1750_PWR_ON) != 0) UART_SendString("BH1750: Error Power On\n");
    // Thiết lập chế độ đo liên tục độ phân giải 1 Lux
    if(I2C_Write(BH1750_ADDR, BH1750_CONT_HRES_MODE) != 0) UART_SendString("BH1750: Error Config Mode\n");
    delay_ms(200); // Đợi cảm biến khởi động xong
}

uint16_t BH1750_ReadLight(void) {
    uint32_t timeout = 10000;
    uint8_t h, l;

    I2C_GenerateSTART(I2C1, ENABLE); // Tạo điều kiện START
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_MODE_SELECT)) if(--timeout==0) return 0;

    I2C_Send7bitAddress(I2C1, BH1750_ADDR, I2C_Direction_Receiver); // Gửi địa chỉ đọc
    timeout = 10000;
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_RECEIVER_MODE_SELECTED)) if(--timeout==0) return 0;

    // Đợi nhận Byte cao (H-Byte)
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_BYTE_RECEIVED));
    h = I2C_ReceiveData(I2C1);

    // Tắt bit ACK (báo cho cảm biến đây là byte cuối Master muốn nhận)
    I2C_AcknowledgeConfig(I2C1, DISABLE);
    I2C_GenerateSTOP(I2C1, ENABLE); // Gửi tín hiệu dừng STOP

    // Đợi nhận Byte thấp (L-Byte)
    while(!I2C_CheckEvent(I2C1, I2C_EVENT_MASTER_BYTE_RECEIVED));
    l = I2C_ReceiveData(I2C1);

    I2C_AcknowledgeConfig(I2C1, ENABLE); // Bật lại ACK cho các lần giao tiếp sau

    // Giá trị Lux = (MSB << 8 | LSB) / 1.2 theo datasheet [cite: 129]
    return (uint16_t)((h << 8) | l) / 1.2;
}

/* ============================================================================
 * KHỐI 6: Vòng lặp chính (Main Loop)
 * ============================================================================ */
int main(void) {
    config_uart();
    Config_I2C();
    
    UART_SendString("--- He thong bat dau ---\n");
    BH1750_Init();
    UART_SendString("--- Khoi tao xong ---\n");

    while(1) {
        uint16_t lux = BH1750_ReadLight(); // Đọc giá trị ánh sáng
        sprintf(buffer, "Cuong do sang: %u Lux\n", lux); // Định dạng chuỗi
        UART_SendString(buffer); // In ra UART
        delay_ms(1000); // Lấy mẫu mỗi giây
    }
}