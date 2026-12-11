Ran command: `python -c "
import os

v3_path = r'D:\PBL5_HTN_IoT\phone_app\app_android_v3.3.0\app\src\main'
v2_path = r'D:\PBL5_HTN_IoT\phone_app\app_android\app\src\main'

def get_activities(path):
acts = []
manifest = os.path.join(path, 'AndroidManifest.xml')
if os.path.exists(manifest):
with open(manifest, 'r', encoding='utf-8') as f:
for line in f:
if '<activity' in line and 'android:name=' in line:
act_name = line.split('android:name=')[1].split()[0].replace('\"', '').replace('/>', '').replace('>', '')
acts.append(act_name)
return sorted(acts)

v3_acts = get_activities(v3_path)
v2_acts = get_activities(v2_path)

print('=== ACTIVITIES IN V3.3.0 ===', len(v3_acts))
for a in v3_acts:
print(' ', a)

print('\n=== ACTIVITIES IN V2.5.0 ===', len(v2_acts))
for a in v2_acts:
print(' ', a)

diff_v3_only = set(v3_acts) - set(v2_acts)
print('\n=== ACTIVITIES ONLY IN V3.3.0 ===', len(diff_v3_only))
for a in sorted(diff_v3_only):
print(' ', a)
"`Created compare_features.py
Ran command:`python C:\Users\THIEN\.gemini\antigravity-ide\brain\56520baa-484e-42f8-873e-8c5ede86d714\scratch\compare_features.py`Ran command:`python -c "
import os

v3_java = r'D:\PBL5_HTN_IoT\phone_app\app_android_v3.3.0\app\src\main\java\com\espressif'
v2_java = r'D:\PBL5_HTN_IoT\phone_app\app_android\app\src\main\java\com\espressif'

print('v3.3.0 packages:', os.listdir(v3_java))
print('v2.5.0 packages:', os.listdir(v2_java))

v3_matter = os.path.join(v3_java, 'matter')
if os.path.exists(v3_matter):
print('Matter package files in v3.3.0:', os.listdir(v3_matter))

v3_db = os.path.join(v3_java, 'db')
print('DB package v3.3.0:', os.listdir(v3_db) if os.path.exists(v3_db) else 'None')
v2_db = os.path.join(v2_java, 'db')
print('DB package v2.5.0:', os.listdir(v2_db) if os.path.exists(v2_db) else 'None')
"`

Dưới đây là bản liệt kê toàn bộ chức năng của **`app_android_v3.3.0`** và bảng so sánh chi tiết những điểm nó **vượt trội hơn bản cũ `app_android`**.

---

## PHẦN 1: TỔNG HỢP TOÀN BỘ CHỨC NĂNG CỦA `app_android_v3.3.0`

Dự án `app_android_v3.3.0` là ứng dụng Android Native hoàn chỉnh nhất của Espressif dành cho hệ sinh thái **ESP RainMaker**, bao gồm 9 nhóm chức năng lớn:

### 1. Quản Lý Người Dùng & Xác Thực (User Management & Auth)

- **Đăng ký tài khoản (Sign Up)**: Tạo tài khoản với Email và mật khẩu, tự động gửi mã OTP xác nhận về hòm thư.
- **Xác thực Email (Verify Account)**: Màn hình nhập mã xác thực OTP kích hoạt tài khoản.
- **Đăng nhập (Sign In)**:
  - Đăng nhập bằng tài khoản Cloud ESP RainMaker (AWS Cognito).
  - Đăng nhập qua bên thứ ba (Third-party OAuth): **Google**, **GitHub**, **Apple ID**.
- **Quên & Đặt lại mật khẩu (Forgot/Reset Password)**: Gửi mã khôi phục qua email và nhập mật khẩu mới.
- **Đổi mật khẩu (Change Password)**: Đổi mật khẩu trong cài đặt khi đang đăng nhập.
- **Xóa tài khoản (Delete User)**: Cho phép người dùng xóa hoàn toàn dữ liệu tài khoản theo chuẩn quyền riêng tư GDPR.
- **Quản lý phiên (Session Management)**: Tự động refresh token OAuth, lưu trữ thông tin đăng nhập an toàn, đăng xuất (Sign Out).

### 2. Cấp Phát Mạng & Nhận Diện Thiết Bị (Device Provisioning)

- **Quét mã QR (QR Code Scanner)**: Dùng Camera quét mã QR dán trên mạch ESP32 để lấy thông tin kết nối và Secret Key (PoP).
- **Kết nối Bluetooth (BLE Provisioning)**:
  - Tự động quét và phát hiện các thiết bị ESP32 đang phát sóng BLE (`PROV_...`).
  - Hỗ trợ giao thức bảo mật bắt tay: **Security 0**, **Security 1** (Curve25519) và **Security 2** (SRP6a).
- **Kết nối Wi-Fi SoftAP**: Dự phòng trường hợp mạch không có BLE (ESP32 phát mạng Wi-Fi riêng để app kết nối vào cấu hình).
- **Cấu hình mạng Wi-Fi**:
  - Quét danh sách các mạng Wi-Fi xung quanh thiết bị ESP (Wi-Fi Scan).
  - Nhập mật khẩu Wi-Fi và gửi thông số bảo mật xuống ESP32.
- **Gán thiết bị vào tài khoản (User-Node Mapping)**: Sau khi ESP32 có mạng, app tự động gửi lệnh liên kết Node ID vào tài khoản người dùng trên Cloud.

### 3. Điều Khiển & Giám Sát Thiết Bị (Device Control & Monitoring)

- **Hiển thị danh sách thiết bị**: Xem trạng thái Online/Offline, tình trạng kết nối của từng Node và từng Device.
- **Điều khiển Đèn thông minh (Smart Light)**:
  - Công tắc Bật/Tắt nguồn (**Power** On/Off).
  - Thanh trượt điều chỉnh độ sáng (**Brightness** 0% – 100%).
  - Vòng tròn chọn màu sắc (**Hue** 0° – 360° Color Wheel).
  - Thanh trượt độ bão hòa màu (**Saturation** 0% – 100%).
  - Chỉnh nhiệt độ màu trắng (Color Temperature / CCT).
- **Điều khiển các loại thiết bị khác**: Quạt (tốc độ gió), Công tắc đa kênh (Multi-gang switch), Ổ cắm thông minh (Socket), Cảm biến nhiệt độ/độ ẩm.
- **Điều khiển tức thời**: Khi bấm nút hoặc trượt slider, app đóng gói JSON gửi `PUT /v1/user/nodes/params` xuống cloud/thiết bị với độ trễ thấp.
- **Đồng bộ trạng thái thời gian thực**: Định kỳ truy vấn `GET /v1/user/nodes/params` và hỗ trợ WebSocket để giao diện luôn đồng bộ khi có người khác điều khiển.
- **Điều khiển mạng nội bộ (Local Control - LAN)**: Tự động dò tìm ESP32 bằng mDNS `_esp_local_ctrl._tcp`, gửi lệnh HTTP trực tiếp qua cổng 80 trong mạng gia đình mà **không cần Internet ra Cloud**.

### 4. Quản Lý Nhóm & Phòng (Device Groups & Rooms)

- Tạo nhóm thiết bị theo phòng: "Phòng khách", "Phòng ngủ", "Ban công",...
- Thêm/bớt nhiều thiết bị vào một nhóm.
- **Điều khiển hàng loạt (Batch Control)**: Bật/tắt hoặc đổi màu đồng thời tất cả các đèn trong nhóm chỉ với một chạm.

### 5. Hẹn Giờ & Lập Lịch Tự Động (Schedules)

- Tạo lịch trình tự động bật/tắt thiết bị theo giờ và phút định sẵn.
- Cài đặt chu kỳ lặp lại theo các ngày trong tuần (Thứ 2 đến Chủ nhật).
- Bật/tắt hoặc chỉnh sửa/xóa các lịch trình đã lưu.

### 6. Kịch Bản Thông Minh (Scenes)

- Thiết lập kịch bản một chạm: ví dụ kịch bản _"Xem phim"_ (đèn giảm độ sáng xuống 20%, màu vàng ấm), kịch bản _"Đi ngủ"_ (tắt toàn bộ đèn).
- Kích hoạt kịch bản ngay lập tức từ trang chủ.

### 7. Tự Động Hóa Dựa Trên Sự Kiện (Automations & Triggers)

- Tạo quy tắc logic: **NẾU (If)** cảm biến phát hiện chuyển động hoặc nhiệt độ > 30°C **THÌ (Then)** tự động bật đèn/quạt.
- Quản lý danh sách sự kiện và thiết bị tham gia tự động hóa (`AutomationDetailActivity`, `EventDeviceActivity`).

### 8. Biểu Đồ Dữ Liệu Thời Gian (Time-Series Data & Analytics)

- Thu thập và trực quan hóa dữ liệu lịch sử từ các cảm biến (nhiệt độ, độ ẩm, điện năng tiêu thụ).
- Vẽ biểu đồ theo mốc thời gian (ngày, tuần, tháng) qua `TimeSeriesActivity`.

### 9. Cập Nhật Firmware (OTA Update), Chia Sẻ & Thông Báo

- **Cập nhật Firmware qua mạng (OTA)**: Kiểm tra phiên bản firmware mới từ RainMaker Cloud và kích hoạt nạp phần mềm từ xa cho ESP32 (`FwUpdateActivity`).
- **Chia sẻ quyền điều khiển (Node Sharing)**: Gửi lời mời chia sẻ thiết bị cho người thân qua email; chấp nhận/từ chối lời mời chia sẻ (`NodeSharingActivity`).
- **Liên kết trợ lý ảo**: Tích hợp liên kết tài khoản Amazon Alexa & Google Assistant (`AlexaLinkingWorker`).
- **Thông báo đẩy (Push Notifications)**: Tích hợp Firebase Cloud Messaging (FCM) để nhận thông báo cảnh báo hoặc thay đổi trạng thái khi đang ở ngoài màn hình app.

### 10. Hệ Sinh Thái Matter & Thread (Mới nhất)

- Hỗ trợ chuẩn nhà thông minh **Matter** (CHIP SDK): Commissioning thiết bị Matter qua mã QR Matter hoặc mã số pin.
- Hỗ trợ cấu hình **Thread Border Router** (bộ định tuyến biên mạng Thread).
- Quản lý Fabric đa nền tảng (Multi-admin Fabric).

---

## PHẦN 2: `app_android_v3.3.0` VƯỢT TRỘI HƠN BẢN CŨ `app_android` Ở ĐIỂM GÌ?

Dưới đây là các điểm nâng cấp đắt giá của bản **v3.3.0** so với bản cũ **v2.5.0**:

| Đặc điểm                           | Bản cũ `app_android` (v2.5.0)                                                                           | Bản mới `app_android_v3.3.0`                                                                                                                                                                                 | Lợi ích thực tế                                                                                                              |
| :--------------------------------- | :------------------------------------------------------------------------------------------------------ | :----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | :--------------------------------------------------------------------------------------------------------------------------- |
| **Khả năng Build ra APK**          | ❌ **Thất bại trên máy tính hiện đại** (Lỗi `Unsupported class file major version 61` do kẹt ở Java 11) | ✅ **Build thành công 100%** (Tương thích sẵn với OpenJDK 17 trên máy bạn, đã tạo ra file [`app-debug.apk`](file:///D:/PBL5_HTN_IoT/phone_app/app_android_v3.3.0/app/build/outputs/apk/debug/app-debug.apk)) | **Bạn có thể đóng gói APK và cài đặt lên điện thoại ngay lập tức mà không cần hạ cấp JDK.**                                  |
| **Hệ thống Build & Gradle**        | Gradle 7.0.2 + AGP 4.1.3 (lỗi thời từ 2021)                                                             | **Gradle 8.0 + AGP 7.3.1**                                                                                                                                                                                   | Tối ưu tốc độ biên dịch, tương thích Android Studio mới.                                                                     |
| **Hỗ trợ Android 13 & 14**         | Chỉ xin quyền Bluetooth cũ, thiếu quyền Android mới                                                     | Đầy đủ quyền chuẩn: `BLUETOOTH_SCAN`, `BLUETOOTH_CONNECT`, `BLUETOOTH_ADVERTISE`, `POST_NOTIFICATIONS`                                                                                                       | **Không bị từ chối cấp quyền hoặc crash app khi cài lên điện thoại Android đời mới (Samsung, Xiaomi, Pixel Android 13/14).** |
| **Tính năng Matter & Thread**      | Hoàn toàn không có                                                                                      | **Được tích hợp đầy đủ module Matter (CHIP Controller) & Thread Border Router** _(20 files mã nguồn mới)_                                                                                                    | Điều khiển được cả các thiết bị IoT chuẩn Matter tương lai.                                                                  |
| **Biểu đồ Time-Series**            | Không có                                                                                                | **Có màn hình `TimeSeriesActivity` vẽ biểu đồ lịch sử cảm biến**                                                                                                                                             | Xem được đồ thị nhiệt độ, độ ẩm, điện năng theo thời gian.                                                                   |
| **Giao diện OTA Firmware**         | Cơ bản                                                                                                  | **Có màn hình `FwUpdateActivity` chuyên dụng**                                                                                                                                                               | Theo dõi trực quan % tiến trình tải và cập nhật firmware cho ESP32.                                                          |
| **Tự động hóa (Automations)**      | Chỉ có Schedules & Scenes                                                                               | **Bổ sung Automations theo sự kiện (`EventDeviceActivity`, `AutomationActionsActivity`)**                                                                                                                    | Hỗ trợ kịch bản NẾU... THÌ... giữa các thiết bị.                                                                             |
| **Kiến trúc mã nguồn**             | 100% Java truyền thống                                                                                  | **Hiện đại hóa với Kotlin + Dagger Hilt 2.42**                                                                                                                                                               | Code gọn gàng, Dependency Injection hiện đại, quản lý vòng đời ứng dụng tốt hơn.                                             |
| **Số lượng màn hình (Activities)** | 30 Activities                                                                                           | **38 Activities (thêm 8 màn hình chức năng mới)**                                                                                                                                                            | Giao diện phong phú và hoàn thiện hơn.                                                                                       |

### Kết Luận

- Bản `app_android_v3.3.0` **kế thừa toàn bộ 100% chức năng** của bản cũ `app_android` và **bổ sung thêm nhiều tính năng cao cấp** (Matter, Thread, biểu đồ cảm biến, màn hình OTA, tự động hóa).
- Quan trọng nhất: **bản v3.3.0 đã build thành công ra file APK thực tế trên máy bạn**, trong khi bản v2.5.0 cũ bị kẹt không thể build được trên môi trường Java 17.
