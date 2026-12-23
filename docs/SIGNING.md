# Ký số bằng SignPath Foundation

Trạng thái: **chưa đăng ký, các bản phát hành chưa được ký.**
Điều kiện đầy đủ: https://signpath.org/terms.html

## Những điểm có thể khiến đơn bị từ chối

- SignPath yêu cầu dự án đã có bản phát hành và có độ tin cậy kiểm chứng được. Dự án mới,
  ít người dùng thường khó được nhận.
- `engine/` là mã UniKey đã sửa đổi, lấy từ fcitx-unikey. SignPath có quy định riêng cho
  mã upstream đã sửa (ưu tiên fork trên GitHub, upstream có bản ký). Hãy nêu rõ điều này
  trong đơn; `engine/README.md` liệt kê các thay đổi.

## Các bước

1. Chuyển repository sang công khai (GitHub > Settings > General > Change visibility).
2. Bật xác thực hai lớp cho tài khoản GitHub.
3. Phát hành bản đầu tiên (chưa ký): tạo tag, chờ workflow `build` tạo bản nháp, rồi bấm Publish.

   ```
   git tag v1.0.0
   git push origin v1.0.0
   ```

4. Nộp đơn tại https://signpath.org/apply
5. Khi được duyệt, trong SignPath tạo project `pikeyni`, signing policy `release-signing`,
   dán `.signpath/artifact-configuration.xml`, cài GitHub App của SignPath cho repository.
6. Trong GitHub > Settings > Secrets and variables > Actions:
   - variable `SIGNPATH_ORGANIZATION_ID`
   - secret `SIGNPATH_API_TOKEN`
7. Thêm vào mục "Code signing policy" của README dòng:
   *Free code signing provided by SignPath.io, certificate by SignPath Foundation*
8. Gắn tag phiên bản mới, duyệt yêu cầu ký trong SignPath, rồi publish bản nháp.

Khi đổi phiên bản, sửa đồng thời `res/app.rc`, `src/app.h` và `product-version` trong
artifact configuration.
