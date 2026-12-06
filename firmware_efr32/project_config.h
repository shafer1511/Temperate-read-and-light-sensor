#ifndef PROJECT_CONFIG_H
#define PROJECT_CONFIG_H

#include <stdint.h>
#include <stdbool.h>

/*===========================================================================
 * CAU HINH CAM BIEN THU 2 (KHAC CHUAN GIAO TIEP I2C VOI BH1750)
 * - SENSOR2_MODE_INTERNAL_IADC (0): Dung IADC0 doc AVDD (mV) + EMU die temp.
 * - SENSOR2_MODE_DHT22_1WIRE   (1): Dung DHT22/AM2302 qua 1-Wire (PD02).
 * - SENSOR2_MODE_MAX31855_SPI  (2): Mac dinh — Module MAX31855K (IC M31855K)
 *   giao tiep Hardware SPI USART2 3-day chi doc (EXP_6/EXP_11/EXP_13, 3.3V ONLY,
 *   chia se bus USART2 voi Memory LCD qua DBUS route dong, giu nguyen chan noi).
 * - SENSOR2_MODE_MAX6675_SPI   (3): Tuong thich du phong neu dung IC MAX6675.
 *===========================================================================*/
#define SENSOR2_MODE_INTERNAL_IADC  0
#define SENSOR2_MODE_DHT22_1WIRE    1
#define SENSOR2_MODE_MAX31855_SPI   2
#define SENSOR2_MODE_MAX6675_SPI    3

#ifndef SENSOR2_MODE
#define SENSOR2_MODE                SENSOR2_MODE_MAX31855_SPI
#endif

/* Chan DHT22 1-Wire du phong: EXP_11 = PD02 */
#define DHT22_PORT                  gpioPortD
#define DHT22_PIN                   2U

/* Dia chi I2C 7-bit cua GY-302 BH1750 */
#define BH1750_I2C_ADDR_LOW         0x23U   /* ADDR = GND hoac tha noi (mac dinh) */
#define BH1750_I2C_ADDR_HIGH        0x5CU   /* ADDR = VCC */

/* Cau hinh Hardware SPI USART2 cho MAX31855K / MAX6675 (3-day chi doc, chia se voi LCD) */
#define MAX_SPI_USART               USART2
#define MAX_SPI_USART_NUM           2U
#define MAX_SPI_CLOCK               cmuClock_USART2
#define MAX_SPI_BITRATE             1000000U
#define MAX_SPI_MISO_PORT           gpioPortC
#define MAX_SPI_MISO_PIN            1U      /* EXP_6  = PC01 (DO / SO) */
#define MAX_SPI_CS_PORT             gpioPortD
#define MAX_SPI_CS_PIN              2U      /* EXP_11 = PD02 (CS Active Low) */
#define MAX_SPI_CLK_PORT            gpioPortD
#define MAX_SPI_CLK_PIN             3U      /* EXP_13 = PD03 (CLK / SCK) */

/* Ten thiet bi quang ba BLE (toi da 10 ky tu de tong goi ADV <= 31 bytes) */
#define DEVICE_BLE_NAME             "IoT26_LUXT"
#define BLE_ADV_COMPANY_ID          0x02FFU

/* Gioi han cau hinh chu ky lay mau & quang ba BLE (ms) */
#define DEFAULT_SAMPLE_PERIOD_MS    1000U
#define MIN_SAMPLE_PERIOD_MS        200U
#define MAX_SAMPLE_PERIOD_MS        10000U

#define DEFAULT_ADV_PERIOD_MS       200U
#define MIN_ADV_PERIOD_MS           100U
#define MAX_ADV_PERIOD_MS           10000U

/* Che do loc du lieu so */
typedef enum {
  FILTER_NONE       = 0,  /* Du lieu tho (Raw) */
  FILTER_MOVING_AVG = 1,  /* Trung binh truot cua so 5 mau */
  FILTER_MEDIAN5    = 2,  /* Loc trung vi cua so 5 mau (khu nhieu gai) */
  FILTER_EMA        = 3   /* Loc thong thap ham mu EMA (alpha = 0.3) */
} filter_mode_t;

/* Bitmask chon cam bien hoat dong */
#define SENSOR_MASK_S1              0x01U   /* BH1750 (I2C0) */
#define SENSOR_MASK_S2              0x02U   /* MAX31855K (SPI USART2) */
#define DEFAULT_SENSOR_MASK         (SENSOR_MASK_S1 | SENSOR_MASK_S2)

#endif /* PROJECT_CONFIG_H */
