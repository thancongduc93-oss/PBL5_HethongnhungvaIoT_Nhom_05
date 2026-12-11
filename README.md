# BeatBox Smart Light — Đèn LED Thông Minh Đồng Bộ Âm Nhạc (ESP32-C3 & ESP RainMaker)

> **PBL5: Hệ thống nhúng và IoT – Nhóm 05** (Khoa Điện tử và Trí tuệ nhân tạo – Trường Đại học Bách khoa – Đại học Đà Nẵng)
>
> **Thành viên nhóm:**
> - **Trương Vĩnh Thiện** – `22KTMT1` – `106220235`
> - **Thân Công Đức** – `22KTMT2` – `106220249`
> - **Ngô Trung Chinh** – `22KTMT1` – `106220211`
>
> **GVHD:** TS. Nguyễn Văn Hiếu

---

## Tổng quan hệ thống

**BeatBox Smart Light** là thiết bị nhúng tích hợp máy phát nhạc số từ thẻ nhớ MicroSD và hệ thống đèn 8 LED WS2812 đồng bộ theo nhịp điệu âm nhạc thời gian thực trên vi điều khiển **ESP32-C3-DevKitM-1** (**ESP-IDF v6.0.3**).

### Tính năng chính
- **Kiến trúc Offline-First:** Khởi chạy trình phát nhạc WAV, hiệu ứng LED và 4 nút nhấn vật lý độc lập ngay cả khi chưa có Wi-Fi.
- **Âm thanh I2S DMA & Phát hiện nhịp RMS–EMA:** Đọc tệp WAV 16-bit PCM (8–48 kHz) từ MicroSD FAT32 LFN qua SPI2 (10 MHz) với bộ đệm `12 × 512` khung I2S DMA, tính năng lượng hiệu dụng bằng số nguyên 64-bit tối ưu cho RISC-V không có FPU.
- **Điều khiển 8 LED WS2812 (RMT IRAM-Safe):** 3 chế độ (`Beat Sync` có đóng băng thanh VU khi tạm dừng, `Rainbow`, `Chill`), bảo vệ nhất quán trạng thái đèn tắt và chỉnh màu HSV riêng trong chế độ `Chill`.
- **Kết nối đa phương thức & Giọng nói:**
  - Cấp mạng **BLE NimBLE** (Protocomm Security 1, PoP `abcd1234`), tự giải phóng RAM BTDM sau khi cấp mạng.
  - **Local Control** qua mDNS (`beatbox.local`) và HTTPS Security 1 cổng `8080`.
  - **ESP RainMaker Cloud (MQTT + TLS)** đồng bộ hai chiều với ứng dụng Android tùy biến (`app_android/`) và **Google Home / Google Assistant** (hỗ trợ **20 Scenes** với cơ chế ghi hàng loạt có thứ tự ưu tiên).
- **Quản lý năng lượng, OTA & Giám sát từ xa:**
  - **DFS (10–160 MHz)** + **Tickless Idle** + **Auto Light Sleep** (đạt ~68% thời gian ngủ nông khi ở trạng thái chờ).
  - **Dual-OTA** (`ota_0` / `ota_1`) hỗ trợ tự động hoàn tác **App Rollback 90 giây**.
  - **ESP Insights**: nhật ký TLV, 12 Variables, Metrics (Heap, RSSI, Light Sleep) và Core Dump 64 KB.

---

## Cấu trúc thư mục

```text
.
├── firmware/                      # Mã nguồn Firmware ESP32-C3 (ESP-IDF v6.0.3)
│   ├── main/
│   │   ├── app_main.c             # Offline-First, RainMaker Bulk Write, 20 Scenes, Insights
│   │   ├── app_pm.c               # DFS 10–160 MHz, Auto Light Sleep & PM Profiling
│   │   ├── audio_player.c         # FATFS MicroSD SPI2, WAV PCM, I2S DMA & RMS-EMA Beat DSP
│   │   ├── btn_input.c            # 4 nút nhấn trực tiếp + Combo 5s Factory Reset (nvs+fctry)
│   │   ├── led_controller.c       # Điều khiển 8 LED WS2812 (Beat Sync / Rainbow / Chill)
│   │   ├── player_state.c         # State Machine trung tâm bảo vệ Mutex & lưu NVS
│   │   └── include/               # board_beatbox_c3.h và các tệp header
│   ├── components/                # light_driver, button, app_storage
│   ├── partitions.csv             # Bảng phân vùng 4 MB (ota_0, ota_1, coredump, fctry)
│   ├── sdkconfig.defaults         # Cấu hình chuẩn NimBLE, RMT, PM, RainMaker Scenes, Insights
│   ├── flash.bat / flash.ps1      # Script hỗ trợ nạp nhanh qua cổng COM
│   └── CMakeLists.txt
└── app_android/                   # Ứng dụng Android (ESP RainMaker SDK tùy biến cho BeatBox)
    ├── app/src/                   # Mã nguồn Java/Android & tài nguyên giao diện
    ├── local.properties.example   # Mẫu cấu hình Android SDK & thông số BeatBox BLE/Scenes
    └── build.gradle
```

---

## Sơ đồ chân phần cứng (ESP32-C3-DevKitM-1)

| Khối phần cứng | Giao tiếp | Chân GPIO | Ghi chú |
|---|---|---|---|
| **MicroSD Card** | SPI2 (10 MHz) | `GPIO4` (SCK), `GPIO5` (MISO), `GPIO6` (MOSI), `GPIO7` (CS) | Hỗ trợ FAT32 tên tệp dài (LFN) |
| **MAX98357A (I2S Amp)** | I2S Master | `GPIO0` (BCLK), `GPIO1` (LRC), `GPIO3` (DIN) | Kéo loa 4 Ω – 3 W |
| **8 LED WS2812** | RMT (800 kHz) | `GPIO8` (DIN) | RMT đặt trong IRAM |
| **4 Nút nhấn vật lý** | GPIO Input (Pull-up) | `GPIO10` (Play/LED), `GPIO18` (Next/Vol+), `GPIO19` (Prev/Vol-), `GPIO2` (LED Mode/Dim) | Giữ `GPIO18 + GPIO19` ≥ 5 s để xóa gốc (`nvs + fctry`) |
| **BOOT / UART0** | GPIO / UART0 | `GPIO9` (BOOT), `GPIO21` (TX), `GPIO20` (RX) | Nạp & debug console |

---

## Hướng dẫn biên dịch nhanh

### 1. Firmware ESP32-C3 (ESP-IDF v6.0.3)
```powershell
$env:IDF_TOOLS_PATH = "D:\ESP-IDF\env\Espressif"
. "C:\esp\esp-idf-v6.0.3\export.ps1"
cd firmware
idf.py build
idf.py -p COMx flash monitor
```

### 2. Ứng dụng Android (`app_android/`)
1. Sao chép `app_android/local.properties.example` thành `app_android/local.properties` và cập nhật đường dẫn `sdk.dir` trên máy của bạn.
2. Mở thư mục `app_android/` bằng **Android Studio**, đồng bộ Gradle và chạy **Build / Run**.
