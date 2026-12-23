# Pikeyni

Bộ gõ tiếng Việt cho Windows 10/11, dùng engine của [UniKey](https://www.unikey.org)
và **nhớ kiểu gõ Việt/Anh của từng ứng dụng**.

## Tính năng

- Kiểu gõ: Telex, Telex giản lược 1 và 2, VNI, VIQR, Microsoft, tự định nghĩa.
- Bảng mã: Unicode dựng sẵn và tổ hợp, TCVN3, VNI Windows, VIQR, CP 1258, UTF-8 literal,
  NCR, C string, VPS, VISCII, BK HCM 1/2, Vietware X/F, VNI Mac, ISC.
- Bỏ dấu tự do, kiểu đặt dấu cũ/mới, kiểm tra chính tả, khôi phục phím với từ sai.
- Gõ tắt (dùng được cả ở chế độ tiếng Anh), nhập và xuất bảng gõ tắt kiểu UniKey.
- Nhớ kiểu gõ theo ứng dụng, chỉnh được trong trang **Ứng dụng**.
- Chuyển mã clipboard và tệp (TXT, RTF, HTML), giữ định dạng và tự đổi font cũ
  (`.VnTime`, `VNI-Times`…) sang font tương ứng; đổi hoa/thường, bỏ dấu.
- Khởi động cùng Windows, chạy quyền quản trị, sửa lỗi tự hoàn thành trên trình duyệt
  và Excel, gửi ký tự qua clipboard cho ứng dụng cũ.
- Giao diện sáng/tối theo Windows. Một tệp `.exe`, không cần cài đặt.

Lưu ý khi chuyển mã: tệp `.docx`/`.xlsx` không chuyển trực tiếp được (hãy copy nội dung rồi
chuyển clipboard, hoặc lưu thành RTF). Sau khi chuyển, clipboard chỉ còn văn bản, RTF và HTML.

## Phím tắt

| Phím | Tác dụng |
| --- | --- |
| `Ctrl`+`Shift` (hoặc `Alt`+`Z`) | Chuyển Việt/Anh |
| `Ctrl` | Ngắt từ đang gõ |
| `Ctrl`+`Shift`+`F5` | Mở cài đặt |
| `Ctrl`+`Shift`+`F6` | Chuyển mã clipboard |
| `Ctrl`+`Shift`+`F1`…`F4` | Bảng mã Unicode, TCVN3, VNI, VIQR |

Trên khay hệ thống: bấm trái để chuyển Việt/Anh, bấm đúp để mở cài đặt, bấm phải để mở menu.

> Hãy thoát UniKey, EVKey hoặc OpenKey trước khi dùng Pikeyni. Hai bộ gõ chạy cùng lúc
> sẽ cùng xử lý một phím và làm sai chữ.

## Build

Cần [w64devkit](https://github.com/skeeto/w64devkit) (GCC, MinGW-w64), đã thử với 2.12.1.

```powershell
.\build.ps1 -Toolchain C:\path\to\w64devkit          # build\Pikeyni.exe
.\build.ps1 -Toolchain C:\path\to\w64devkit -Test    # test engine và phần lõi
```

`tests/e2e.cpp` gõ thử trên cửa sổ thật (xem đầu tệp để biết cách chạy).

Cấu hình lưu trong `%APPDATA%\Pikeyni`. Nếu cạnh `Pikeyni.exe` có tệp `portable.txt` (bản
portable), cấu hình và bảng gõ tắt nằm ngay trong thư mục đó.

## Bản portable

```powershell
.\package.ps1 -Toolchain C:\path\to\w64devkit    # dist\Pikeyni-<phiên bản>-portable-x64.zip
```

Giải nén ra một thư mục bất kỳ rồi chạy `Pikeyni.exe`. Biểu tượng V/E xuất hiện ở khay hệ thống;
nếu Windows giấu nó trong phần mở rộng (mũi tên `^`), hãy kéo ra thanh tác vụ để ghim.

## Cấu trúc

| Thư mục | Nội dung |
| --- | --- |
| `engine/` | Engine gõ và chuyển mã của UniKey (có ghi các thay đổi) |
| `src/core/` | Bọc engine, cấu hình, nhớ theo ứng dụng, gõ tắt, chuyển mã |
| `src/win/` | Bắt phím, theo dõi ứng dụng, khay hệ thống, khởi động |
| `src/ui/` | Cửa sổ cài đặt (Direct2D/DirectWrite) |

## Gỡ cài đặt

Tắt "Khởi động cùng Windows" trong trang **Hệ thống**, thoát Pikeyni từ khay, rồi xóa thư mục
chương trình (và `%APPDATA%\Pikeyni` nếu không dùng bản portable).

## Code signing policy

Các bản phát hành hiện **chưa được ký số**. Dự án đang chuẩn bị đăng ký SignPath Foundation
(xem [docs/SIGNING.md](docs/SIGNING.md)).

- Tác giả, người duyệt mã và người phê duyệt bản phát hành:
  [hoaiphu99](https://github.com/hoaiphu99)
- Quyền riêng tư: This program will not transfer any information to other networked systems
  unless specifically requested by the user or the person installing or operating it.

## Giấy phép

GNU GPL, phiên bản 2 hoặc mới hơn (xem `LICENSE`). Engine: Copyright (C) 1998-2005
Phạm Kim Long và các cộng tác viên UniKey. Pikeyni là dự án độc lập, không thuộc dự án UniKey.
