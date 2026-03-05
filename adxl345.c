#include "stm32f10x.h"
#include "stm32f10x_gpio.h"
#include "stm32f10x_rcc.h"
#include "stm32f10x_spi.h"
#include "stm32f10x_usart.h"
#include <stdio.h>

/* ============================================================================
 * KHỐI 1: KHAI BÁO NGUYÊN MẪU HÀM (PROTOTYPES)
 * Ý nghĩa: Thông báo cho trình biên dịch sự tồn tại của các hàm trước khi sử dụng.
 * ============================================================================ */
void delay_ms(uint16_t t);
void UART_Config(void);
void UART_SendChar(char c);
void UART_SendString(char *s);
void SPI_Config(void);
uint8_t SPI_Transfer(uint8_t data);
void ADXL345_Write(uint8_t reg, uint8_t data);
uint8_t ADXL345_ReadReg(uint8_t reg);
void ADXL345_Init(void);
void ADXL345_ReadXYZ(int16_t *x, int16_t *y, int16_t *z);

/* ============================================================================
 * KHỐI 2: ĐỊNH NGHĨA THANH GHI VÀ CHÂN CS
 * ============================================================================ */
#define ADXL345_DEVID        0x00    // Thanh ghi chứa ID của thiết bị (mặc định 0xE5)
#define ADXL345_POWER_CTL    0x2D    // Thanh ghi điều khiển nguồn
#define ADXL345_DATA_FORMAT  0x31    // Thanh ghi cấu hình định dạng dữ liệu
#define ADXL345_DATAX0       0x32    // Thanh ghi chứa dữ liệu trục X (bắt đầu chuỗi X,Y,Z)

// Macro điều khiển chân Chip Select (CS) - Kỹ thuật đặc trưng của SPI
#define CS_LOW()   GPIO_ResetBits(GPIOA, GPIO_Pin_4) // Kéo CS xuống thấp: Bắt đầu giao tiếp
#define CS_HIGH()  GPIO_SetBits(GPIOA, GPIO_Pin_4)    // Kéo CS lên cao: Kết thúc giao tiếp

/* ============================================================================
 * KHỐI 3: HÀM DELAY VÀ UART
 * ============================================================================ */
void delay_ms(uint16_t t)
{
    // Vòng lặp rỗng để tạo trễ, phụ thuộc vào tốc độ xử lý của CPU
    for(volatile uint32_t i=0; i < (uint32_t)t*8000; i++);
}

void UART_Config(void)
{
    GPIO_InitTypeDef gpio;
    USART_InitTypeDef usart;

    // Cấp clock cho PORT A và USART1
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    // Cấu hình chân TX (PA9): Chế độ chức năng thay thế đẩy kéo (AF_PP)
    gpio.GPIO_Pin = GPIO_Pin_9;
    gpio.GPIO_Mode = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    // Cấu hình thông số UART: 115200 baud
    usart.USART_BaudRate = 115200;
    usart.USART_WordLength = USART_WordLength_8b;
    usart.USART_StopBits = USART_StopBits_1;
    usart.USART_Parity = USART_Parity_No;
    usart.USART_Mode = USART_Mode_Tx;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;

    USART_Init(USART1, &usart);
    USART_Cmd(USART1, ENABLE);
}

void UART_SendString(char *s)
{
    while(*s) {
        USART_SendData(USART1, (uint16_t)*s++);
        while(USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET); // Đợi truyền xong
    }
}

/* ============================================================================
 * KHỐI 4: CẤU HÌNH SPI1 (GIAO THỨC TỐC ĐỘ CAO)
 * ============================================================================ */
void SPI_Config(void)
{
    GPIO_InitTypeDef gpio;
    SPI_InitTypeDef spi;

    // Cấp clock cho Port A và khối SPI1
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_SPI1, ENABLE);

    // Cấu hình SCK (PA5) và MOSI (PA7) làm chức năng thay thế (AF_PP)
    gpio.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_7;
    gpio.GPIO_Mode = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);

    // Cấu hình MISO (PA6) là đầu vào Floating
    gpio.GPIO_Pin = GPIO_Pin_6;
    gpio.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &gpio);

    // Cấu hình chân Chip Select (CS - PA4) là đầu ra thông thường
    gpio.GPIO_Pin = GPIO_Pin_4;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &gpio);
    CS_HIGH(); // Mặc định để CS mức cao (không giao tiếp)

    // Cấu hình thông số SPI: Master, Mode 3
    spi.SPI_Direction = SPI_Direction_2Lines_FullDuplex;
    spi.SPI_Mode = SPI_Mode_Master;
    spi.SPI_DataSize = SPI_DataSize_8b;

    // QUAN TRỌNG: Mode 3 (CPOL=High, CPHA=2Edge)
    spi.SPI_CPOL = SPI_CPOL_High;   // Chân SCK mặc định ở mức cao
    spi.SPI_CPHA = SPI_CPHA_2Edge; // Lấy mẫu dữ liệu ở cạnh xung thứ 2

    spi.SPI_NSS = SPI_NSS_Soft;     // Quản lý chân CS bằng phần mềm
    spi.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_16; // Tốc độ SPI
    spi.SPI_FirstBit = SPI_FirstBit_MSB; // Truyền bit trọng số lớn nhất trước
    spi.SPI_CRCPolynomial = 7;

    SPI_Init(SPI1, &spi);
    SPI_Cmd(SPI1, ENABLE);
}

/* ============================================================================
 * KHỐI 5: TRUYỀN NHẬN DỮ LIỆU SPI VÀ DRIVER ADXL345
 * ============================================================================ */
uint8_t SPI_Transfer(uint8_t data)
{
    // Đợi cho đến khi thanh ghi truyền trống
    while(SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_TXE) == RESET);
    SPI_I2S_SendData(SPI1, data); // Gửi dữ liệu

    // Đợi cho đến khi nhận được dữ liệu trả về
    while(SPI_I2S_GetFlagStatus(SPI1, SPI_I2S_FLAG_RXNE) == RESET);
    return (uint8_t)SPI_I2S_ReceiveData(SPI1); // Trả về byte nhận được
}

void ADXL345_Write(uint8_t reg, uint8_t data)
{
    CS_LOW();                // Bắt đầu khung truyền
    SPI_Transfer(reg);       // Gửi địa chỉ thanh ghi cần ghi
    SPI_Transfer(data);      // Gửi giá trị cần nạp vào thanh ghi
    CS_HIGH();               // Kết thúc khung truyền
}

uint8_t ADXL345_ReadReg(uint8_t reg)
{
    uint8_t value;
    CS_LOW();
    SPI_Transfer(0x80 | reg); // 0x80 (Bit 7 = 1) báo hiệu lệnh READ
    value = SPI_Transfer(0x00); // Gửi byte giả (Dummy) để nhận dữ liệu về
    CS_HIGH();
    return value;
}

void ADXL345_Init(void)
{
    // Cấu hình định dạng: Full resolution, +/- 16g
    ADXL345_Write(ADXL345_DATA_FORMAT, 0x0B);
    // Bật chế độ đo (Measurement mode)
    ADXL345_Write(ADXL345_POWER_CTL, 0x08);
}

void ADXL345_ReadXYZ(int16_t *x, int16_t *y, int16_t *z)
{
    CS_LOW();

    // 0xC0 = Read (bit 7=1) + Multibyte (bit 6=1) để đọc liên tiếp 6 byte
    SPI_Transfer(0xC0 | ADXL345_DATAX0);

    // Đọc X (2 byte), Y (2 byte), Z (2 byte) - Ghép nối bit để thành số 16-bit
    *x = SPI_Transfer(0x00);         // LSB
    *x |= (SPI_Transfer(0x00) << 8); // MSB

    *y = SPI_Transfer(0x00);         // LSB
    *y |= (SPI_Transfer(0x00) << 8); // MSB

    *z = SPI_Transfer(0x00);         // LSB
    *z |= (SPI_Transfer(0x00) << 8); // MSB

    CS_HIGH();
}

/* ============================================================================
 * KHỐI 6: VÒNG LẶP CHÍNH (MAIN LOOP)
 * ============================================================================ */
int main(void)
{
    int16_t x, y, z;
    uint8_t id;
    char buffer[100];

    SystemInit();
    UART_Config();
    SPI_Config();

    // Kiểm tra kết nối bằng cách đọc Device ID
    id = ADXL345_ReadReg(ADXL345_DEVID);
    sprintf(buffer, "Device ID: %d\r\n", id);
    UART_SendString(buffer);

    ADXL345_Init(); // Khởi tạo cảm biến
    UART_SendString("ADXL345 Ready\r\n");

    while(1)
    {
        ADXL345_ReadXYZ(&x, &y, &z); // Đọc tọa độ 3 trục

        sprintf(buffer, "X:%d  Y:%d  Z:%d\r\n", x, y, z);
        UART_SendString(buffer);

        delay_ms(500); // Lấy mẫu mỗi 0.5 giây
    }
}