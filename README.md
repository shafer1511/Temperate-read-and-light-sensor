# HƯỚNG DẪN TỪNG BƯỚC MỞ, CẤU HÌNH VÀ CHẠY CÂU 1 — ĐỒ ÁN MÔN HỌC 2026

> **Phần cứng:** `BRD4180B` (`EFR32MG21A020F1024IM32`) + Mainboard `BRD4001A`  
> **2 Cảm biến (2 chuẩn khác nhau):** **GY-302 BH1750** (`I²C0`) + **MAX31855K (`M31855K`) Type-K** (`SPI USART2`)  
> **Môi trường:** Simplicity Studio v5 (`simplicity_sdk 2024.6.2`) + MinGW-w64 GCC + Python 3.11  
> **Thư mục mã nguồn:** `D:\Docs\Fourth-year\IoT-and-Data\DoAn2026_Cau1`

---

## 1. BẢNG ÁNH XẠ ĐÁP ỨNG PHIẾU ĐÁNH GIÁ ĐỒ ÁN 2026 (MỤC A – H)

| Mục đánh giá | Điểm tối đa | Cách hệ thống triển khai |
| :--- | :---: | :--- |
| **A. 2 cảm biến (2 chuẩn khác nhau)** | **2,0đ** | **Cảm biến 1 (`I²C0`):** **GY-302 BH1750** tự viết driver I²C (`0x23` / auto-fallback `0x5C`), gửi opcode `0x01`/`0x07`/`0x10`, đọc 2 byte Big-Endian quy đổi Lux (`counts / 1.2`), phát hiện bão hòa `0xFFFF`, hỗ trợ 4 bộ lọc số (`RAW`, `Moving Avg 5`, `Median 5`, `EMA`).<br>**Cảm biến 2 (`SPI` — `USART2` 3 dây, chia sẻ bus với LCD qua DBUS route động):** **MAX31855K (`M31855K`) + cặp nhiệt điện Type-K (`-200 → +1350°C`)** tự viết driver Hardware SPI Mode 0, đọc khung 32-bit, tách đồng thời **nhiệt độ đầu dò (14-bit, `0.25°C`)** + **nhiệt độ môi trường nội bộ Cold-Junction (12-bit, `0.0625°C`)**, kiểm tra bit dự trữ `D17`/`D3` và 3 cờ lỗi phần cứng (`OPEN TC`, `SHORT GND`, `SHORT VCC`). *(Có sẵn chế độ dự phòng `MAX6675`, `DHT22 1-Wire` và `IADC0/EMU` trong `project_config.h`).* |
| **B. Mạch phần cứng & kiểm thử** | **1,0đ** | Sơ đồ đấu nối EXP Header + Breadboard chia nguồn `3V3`/`GND` rõ ràng bên dưới. |
| **C. UART & ứng dụng PC viết bằng C** | **1,5đ** | `pc_app_c/pc_iot_monitor.exe` viết 100% bằng **C (Win32 API + WinHTTP)**: đóng khung `$BODY*CRC16\r\n`, kiểm lỗi CRC-16 CCITT, tự động kết nối lại COM khi rút cáp, gửi `$CFG` có Retry + `$ACK` xác nhận hai chiều. |
| **D. LCD và chu kỳ lấy mẫu** | **1,0đ** | Hiển thị trên Memory LCD `LS013B7DH03` (128×128): cường độ sáng BH1750 (Lọc/Raw `lx`), nhiệt độ đầu dò Type-K + nhiệt độ môi trường Cold-Junction (`°C`), `T_smp`, `BLE ADV`, bộ lọc, bộ đếm `#seq`. Thay đổi chu kỳ từ PC cập nhật ngay lên LCD, dùng `app_timer` không chặn tác vụ chính. |
| **E. BLE Advertising** | **1,0đ** | Quảng bá tên **`IoT26_LUXT`** + gói **Manufacturer Specific Data (`0x02FF`, version `0x02`)** 11 byte chứa giá trị Lux, nhiệt độ đầu dò Type-K, nhiệt độ môi trường Cold-Junction, chu kỳ lấy mẫu, chu kỳ ADV, cờ trạng thái. Có đổi được chu kỳ Advertising trực tiếp từ PC. |
| **F. Cơ sở dữ liệu & truy vấn (F4)** | **1,5đ** | `backend_db/server.py` (SQLite WAL + REST API xác thực `X-API-Key` + chống trùng `UNIQUE(device_id, client_event_id)` + gắn cờ anomaly `s2_open_thermocouple` / `s1_saturated` + `PRAGMA integrity_check` + đồng bộ **Supabase Cloud** nền). Phía C có `offline_queue.jsonl` tự động lưu đệm và retry khi mất mạng/tắt server. |
| **G. Độ tin cậy & demo** | **1,0đ** | Có log kiểm chứng, bộ đếm lỗi CRC/I2C/SPI, tự phục hồi kết nối COM & Server, có chế độ Mô phỏng để test trước. |
| **Điểm cộng 1 (Analyze & Đồ thị)** | **+0,5đ** | Dashboard `http://127.0.0.1:8080` vẽ đồ thị Real-time (BH1750 Raw vs Filtered vs MA5; MAX31855K Đầu dò vs Môi trường CJ), tính Min/Max/Mean/Median/StdDev/Trend Slope, Histogram phân bố Lux, Jitter chu kỳ, xuất CSV. |

---

## 2. LƯU Ý PHẦN CỨNG QUAN TRỌNG & SƠ ĐỒ ĐẤU NỐI (`BRD4001A EXP HEADER`)

### ⚠️ 3 lưu ý BẮT BUỘC kiểm tra trước khi cấp nguồn
1. **CHỈ CẤP NGUỒN `3.3V` (`EXP_20`) CHO MODULE `MAX6675 / MAX31855` — TUYỆT ĐỐI KHÔNG CẤP `5V`!**
   - Bo mạch xanh dương in cả hai chữ `MAX6675 / MAX31855` nhưng gắn IC **`M31855K`** (không có IC ổn áp 3.3V trên bo). Điện áp hoạt động tối đa của `MAX31855` là **3.6V** — cấp `5V` sẽ hỏng chip ngay.
2. **Hàn chắc thanh header & domino xanh** trên cả `GY-302 BH1750` và `MAX31855K` trước khi cắm breadboard (không cắm gá lỏng chân).
3. **Đấu đúng cực dây đầu dò Type-K vào domino:**
   - Trên bo `MAX31855K` ghi **`Red -`** và **`Yellow +`** (chuẩn màu ANSI của Mỹ).
   - Nếu dây Type-K bạn mua theo chuẩn IEC (dây **Xanh lá `+`** / **Trắng `-`**, hoặc khi thử hơ nóng mà nhiệt độ lại **giảm xuống**), chỉ cần **đảo lại 2 đầu dây** ở domino là chuẩn.

### Bảng nối chân tổng thể (Dùng Breadboard chia `3V3` từ `EXP_20` và `GND` từ `EXP_1`)

#### A. Cảm biến 1: `GY-302 BH1750` (Giao tiếp `I²C0`)
| Chân trên BH1750 | Chân trên BRD4001A EXP Header | Chân EFR32MG21 | Ghi chú |
| :---: | :---: | :---: | :--- |
| **VCC** | **EXP_20** *(qua rail +3V3 breadboard)* | `3V3` | Nguồn 3.3V |
| **GND** | **EXP_1** *(qua rail GND breadboard)* | `GND` | Mass chung |
| **SCL** | **EXP_7** | `PB00` (`I2C0_SCL`) | Xung nhịp I²C |
| **SDA** | **EXP_9** | `PB01` (`I2C0_SDA`) | Dữ liệu I²C |
| **ADDR / ADD** | **EXP_1** (`GND`) | `GND` | Chọn địa chỉ `0x23` (code tự fallback `0x5C` nếu kéo lên 3V3) |

#### B. Cảm biến 2: `MAX31855K` (`M31855K`) (Giao tiếp `Hardware SPI — USART2`, chia sẻ bus động, 3 dây chỉ đọc)
| Chân trên MAX31855K | Chân trên BRD4001A EXP Header | Chân EFR32MG21 | Ghi chú |
| :---: | :---: | :---: | :--- |
| **VCC** | **EXP_20** *(qua rail +3V3 breadboard)* | `3V3` | **CHỈ 3.3V — KHÔNG DÙNG 5V** |
| **GND** | **EXP_1** *(qua rail GND breadboard)* | `GND` | Mass chung |
| **DO** *(Data Out / MISO)* | **EXP_6** | `PC01` (`USART2_RX`) | Dữ liệu SPI từ MAX31855 về MCU |
| **CS** *(Chip Select)* | **EXP_11** | `PD02` (`GPIO_CS`) | Chọn chip Active-Low (do driver điều khiển) |
| **CLK** *(Clock / SCK)* | **EXP_13** | `PD03` (`USART2_CLK`) | Xung nhịp SPI Mode 0 (~1.1 MHz) |

> **Lưu ý không xung đột chân:** Trên `EFR32MG21`, `USART1` chỉ hỗ trợ Port A/B, còn `USART2` hỗ trợ Port C/D nên driver tự động lưu/khôi phục `GPIO->USARTROUTE[2]` để chia sẻ sạch Hardware SPI `USART2` giữa Memory LCD (`PC00`/`PC02`, CS `PC03` active-HIGH) và MAX31855K (`PC01`/`PD03`, CS `PD02` active-LOW) — giữ nguyên toàn bộ dây cắm EXP. `USART0` (`PA05`/`PA06`) dùng cho VCOM UART (`COM9`), `I2C0` (`PB00`/`PB01`) dùng cho BH1750. Không bật `simple_led` (`PD02`/`PD03`) hay `simple_button` (`PB00`/`PB01`) trong `.slcp` để tránh đụng chân.

---

## 3. BƯỚC 1 — CẤU HÌNH & BUILD FIRMWARE TRONG SIMPLICITY STUDIO v5

### 3.1. Project hiện tại (`do_an_ck`) và đồng bộ mã nguồn
- Workspace Simplicity Studio v5 đang dùng: `C:\Users\admin\SimplicityStudio\v5_workspace\do_an_ck`
- SDK: `simplicity_sdk 2024.6.2`, Board: `BRD4180B` (`EFR32MG21A020F1024IM32`), Toolchain: `GNU ARM v12.2.1 - Default`.
- Các Software Components đã cài sẵn trong `do_an_ck`:
  1. `IO Stream: USART [vcom]` — `115200`, Flow control = `None`, RX buffer = `256`
  2. `Board Control` — `Enable Virtual COM UART = ON`, `Enable Display = ON`
  3. `I2CSPM [inst]` — `I2C0`, `Standard mode (100kbit/s)`, `SCL = PB00`, `SDA = PB01`
  4. `GLIB Graphics Library` + `Memory LCD` (`LS013B7DH03`)
  5. `IADC` (`emlib_iadc`), `USART` (`emlib_usart`), `Microsecond Delay` (`sl_udelay`), `App Timer` (`app_timer`)
  6. `SL_STACK_SIZE = 4096`

### 3.2. Danh sách file firmware trong `DoAn2026_Cau1\firmware_efr32\`
- `project_config.h` — Chọn `SENSOR2_MODE_MAX31855_SPI (2)`, chân SPI `USART2`, địa chỉ BH1750, tên BLE `IoT26_LUXT`
- `i2c_driver.h`, `i2c_driver.c` — Giao tiếp I²C raw bytes & thanh ghi
- `bh1750_driver.h`, `bh1750_driver.c` — Driver BH1750 + 4 bộ lọc số
- `sensor2_driver.h`, `sensor2_driver.c` — Driver Hardware SPI `USART2` (chia sẻ bus với LCD) cho MAX31855K (kèm mode dự phòng MAX6675 / DHT22 / IADC)
- `lcd_display.h`, `lcd_display.c` — Hiển thị LCD `LS013B7DH03`
- `ble_custom_adv.h`, `ble_custom_adv.c` — Đóng gói quảng bá BLE Manufacturer Data `0x02FF`
- `uart_protocol.h`, `uart_protocol.c` — Giao thức `$DATA` / `$CFG` / `$ACK` / `$ERR` + CRC-16 CCITT
- `app.h`, `app.c`, `main.c`

> **Quy trình đồng bộ khi sửa code firmware:** Chép toàn bộ `.c`/`.h` từ `DoAn2026_Cau1\firmware_efr32\` sang `C:\Users\admin\SimplicityStudio\v5_workspace\do_an_ck\`, xóa các file driver cũ không dùng (nếu có), chạm lại `LastWriteTime` cho các file trong `do_an_ck\` rồi **Build Project** (0 lỗi) và **Flash/Run** lên kit.

---

## 4. BƯỚC 2 — CHẠY BACKEND DATABASE & DASHBOARD PHÂN TÍCH

1. Mở thư mục `D:\Docs\Fourth-year\IoT-and-Data\DoAn2026_Cau1\backend_db\`.
2. Nhấp đúp **`start_server.bat`** (hoặc chạy `python server.py`).
3. Mở trình duyệt truy cập **`http://127.0.0.1:8080`** để xem Dashboard real-time (BH1750 Lux + MAX31855K Đầu dò/Môi trường + Histogram + Thống kê + Bảng lịch sử).

### (Tuỳ chọn F4 Online — Bật đồng bộ Cloud Supabase)
1. Tạo project miễn phí trên [supabase.com](https://supabase.com), vào **SQL Editor**, chạy toàn bộ nội dung file `backend_db/supabase_schema.sql`. *(Nếu trước đây đã tạo bảng cũ có `dist_mm`, hãy drop bảng cũ hoặc thêm cột `lux`, `lux_raw`, `amb_temp_c`, `s2_err` trước khi đồng bộ).*
2. Vào **Project Settings → API**, lấy `Project URL` và `anon public key`.
3. Điền vào `backend_db/backend_config.json`, đổi `"enabled": true`, rồi khởi động lại `start_server.bat`.

---

## 5. BƯỚC 3 — CHẠY ỨNG DỤNG PC VIẾT BẰNG C (`pc_app_c`)

1. Mở thư mục `D:\Docs\Fourth-year\IoT-and-Data\DoAn2026_Cau1\pc_app_c\`.
2. Chạy **`build.bat`** để biên dịch `test_protocol.exe` và `pc_iot_monitor.exe` (0 lỗi, unit test PASS).
3. Nhấp đúp **`pc_iot_monitor.exe`**:
   - **Test không cần kit:** Tick **`Mo phong (Khong can Kit)`** → kiểm tra dữ liệu BH1750 (`lux`) và MAX31855K (`temp` + `amb_temp`) chảy lên giao diện C và Dashboard `http://127.0.0.1:8080`.
   - **Chạy với kit EFR32xG21 thật:** Bỏ tick `Mo phong`, bấm **`Quet COM`**, chọn cổng **JLink CDC UART Port** (`COM9`), bấm **`Ket noi`**.
   - **Test cấu hình hai chiều:** Nhập `Chu ky lay mau (ms)` (vd `500`), `Chu ky BLE ADV (ms)` (vd `500`), chọn `Bo loc du lieu` (`Median Filter (5)`), bấm **`Gui Cau hinh ($CFG)`** → ô log báo `MCU ACK` và LCD trên kit đổi ngay `T_smp: 500 ms`, `BLE: 500ms`, `F:MED`.

### Định dạng khung UART `$DATA` (115200 8N1)
```text
$DATA,seq=42,lux=385,lux_raw=392,s1_ok=1,s1_st=0,temp=3425,amb=2812,s2_aux=2812,s2_ok=1,s2_mode=2,s2_err=0,period=1000,adv=200,filt=1,mask=3*XXXX\r\n
```
- `lux` / `lux_raw`: cường độ sáng đã lọc / thô (`lx`)
- `temp`: nhiệt độ đầu dò Type-K (`°C × 100`, vd `3425` = `34.25 °C`, hỗ trợ số âm đến `-200.00 °C`)
- `amb`: nhiệt độ môi trường Cold-Junction trên IC MAX31855K (`°C × 100`, vd `2812` = `28.12 °C`)
- `s2_mode`: `2` = MAX31855K SPI (`3` = MAX6675, `1` = DHT22, `0` = IADC/EMU)
- `s2_err`: `0=OK`, `1=OPEN_TC`, `2=SHORT_GND`, `3=SHORT_VCC`, `4=SPI_NO_RESP`, `5=FRAME_ERR`, `6=DISABLED`

---

## 6. BƯỚC 4 — KIỂM TRA BLE ADVERTISING TRÊN ĐIỆN THOẠI

1. Mở ứng dụng **Simplicity Connect** (hoặc **nRF Connect**) trên điện thoại, bật Bluetooth + Vị trí.
2. Vào **Scan** → tìm thiết bị tên **`IoT26_LUXT`**.
3. Mở rộng **Manufacturer Specific Data** (Company ID: `0x02FF`), giải mã 11 byte payload theo bảng sau (Big-Endian cho số 16-bit):

| Vị trí byte sau Company ID (`FF 02`) | Ý nghĩa | Công thức giải mã |
| :---: | :--- | :--- |
| Byte `0` | Phiên bản gói tin | `0x02` |
| Byte `1` | Cờ trạng thái (`status_flags`) | `bit0`: S1 OK, `bit1`: S2 OK, `bit2`: S2 đang lỗi, `bit3`: S1 bão hòa, `bit4..5`: Bộ lọc, `bit6..7`: `s2_mode` (`2` = MAX31855K) |
| Byte `2..3` | Cường độ sáng BH1750 (`lux`) | `(b2 << 8) \| b3` (vd `01 81` = `385 lx`; `FF FF` = lỗi I²C) |
| Byte `4..5` | Nhiệt độ đầu dò Type-K (`°C × 100`, int16) | `((int16)((b4 << 8) \| b5)) / 100.0` (vd `0D 61` = `3425` = `34.25 °C`) |
| Byte `6..7` | Nhiệt độ môi trường CJ (`°C × 100`, int16) | `((int16)((b6 << 8) \| b7)) / 100.0` (vd `0A FC` = `2812` = `28.12 °C`) |
| Byte `8` | Chu kỳ lấy mẫu (×100 ms) | `b8 × 100` ms (vd `0A` = `1000 ms`) |
| Byte `9` | Chu kỳ BLE ADV (×100 ms) | `b9 × 100` ms (vd `02` = `200 ms`) |
| Byte `10` | Sequence byte thấp | `0..255` tăng dần mỗi lần đo |

---

## 7. CHECKLIST KIỂM THỬ ĐỘ TIN CẬY TRƯỚC KHI CHẤM (MỤC G & F4)

- [ ] **Thử thực tế BH1750:** Che tay lên mắt cảm biến (Lux tụt về vài lx), rọi đèn flash điện thoại (Lux tăng lên hàng nghìn lx) → kiểm chứng LCD, PC App C, BLE và Dashboard đổi đồng bộ.
- [ ] **Thử thực tế MAX31855K:** Kẹp tay hoặc hơ ấm đầu dò Type-K → nhiệt độ đầu dò tăng ngay trong khi nhiệt độ môi trường `Amb` giữ ổn định; nếu hơ nóng mà số lại giảm thì đảo 2 đầu dây Type-K ở domino.
- [ ] **Thử phát hiện lỗi đứt đầu dò (`OPEN TC`):** Tháo 1 đầu dây Type-K khỏi domino khi đang chạy → LCD hiện `S2(SPI): OPEN TC` nhưng dòng `Amb:` vẫn tiếp tục cập nhật nhiệt độ phòng; PC App C báo `LOI (OPEN TC)` và Backend tự gắn cờ anomaly `s2_open_thermocouple`.
- [ ] **Cấu hình hai chiều & phục hồi kết nối:** Đổi `T_smp` (`1000 → 500 → 2000 ms`) thấy `$ACK` + LCD đổi theo; rút/cắm lại cáp USB thấy PC App C tự reconnect sau ~3s; tắt/bật lại `server.py` thấy `offline_queue.jsonl` đẩy bù sạch dữ liệu không mất và không trùng.
