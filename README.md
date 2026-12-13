# DMX 2040 Pro cho ESP32-S3

Mã nguồn Arduino đã được bổ sung cấu hình ESP32-S3 và chân GPIO an toàn cho bo S3.

## Nạp file BIN qua USB

Sau khi build thành công, tải [firmware đầy đủ cho ESP32-S3](https://github.com/nangnong6677/dmx-2040pro-esp32s3/raw/refs/heads/main/firmware/esp32s3-fullflash.bin). Cài esptool (`python -m pip install esptool`), kết nối bo qua USB rồi chạy:

```bash
esptool --chip esp32s3 --port COMx --baud 921600 write-flash 0x0 esp32s3-fullflash.bin
```

Thay `COMx` bằng cổng thiết bị của bạn (Linux thường là `/dev/ttyACM0`). File BIN này gồm bootloader, bảng phân vùng và ứng dụng; thiết lập mặc định dành cho bo 8MB Flash.

## Nạp bằng PlatformIO

1. Cắm ESP32-S3 bằng USB.
2. Chạy `pio run -t upload`.
3. Mở Serial Monitor hoặc kết nối Wi-Fi `DMX-2040-PRO`, mật khẩu `12345678`, rồi truy cập `http://192.168.4.1`.

Bo mặc định trong `platformio.ini` là `esp32-s3-devkitc-1` với 8MB Flash. Nếu bo có 16MB Flash, sửa `board_upload.flash_size = 16MB` và thêm chế độ PSRAM phù hợp bo.

## Nạp bằng Arduino IDE

1. Cài ESP32 Arduino core 3.x.
2. Chọn board **ESP32S3 Dev Module**.
3. Chọn USB Mode: **Hardware CDC and JTAG**, USB CDC On Boot: **Enabled**.
4. Cài thư viện `ESP32Async/AsyncTCP` và `ESP32Async/ESPAsyncWebServer`.
5. Mở thư mục `dmx_2040_pro/dmx_2040_pro.ino`, chọn cổng COM và nhấn Upload.

Mặc định DMX: TX GPIO17, RX GPIO16, DE/RE GPIO4. Mic INMP441: SCK GPIO18, WS GPIO19, SD GPIO23.
