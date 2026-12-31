# Changelog

Định dạng theo [Keep a Changelog](https://keepachangelog.com/), phiên bản theo [SemVer](https://semver.org/).
Build ID (màn _Thông tin_) = 10 ký tự hex đầu (chữ thường) SHA256 của file ELF.

<!-- Quy ước ghi chú phát hành: một hai câu ngắn, tiếng Việt có dấu, không dùng ký tự đặc biệt như ngoặc kép, gạch chéo, hai chấm, chấm phẩy, gạch nối. -->

## [5.8.7] - 2026-12-31

- Thêm tính năng Video yêu thích phát trọn video YouTube yêu thích theo từng đoạn ngắn, tải trước đoạn kế để âm thanh liền mạch, có tạm dừng và tua theo đoạn.

## [5.8.6] - 2026-12-28

- Điền từ có nút loa to 40 px giống các module khác và chuyển xuống dưới câu hỏi, luôn hiện cả trước và sau khi trả lời.

## [5.8.5] - 2026-12-28

- Màn Thông tin phiên bản hiện dòng nhắc không thoát màn hình hoặc tắt máy trong khi đang tải phiên bản mới.
- Sắp xếp câu và Chính tả có thêm nút loa ở bước hiện đáp án để nghe lại.
- Điền từ luôn hiện nút loa ở giữa hàng trên cùng và sau khi trả lời sẽ đọc cả câu đầy đủ thay vì chỉ từ đúng.

## [5.8.4] - 2026-12-28

- Nâng cấp giọng đọc tiếng Anh ngoại tuyến sang sanoTTS kết hợp espeak để phát âm tự nhiên và mượt hơn cho cả từ đơn và câu dài, tự động dự phòng về Pico khi cần.
- Tiếng Pháp vẫn dùng giọng đọc Pico như trước.

## [5.8.3] - 2026-12-28

- Sắp xếp lại hàng 2 màn hình chính theo thứ tự Sắp xếp câu, Nghe, Điền từ.
- Lật từ hiển thị phiên âm ở mặt trước thay vì từ loại, sau khi chạm hiển thị đầy đủ đáp án, phiên âm và từ loại.
- Sắp xếp câu bổ sung nút loa để đọc toàn bộ câu.

## [5.8.2] - 2026-12-27

- Thêm chế độ Bộ từ Lặp lại ngắt quãng ưu tiên từ chưa học và từ lâu chưa học trên toàn bộ bộ sưu tập, lưu thứ tự lần học bền vững trên máy.
- Màn hình thiết lập Bộ từ chia thành hai bước, bước một chọn một trong bốn chế độ xếp dọc, bước hai chỉ chọn bộ từ khi chọn Kết hợp, với mũi tên tiếp và quay lại mảnh hơn.
- Hàm fd.deck_mode trả đúng chế độ Lặp lại ngắt quãng cho các gói tính năng tải về.

## [5.8.1] - 2026-12-27

- Sửa lỗi Video ngữ cảnh và FDict AI bị quay về màn thiết lập mặc định của trò chơi sau khi script gặp lỗi hoặc khi quay lại từ màn báo lỗi.

## [5.8.0] - 2026-12-27

- Cải thiện cách đo và làm mượt phần trăm pin để pin không tăng hoặc giảm quá nhanh khi sạc hoặc khi tải thay đổi.

## [5.7.10] - 2026-12-26

- Thêm fd.video_progress cho biết phần trăm đã tải clip của Video ngữ cảnh.
- Video ngữ cảnh 1.0.12 chạm vào video để phát hoặc tạm dừng và hiện phần trăm khi đang tải.

## [5.7.9] - 2026-12-26

- Máy chủ quyết định thứ tự hiển thị các tính năng tải về trên màn hình chính.
- Tính năng bị máy chủ ẩn sẽ không còn hiện trên màn hình chính sau khi đồng bộ.
- Khi mất mạng, máy giữ thứ tự và danh sách tính năng của lần đồng bộ gần nhất.

## [5.7.8] - 2026-12-25

- Thêm tính năng Video ngữ cảnh để xem các clip ngắn có câu thoại chứa từ đang học.
- Máy phát hình và tiếng của clip ngay trên màn hình tính năng.

## [5.7.7] - 2026-12-23

- Khi máy bị gỡ ghép hoặc đăng nhập tài khoản mới, máy xoá kết quả học chưa gửi và dữ liệu học của tài khoản cũ để người dùng mới học lại từ đầu.

## [5.7.6] - 2026-12-22

- Màn hình tính năng tải về tự tắt sau thời gian chờ như các màn hình khác, trừ khi tính năng yêu cầu giữ sáng.
- FDict AI tự đóng phiên sau khoảng 90 giây không hoạt động hoặc khi màn hình tắt để tiết kiệm pin.

## [5.7.5] - 2026-12-20

- Gói tính năng vẽ được mã QR và đọc được địa chỉ trang web.
- FDict AI báo khi tài khoản chưa có khóa Gemini.
- FDict AI nói chuyện trực tiếp với Gemini bằng khóa của tài khoản.
- FDict AI gọi được các công cụ tra cứu dữ liệu học của tài khoản.
- FDict AI báo rõ khi tài khoản đạt giới hạn sử dụng và thời gian cần chờ nếu có.
- Sửa lỗi kết nối bảo mật tới máy chủ dùng chứng chỉ ký chéo.

## [5.7.4] - 2026-12-15

- Tên phiên bản đổi thành FDict.
- Mọi tính năng tải về đều ghi lại phiên học và gửi lên trong cùng lần đồng bộ.
- FDict AI có nút gỡ bỏ giống Bấm giờ.
- Tên các tính năng tải về hiện theo ngôn ngữ máy từ gói tính năng.
- Vuốt để quay lại và phân biệt chạm với vuốt dùng chung cho mọi màn hình và mọi tính năng tải về.

## [5.7.3] - 2026-12-08

- Tên máy hiển thị là FDict trên màn chào, bảng nhanh và màn Thông tin.
- Máy sẵn sàng nhận các bản cập nhật mang tên mới FDict.

## [5.7.2] - 2026-12-07

- FDict AI chạy bằng gói tính năng và cập nhật không cần firmware mới.

## [5.7.1] - 2026-12-07

- Đổi tên tính năng trợ lý thành FDict AI.

## [5.7.0] - 2026-12-07

- Thêm Trợ lý AI có khuôn mặt biểu cảm. Chạm hoặc bấm nút để nói, máy trả lời bằng giọng nói.
- Chạm vào mặt trợ lý để xem phản ứng. Vuốt sang trái để mở phần thiết lập.
- Chọn tên, ngôn ngữ, chế độ trò chuyện và vai trò của trợ lý ngay trên máy.
- Trợ lý giữ kết nối ổn định hơn khi Wi-Fi yếu và tự nối lại êm khi rớt mạng ngắn.
- Trợ lý tự nghỉ khi lâu không dùng để tiết kiệm pin.

## [5.6.1] - 2026-12-01

- Bấm giờ hiện đủ ba chữ số phút trên màn ngang và màn dọc. Đồng hồ cổ điển là biểu đồ tròn tự lấp đầy.

## [5.6.0] - 2026-12-01

- Tên tính năng và chữ trên Bấm giờ, Nhại lại, Đúng hay Sai theo ngôn ngữ của máy.

## [5.5.11] - 2026-12-01

- Màn chuẩn bị Bấm giờ có 4 mốc thời gian và thanh kéo. Icon thùng rác có viền.

## [5.5.10] - 2026-12-01

- Mọi tính năng bỏ dòng Cài đặt. Icon thùng rác nằm bên phải tiêu đề. Nút Bắt đầu nằm dưới đáy màn.

## [5.5.9] - 2026-12-01

- Màn chuẩn bị Bấm giờ bỏ dòng Cài đặt. Nút Xóa thành icon thùng rác cạnh tiêu đề. Kiểu hiển thị là Hiện đại và Cổ điển.

## [5.5.8] - 2026-12-01

- Thanh phút của Bấm giờ kéo để chỉnh như âm lượng.

## [5.5.7] - 2026-12-01

- Bấm giờ có màn cài đặt màu và kiểu hiển thị. Hết giờ thì có âm báo. Màn cài đặt có nút Xóa.
- Nhại lại có nút Xóa trên danh sách đoạn.
- Màn cài đặt tính năng bỏ phần giới thiệu và số phiên bản.

## [5.5.6] - 2026-12-01

- Từ điển đứng ngay sau Lật từ. Thứ tự tính năng là Bấm giờ, Nhại lại, Hứng từ, Bắn bóng.

## [5.5.5] - 2026-12-01

- Thêm tính năng Bấm giờ. Đang đếm thì màn hình không tắt.

## [5.5.4] - 2026-11-30

- Bắn bóng bay, Hứng từ và Đúng hay Sai bỏ hướng dẫn nút, và ghi một phiên học như Nhại lại.

## [5.5.3] - 2026-11-30

- Màn Đồng bộ hiện đúng số tính năng khi máy chủ gửi danh sách.

## [5.5.2] - 2026-11-30

- Màn Đồng bộ hiện số tính năng đã lưu sau khi đồng bộ thành công.

## [5.5.1] - 2026-11-30

- Nhại lại, Hứng từ, Đúng hay Sai và Bắn bóng bay hiện ngay sau ô Lật thẻ.
- Danh sách cũ thiếu các tính năng đó thì máy đồng bộ lại rồi mới vẽ ô.

## [5.5.0] - 2026-11-30

- Sau khi đồng bộ, mỗi tính năng là một ô trên trang chủ.
- Bấm ô chưa có gói thì máy tải về rồi mới mở.
- Hứng từ, Đúng hay Sai và Bắn bóng bay mở theo tên từng tính năng.

## [5.4.9] - 2026-11-25

- Gộp danh sách Nhại lại và Trò chơi vào bước đồng bộ định kỳ và lưu trên máy.
- Mở Nhại lại và Trò chơi ngay lập tức bằng danh sách đã lưu mà không chờ kiểm tra phiên bản.
- Khi có bản mới hơn sẽ tải một lần rồi mở và nếu tải lỗi sẽ mở bản cũ sẵn có.
- Đánh dấu gói gặp lỗi kịch bản để tự tải lại khi máy chủ có phiên bản khác.

## [5.4.8] - 2026-11-25

- Hiện vòng xoay khi kiểm tra và tải Nhại lại hoặc Trò chơi, không còn mở giao diện cũ khi script lỗi.
- Sửa kiểm tra phiên bản module hết thời gian ngắn, tránh lặp tải và hỗ trợ khi mất mạng.
- Chuyển nhiều bộ đệm sang PSRAM, tạo kênh thu âm khi ghi âm và sửa phần trăm RAM ở Thông tin.

## [5.4.7] - 2026-11-25

- Câu đang đọc trong Nhại lại được in đậm và chữ cuộn đều theo nhịp đọc.
- Chữ IPA và nghĩa to hơn một cỡ.

## [5.4.6] - 2026-11-25

- Sửa Nhại lại bị ngắt nghỉ giữa câu khi máy đọc.
- Chữ cuộn theo từng câu kể cả khi hiện IPA và nghĩa.

## [5.4.5] - 2026-11-25

- Nhại lại thêm tốc độ 0.5x và 1.5x.
- Nút nghe lại dùng icon 24 px và chạm ở mép phải vẫn nhận.

## [5.4.4] - 2026-11-25

- Nhại lại thêm chỉnh tốc độ đọc không đổi cao độ và lưu lại lựa chọn.
- Sửa nút nghe lại nổi rõ trên chữ cuộn và tên tiếng Anh thành Shadowing.

## [5.4.3] - 2026-11-25

- Tự kiểm tra bản mới cho Nhại lại khi về Trang chủ, sau Đồng bộ và khi mở Nhại lại.
- Hiện Cần cập nhật và tải bản mới trước khi mở giống Trò chơi.

## [5.4.2] - 2026-11-25

- Nhại lại thêm nút bật tắt âm thanh và mặc định tắt.
- Đổi màu tiêu đề Nhại lại giống các mục học khác.
- Màn hình Đồng bộ hiện thêm số lượng đoạn văn Nhại lại.
- Thêm hướng dẫn tạo nội dung trên điện thoại khi chưa có đoạn văn.

## [5.4.1] - 2026-11-25

- Sửa lỗi máy khởi động lại khi mở Nhại lại.

## [5.4.0] - 2026-11-25

- Nhại lại cập nhật được từ máy chủ, không cần nâng cấp máy.
- Giao diện Nhại lại giữ nguyên như bản trước.
- Máy chưa tải bản mới vẫn học Nhại lại bình thường.

## [5.3.5] - 2026-11-25

- Nhại lại bỏ nút Trở lại, vuốt cạnh để quay về.
- Khi thoát Nhại lại máy cắt tiếng ngay.
- Chạm để dừng chữ cuộn, tự cuộn lại sau 3 giây.
- Chữ nghĩa và IPA nhỏ gọn hơn.

## [5.3.4] - 2026-11-25

- Nhại lại là tính năng tải về. Mã nguồn nằm trên máy chủ.
- Ô trên trang chủ mờ khi chưa tải. Chạm vào ô để tải.
- Sau khi tải, học đoạn văn không cần mạng.

## [5.3.3] - 2026-11-25

- Nhại lại dùng đoạn văn đã lưu. Máy học không cần mạng.
- Đoạn văn đồng bộ cùng bộ từ. Người học chọn đoạn có sẵn.
- Ô Nhại lại dùng icon micro, khác ô Nghe.
- Hàng thứ ba trên trang chủ là Lật từ, Nhại lại rồi Từ điển.

## [5.3.2] - 2026-11-24

- Thêm module Nhại. Máy lấy đoạn văn ngắn từ các từ đã thuộc khi có mạng.
- Người học nghe mẫu và nhại theo chữ cuộn lên. Có thể bật nghĩa và IPA.
- Phiên Nhại chỉ lưu lịch sử học, không tính điểm và không đổi từ đã thuộc.

## [5.3.1] - 2026-11-24

- Rút câu chào tiếng Pháp trên màn mở máy cho vừa một dòng.
- Ngủ sâu thức dậy khi chạm màn hình hai lần. Nút bấm vẫn bật máy như trước.

## [5.3.0] - 2026-11-24

- Thêm tiếng Pháp vào ngôn ngữ hiển thị của máy, cạnh tiếng Việt và tiếng Anh.
- Màn cài đặt ngôn ngữ có ba lựa chọn và máy nhớ lựa chọn đó.
- Toàn bộ nhãn giao diện có bản tiếng Pháp.
- Ngôn ngữ học của tài khoản không đổi.

## [5.2.0] - 2026-11-24

- Hỗ trợ học tiếng Pháp trên cùng một bản firmware, giọng đọc offline theo gói voice của từng máy.
- Máy nhận ngôn ngữ học từ tài khoản khi đồng bộ, nhãn chiều học đổi Anh hoặc Pháp cho phù hợp.
- Bộ lọc phát âm Pico chấp nhận chữ Pháp có dấu, tên file cache dùng mã băm an toàn UTF 8.
- Đóng gói voice.bin có mã ngôn ngữ trong header, chọn lingware Anh hoặc Pháp theo SKU lúc tạo full.bin.

## [5.1.0] - 2026-11-21

- Trò chơi có đồ họa đẹp hơn với nền chuyển màu, hình tròn, hiệu ứng nổ và hạt bay, chuẩn bị cho trò Bắn bóng bay.

## [5.0.1] - 2026-11-21

- Thêm nút Xóa trò chơi trên màn riêng từng trò chơi, xóa trò chơi đó cùng kỷ lục và cài đặt.

## [5.0.0] - 2026-11-21

- Nút Đặt lại trò chơi xóa sạch mọi trò chơi đã tải cùng kỷ lục và cài đặt rồi quay về màn hình chính.

## [4.9.9] - 2026-11-21

- Chạm trò chơi đã tải là chơi ngay kể cả khi không có mạng, báo lỗi tải ngắn gọn, hộp xác nhận đặt lại gọn hơn, bàn phím Từ điển bỏ phím Xong và phím cách rộng hơn.

## [4.9.8] - 2026-11-21

- Màn riêng trò chơi hiện kỷ lục cao nhất trong thẻ nhỏ có cúp ngay trên phần cài đặt.

## [4.9.7] - 2026-11-21

- Giữ mọi trò chơi đã tải và chơi được khi không có mạng, danh sách trò chơi hiện ngay, thêm nút Đặt lại, nút Bắt đầu nằm cuối trang hướng dẫn.

## [4.9.6] - 2026-11-21

- Trò chơi hiện phiên âm IPA cạnh từ tiếng Anh, mọi trò chơi đều tải về từ máy chủ, máy không còn trò chơi cài sẵn.

## [4.9.5] - 2026-11-21

- Mọi trò chơi chạy bằng Berry, kể cả Hứng từ có sẵn trong máy, chơi được khi không có mạng.

## [4.9.4] - 2026-11-21

- Cài đặt và kỷ lục nằm ngay trên màn hướng dẫn, mọi trò chơi dùng bộ từ của máy.

## [4.9.3] - 2026-11-21

- Mỗi trò chơi hiện phiên bản, trò có bản mới phải tải lại mới chơi được.

## [4.9.2] - 2026-11-21

- Màn Trò chơi dạng ô như trang chủ, trò chưa tải hiện mờ, mỗi trò có cài đặt và kỷ lục riêng.

## [4.9.1] - 2026-11-21

- Trò chơi online hiện mọi trò chơi, chạm vào là tải về và chơi ngay.

## [4.9.0] - 2026-11-21

- Chơi được trò chơi tải về viết bằng Berry, mục Trò chơi cần đăng nhập giống các mục học.

## [4.8.0] - 2026-11-21

- Thêm mục Trò chơi với trò Hứng từ dùng từ vựng đã lưu trên máy, từ rơi nhanh dần, chọn cổng bằng nút theo mọi hướng xoay.

## [4.7.1] - 2026-11-21

- Tăng âm lượng chung của cả máy thêm khoảng 2 dB.

## [4.7.0] - 2026-11-21

- Tăng âm lượng chung của cả máy thêm khoảng 3 dB, mọi âm thanh vẫn to đều nhau và không bị vỡ tiếng.

## [4.6.10] - 2026-11-21

- Chuẩn hoá âm lượng chung cho cả máy theo mức giọng đọc. Giọng đọc, âm từ, chuông, âm đúng sai, bíp âm lượng, thử loa và nghe lại ghi âm phát to đều nhau.

## [4.6.9] - 2026-11-20

- Xoay 90 độ và 270 độ thì nút trên cùng là nút 1 và đáp án A. Đáp án xếp một cột từ A đến D, màn Thử nút bấm xếp nút thành cột bên cạnh nút.

## [4.6.8] - 2026-11-20

- Khi xoay màn hình 0 độ thứ tự nút xoay theo. Nút bên trái là nút 1 và đáp án A, lưới đáp án và màn Thử nút bấm đưa lên phía trên gần nút.

## [4.6.7] - 2026-11-20

- Bàn phím Nghe có phím thoát và phím xoá dài hơn.

## [4.6.6] - 2026-11-20

- Đáp án A B C D theo đúng thứ tự nút như màn Thử nút bấm ở Luyện tập, Phân loại từ và Điền từ. Giữ nút 1 để quay lại, giữ nút 2 để mở bảng điều khiển nhanh.
- Bàn phím Nghe và Từ điển có phím thoát ở đầu trái hàng dưới, phím xoá chuyển sang đầu phải hàng dưới.

## [4.6.5] - 2026-11-18

- Thống kê hiện số lượt AI và tổng token đã dùng trong tháng.

## [4.6.4] - 2026-11-18

- Màn cấu hình bộ từ xếp từng bộ thành một hàng. Tên dài được cắt bớt. Chọn một bộ không làm danh sách nhảy lên đầu.

## [4.6.3] - 2026-11-17

- Tra từ hiện loại từ. Màn đang tra ghi AI đang tra cứu dựa vào bối cảnh và có hạt sáng quanh kính lúp.

## [4.6.2] - 2026-11-17

- Từ điển mở cấu hình bộ tự lưu bằng nút bánh răng. Danh sách bộ nằm trong màn riêng.

## [4.6.1] - 2026-11-17

- Kết hợp hiện số bộ sưu tập đã chọn trên màn chuẩn bị của các module học.

## [4.5.10] - 2026-11-17

- Chọn bộ tự lưu bằng danh sách xổ xuống. Dòng chữ ghi Tự động lưu vào.
- Tên bộ dài được cắt bớt. Chưa có bộ thì báo rõ.

## [4.5.9] - 2026-11-17

- Nút cạnh ô nhập từ là kính lúp để tra. Chạm ô nhập vẫn mở bàn phím.

## [4.5.8] - 2026-11-17

- Kết quả tra từ chỉ hiện bộ đã lưu, không đổi bộ tại đó.
- Vuốt lui từ kết quả tra về màn nhập từ, không thoát Từ điển.

## [4.5.7] - 2026-11-17

- Từ điển bỏ chiều Anh Việt và Việt Anh. Máy chủ tự nhận ngôn ngữ.
- Chọn bộ từ vựng sẽ tự lưu khi tra.
- Bỏ câu ví dụ trên màn kết quả tra từ.

## [4.5.6] - 2026-11-15

- Báo rõ khi pin quá yếu để nâng cấp.
- Tự ngủ sâu sau khi tắt màn hình, chỉnh được trong Cài đặt.
- Tiết kiệm pin hơn khi tắt màn hình.
- Sửa lỗi ô vuông ở màn kết quả.
- Luyện được câu dài tới 15 từ. Nghe có nút xem nghĩa và bàn phím gọn hơn.

## [4.5.5] - 2026-11-15

- Tăng độ ổn định khi tra từ.

## [4.5.4] - 2026-11-15

- Sửa lỗi ô vuông khi hiện chữ có dấu và phiên âm.
- Đổi nhãn chiều ôn Chính tả thành Việt Anh, Anh Việt và Trộn.
- Làm lại màn Thống kê.
- Nghe ẩn bàn phím khi hiện đáp án.
- Tra từ nhanh hơn và tự đồng bộ khi thoát Từ điển.

## [4.5.3] - 2026-11-15

Màn Nghe gửi kết quả cho mọi câu. Câu dùng gợi ý được ghi là đã học nhưng không chấm điểm. Câu nhập sai rồi mới đúng tính là sai, giống màn Sắp xếp và Điền từ. Mỗi bài học gửi kèm mã phiên và thời gian làm để thống kê theo từng module. Màn Thống kê thêm hoạt động 7 ngày theo module. Thêm module Chính tả ghép từ từ các chữ cái đã xáo theo cả hai chiều Anh và Việt. Từ chỉ được tính là đã thuộc khi Luyện tập, Phân loại từ và Chính tả đều đúng 3 lần liên tiếp. Màn chính sắp lại thứ tự module với khối từ vựng lên đầu.

## [4.5.2] - 2026-11-15

Không gửi pin và sóng Wi-Fi khi chưa đọc được. Bỏ trường ví dụ cũ khi đồng bộ và dọn các chuỗi giao diện không dùng. Màn Nghe gợi ý ô kế tiếp chưa nhập đúng thay vì luôn ô đầu tiên. Câu đã dùng gợi ý coi như chưa trả lời, không ghi nhận đúng sai và không tính vào tổng kết quả.

## [4.5.1] - 2026-11-14

Sửa cảnh báo biên dịch ở màn Nghe để bản phát hành qua được bước kiểm tra.

## [4.5.0] - 2026-11-14

Từ đã thuộc khi Luyện tập và Phân loại từ đều đúng 3 lần liên tiếp. Câu đã thuộc khi Sắp xếp câu, Điền từ và Nghe đều đúng 3 lần liên tiếp. Bài học câu lấy mọi câu AI của từ.

## [4.4.0] - 2026-11-14

Thêm module Nghe. Câu AI chỉ tính đã thuộc khi xong cả Sắp xếp câu, Điền từ và Nghe. Màn Thống kê tách số từ đã thuộc và số câu đã thuộc.

## [4.3.9] - 2026-11-14

Bài sắp xếp câu gửi kèm lời câu lên máy chủ để cộng điểm riêng cho từng câu.

## [4.3.8] - 2026-11-13

Từ điển bỏ nút Trở lại sau khi tra từ. Màn kết quả ghi bộ sưu tập vừa thêm và cho đổi bộ ngay tại màn đó. Lựa chọn được nhớ cho lần tra sau.

## [4.3.7] - 2026-11-13

Màn cấu hình bộ từ có nhãn nhỏ căn trái, danh sách bộ từ chỉ hiện khi chọn Kết hợp. Sắp xếp câu đổi nhãn thành Chiều với Anh Việt và Việt Anh. Thống kê đổi giao diện giống Đồng bộ.

## [4.3.6] - 2026-11-13

Sửa màn cấu hình Bộ từ không chọn được nút chọn một và danh sách bộ từ. Lựa chọn được giữ đến khi bấm Lưu lại hoặc nút cứng quay lại.

## [4.3.5] - 2026-11-13

Năm màn chờ học mở màn cấu hình Bộ từ. Màn cấu hình có ba nút chọn một ở hàng đầu, danh sách bộ từ xếp ngang ở hàng hai, nút Lưu lại ở cuối, chỉ ghi khi bấm Lưu, nút cứng quay lại thì hủy. Từ điển hiện câu ví dụ và nghĩa tiếng Việt cả câu do máy chủ bổ sung.

## [4.3.4] - 2026-11-13

Sửa chữ Bộ từ bị ô vuông ở tiêu đề. Năm màn chờ học chọn bộ từ bằng ba nút một hàng, hiện ô đánh dấu các bộ sưu tập khi chọn Kết hợp và áp dụng ngay. Màn Bộ từ xếp nút và ô đánh dấu theo hàng, thêm nút Lưu lại, chỉ ghi khi bấm Lưu, nút cứng quay lại thì hủy. Vào Đồng bộ thì tự đồng bộ khi đã có wifi. Thống kê bỏ nút Trở lại, ra bằng nút cứng.

## [4.3.3] - 2026-11-13

Năm module học mở màn hình riêng để chọn bộ từ bằng nút chọn một và ô đánh dấu. Lật từ bỏ cài đặt Thứ tự. Sắp xếp câu dùng Số câu với 10, 20 hoặc Vô tận giống các module khác, hỏi xác nhận khi thoát giữa bài làm, và bỏ bốn nhãn Trước, Sau, Xóa, Chọn vì đã chạm thẻ và vùng câu.

## [4.3.2] - 2026-11-12

Từ điển ẩn bàn phím khi vào. Năm module học dùng chung cài đặt chọn bộ từ Tất cả, Từ mới thêm hoặc kết hợp nhiều bộ và giữ nguyên khi chuyển module.

## [4.3.1] - 2026-11-12

Sửa mã build gửi kèm khi đồng bộ để máy chủ ghi nhận đúng.

## [4.3.0] - 2026-11-12

Từ điển bỏ thông báo lỗi trùng khi không tìm thấy từ và có màn hình đang tra cứu mới. Thống kê thêm lượt scan AI và số từ scan thành công. Đồng bộ gửi kèm pin sóng wifi và phiên bản.

## [4.2.0] - 2026-11-11

Bỏ liên kết Zalo. Màn hình quét mã QR gọn hơn và cần đăng nhập. Nút quay lại tự động đồng bộ. Trang chủ báo sẵn sàng học ngoại tuyến khi có từ vựng.

## [4.1.9] - 2026-11-08

Sửa nút đổi chiều tra trong Từ điển. Phân loại từ và Điền từ dùng đáp án ABCD giống Luyện tập, bỏ chấm tròn. Phân loại từ có nhiều loại từ hơn. Bỏ dòng học ngoại tuyến ở Sắp xếp câu.

## [4.1.8] - 2026-11-08

Từ điển tra hai chiều Anh Việt, gõ tiếng Việt, thêm phím quay lại. Luyện tập đáp án một màu, nhãn ABCD. Đồng bộ dùng cả câu ví dụ.

## [4.1.7] - 2026-11-08

- Từ điển: gợi ý nằm trong ô nhập, phím Tra rộng hơn, phím cách gọn hơn, giãn khoảng cách nút thu gọn.
- Lịch sử tra tối đa 20 từ; xoá khi đăng xuất hoặc khôi phục cài đặt gốc.
- Cài đặt: biểu tượng Zalo cho mục Liên kết Zalo.

## [4.1.6] - 2026-11-08

- Đồng bộ ngay: báo "Đã đồng bộ thành công"; quá 30 giây thì dừng và báo lỗi.
- Từ điển: bàn phím chỉ còn chữ a-z, xoá, cách, tìm; sửa biểu tượng thu gọn bị ô vuông.
- Tự động phát: chuyển thành Bật/Tắt ở 5 module học.
- Đổi tên Quiz thành Luyện tập (Practice); tên module ở Trang chủ xuống dòng gọn, không cắt chữ.
- Tên tiếng Anh: Word order, Parts of speech, Gap fill.

## [4.1.5] - 2026-11-08

- Từ điển: bàn phím QWERTY luôn mở khi vào; có nút thu gọn để xem lịch sử tra, chạm ô nhập để mở lại.
- Lật từ: lật hết các từ trong một lượt thì quay về màn chuẩn bị trước khi học.

## [4.1.4] - 2026-11-08

- Bảng kéo xuống: hàng thông tin "N Từ vựng" và dung lượng "xx / yy MB (zz%)".
- 4 nút dưới giãn đều theo chiều rộng màn hình; thay nút Cài đặt bằng nút Đồng bộ ngay (có vòng xoay khi đang chạy).
- Sửa lỗi 4.1.3: kéo thanh âm lượng không còn thêm dòng dung lượng lặp lại.

## [4.1.3] - 2026-11-08

- Đồng bộ qua một API duy nhất `/api/study/sync`: gửi kết quả học chưa gửi và nhận danh sách từ, cài đặt (ghi LittleFS nguyên tử).
- Bỏ tải trước phiên học từ server chạy nền, hết lặp lại thông báo "chưa đủ từ"; Lật từ chỉ đọc dữ liệu trên máy.
- Mặc định âm lượng 100%, độ sáng 90% (khi chưa lưu giá trị).
- Bảng kéo xuống: bỏ nút xoay màn hình, thêm dung lượng LittleFS đã dùng / tổng (MB).

## [4.1.2] - 2026-11-08

- Sắp xếp màn Liên kết Zalo giống Đăng nhập: tiêu đề, QR, đếm ngược và hai nút thao tác ở đáy màn hình.
- Giữ mã nhập tay gọn gàng ở cả hai chiều; trạng thái đã liên kết có nút gỡ và trở lại.

## [4.1.1] - 2026-11-08

- Hiển thị trạng thái và xác nhận gỡ liên kết Zalo của tài khoản; gỡ xong có thể lấy mã liên kết mới.
- Chuyển Thông tin bảo hành xuống ngay dưới Mã PIN; bảo hành và đăng nhập không thay đổi.

## [4.1.0] - 2026-11-08

- Liên kết Zalo riêng trong Cài đặt: QR, mã dùng một lần và đếm ngược 5 phút.
- Bảo hành chỉ xem; tự kích hoạt khi phê duyệt đăng nhập đầu tiên, giữ nguyên khi đổi chủ.

## [4.0.2] - 2026-11-08

- Hủy ghép: thu hồi đăng nhập trên máy chủ trước khi xóa token; vẫn xóa cục bộ khi ngoại tuyến.
- Token đã thu hồi bị từ chối; ghép lại cần phê duyệt đăng nhập mới.

## [4.0.1] - 2026-11-08

- Đăng nhập: hướng dẫn, QR, đếm ngược rồi đến hai nút thao tác.
- Hiện Mã thiết bị trong Thông tin bảo hành ở mọi trạng thái.
- QR đăng nhập dùng /device-login, giữ nguyên thông tin thiết bị.

## [4.0.0] - 2026-11-08

- Hai slot OTA 3 MiB, LittleFS 8,06 MiB; hiển thị dung lượng LittleFS trong Thông tin phiên bản.
- Cần nạp full.bin qua USB để đổi phân vùng; chấp nhận xóa dữ liệu, khôi phục cài đặt gốc để khởi tạo LittleFS.

- Bảo vệ RAM trong, chuyển JSON và bảng chữ sang PSRAM/flash; thêm log heap.
- Báo lỗi bộ nhớ/lưu trữ rõ hơn, giữ dữ liệu khi thiếu RAM hoặc lỗi LittleFS.

## [3.4.8] - 2026-11-08

- Lật từ: thay gợi ý thao tác bằng từ loại, ẩn khi dữ liệu chưa có.
- Hiển thị biểu tượng tải và trạng thái kiểm tra phiên bản trên một dòng.

## [3.4.7] - 2026-11-08

- Ẩn nút cập nhật khi đang kiểm tra, hiện rõ trạng thái kiểm tra phiên bản mới.
- Lật từ: tự chọn cỡ chữ vừa khung, không ngắt từ tiếng Anh giữa dòng.

## [3.4.6] - 2026-11-08

- Giảm dùng RAM nội, bổ sung thử lại Wi-Fi có giới hạn và log chẩn đoán.
- Làm rõ hướng dẫn đăng nhập, khóa nút lấy mã trong lúc xử lý.
- Thêm Thông tin bảo hành riêng với QR Mini App; chỉ tải khi mở, bỏ khỏi màn phiên bản.
- Dọn mã thử nghiệm và phần Shadowing không còn sử dụng.

## [3.4.5] - 2026-11-08

- Sửa kết nối Wi-Fi: đợi ngắt mạng cũ xong rồi mới kết nối mạng mới.

## [3.4.4] - 2026-11-07

- Sửa lỗi kết nối Wi-Fi làm máy khởi động lại.
- Kích hoạt bảo hành: chưa kích hoạt thì hiện mã 6 số và hướng dẫn mở Mini App Zalo. Đã kích hoạt thì hiện thời hạn.

## [3.4.3] - 2026-11-07

- Cài đặt tách Đăng nhập và Kích hoạt bảo hành. Trang bảo hành hiện hạn và QR chính sách đổi trả.
- Mật khẩu Wi-Fi luôn hiện. Sửa lỗi kết nối Wi-Fi làm máy khởi động lại.

## [3.4.2] - 2026-11-07

- Khi chưa đăng nhập mà vào học, màn hình hiện Bạn chưa đăng nhập. Hai nút là Trở lại và Đăng nhập.

## [3.4.1] - 2026-11-07

- Hiện hạn bảo hành và QR chính sách đổi trả. Khôi phục cài đặt gốc không đổi bảo hành. Lật từ học offline từ bộ nhớ máy.

## [3.4.0] - 2026-11-07

- Thêm Khôi phục cài đặt gốc. Bỏ mục Thử Wi-Fi.

## [2.3.11] - 2026-11-07

- Cài đặt: Khôi phục cài đặt gốc. Hỏi xác nhận, rồi đăng xuất, xoá Wi-Fi, mã PIN, cài đặt và dữ liệu học trên máy, khởi động lại về mặc định.

## [2.3.10] - 2026-11-06

- i18n: thêm OTA_CONNECTING (Connecting... / Đang kết nối...) khi OTA thử lại kết nối.
- Docs/CI: URL nạp USB chuẩn https://fkit.vn/firmware?spu=fdictone (thôi dùng product=fdictone).
- CI: sửa mục CHANGELOG để script lấy ghi chú không còn hiểu nhầm dấu hỏi trên query string.

## [2.3.9] - 2026-11-06

- Không phát hành OTA: đã thêm OTA_CONNECTING; CI fail vì ghi chú CHANGELOG dạng firmware?spu=... bị parser coi là lỗi mã hóa.

## [2.3.8] - 2026-11-06

- CI: sửa cảnh báo biên dịch -Wunused-function trong scr*flashcard.c (xóa helper label/hrow/btn thừa sau khi dùng mẫu cài đặt chung ui_setup*\*). Bản 2.3.6 và 2.3.7 không xuất OTA vì bước Build app firmware fail.

## [2.3.7] - 2026-11-06

- Cài đặt: thêm bản dịch GRAYSCALE_MODE (Black & white / Chế độ đen trắng).
- Màn đăng nhập: đổi nhãn bước "Định danh" thành "Đăng nhập" (en: Sign in).
- Màn đăng nhập: nút đỏ đổi thành "Đăng xuất" / Log out (cùng luồng hủy ghép: xóa device_token + user_name).

## [2.3.6] - 2026-11-06

- Sửa lỗi: mở Từ điển làm máy khởi động lại (tràn stack task LVGL do lịch sử 30 từ ~8,4 KB trên stack; hàng chờ thêm từ 64 KB trên stack task fd_dict). Chuyển sang bộ đệm tĩnh/PSRAM, tăng stack fd_dict lên 8 KB.
- Trang chủ: icon riêng cho Phân loại từ (nhãn), Điền từ (bút chì), Từ điển (sách mở) — không còn trùng Quiz / Sắp xếp câu / Flash card.
- Màn cài đặt trước khi học dùng chung một mẫu cho Flash card, Quiz, Sắp xếp câu, Phân loại từ, Điền từ; nút Bắt đầu gọn hơn (36 px, giữa màn).
- Tự động phát (Tắt / 1 lần / 2 lần) cho mọi module như Quiz; mặc định Tắt. Sắp xếp câu thay công tắc "Phát âm sau mỗi câu" bằng Tự động phát.

## [2.3.5] - 2026-11-06

- Đăng nhập: cổng học đổi nhãn thành "Đăng nhập để tiếp tục" (coi ghép thiết bị là bước đăng nhập).
- Module mới: Phân loại từ và Điền từ (4 đáp án, offline từ kho đồng bộ, cần đăng nhập).
- Từ điển online: tra qua dict.fkit.vn, lịch sử 30 từ, mặc động thêm vào từ cần học (hàng chờ khi lỗi mạng).
- Trang chủ: thêm ô Phân loại từ, Điền từ, Từ điển.

## [2.3.4] - 2026-11-06

- Sắp xếp câu: thêm cài đặt số câu mỗi lượt (5/10) và hướng dịch (Việt > Anh / Anh > Việt); giữ tùy chọn phát âm sau mỗi câu.
- Sắp xếp câu: ghim nút ở đáy màn hình, bỏ dòng gợi ý “Chạm các từ theo đúng thứ tự”.
- Trang chủ: khi có Wi-Fi hiển thị “Đã đồng bộ vào lúc” + giờ đồng bộ cuối thay cho “Đã kết nối”.
- Thống kê: giao diện thẻ mới, căn trái nhãn, ghim nút Trở lại / Thử lại ở đáy màn hình.

## [2.3.3] - 2026-11-06

- OTA: bỏ ngưỡng pin cứng trên firmware; chỉ dùng min_battery từ server.

## [2.3.2] - 2026-11-06

- Thử nút bấm: đảo thứ tự vòng tròn 1..4 khớp nút vật lý (trái → phải: IO21, IO14, IO3, IO2).

## [2.3.1] - 2026-11-06

- Cập nhật firmware: hạ ngưỡng pin tối thiểu từ 10% xuống 5%.

## [2.3.0] - 2026-11-06

- Đồng bộ: sao chép toàn bộ bộ từ, nghĩa, câu ví dụ và cài đặt học từ mini app về máy (LittleFS, ghi nguyên tử); cloud là nguồn đúng, từ/bộ bị xoá trên cloud cũng bị xoá trên máy.
- Tự đồng bộ nền khi có Wi-Fi (kiểm tra revision ~90 s), nút Đồng bộ ngay; màn Đồng bộ hiện số từ, câu, bộ, lần đồng bộ cuối, kết quả chờ gửi.
- Kết quả học offline lưu hàng đợi bền vững, gửi theo lô khi có mạng, chỉ xoá khi server xác nhận.
- Quiz (đổi tên từ Học tập), Flash card, Sắp xếp câu học 100% offline từ kho đồng bộ, theo ưu tiên từ mới/chưa thuộc; mọi mô-đun học cần ghép thiết bị.
- Thống kê lấy trực tiếp từ server (gửi kết quả chờ trước), không Wi-Fi thì báo cần kết nối.
- Trang chủ: hàng 1 Flash card, Quiz, Sắp xếp câu; hàng 2 Đồng bộ, Thống kê, Cài đặt.

## [2.2.10] - 2026-11-05

- Thử nút bấm: thêm têu đề, hướng dẫn và dòng trạng thái (giống các màn kiểm thử khác).

## [2.2.9] - 2026-11-05

- Thử loa & micro: tự chuẩn hoá âm lượng bản ghi (tối đa 20x) và tăng gain micro lên 30 dB, phát lại nghe rõ hơn.

## [2.2.8] - 2026-11-05

- Thử 4 nút bấm: 4 vòng tròn số 1–4, sáng lên và kêu bíp mỗi lần bấm (không giới hạn).
- Thử loa & micro: thêm thanh âm lượng.

## [2.2.7] - 2026-11-05

- Thử Wi-Fi: gửi báo cáo kết quả lên máy chủ, hiện trạng thái gửi.
- Sửa lỗi khởi động lại khi thử loa (hỏng heap lúc kết thúc luồng âm thanh): âm thử phát bằng PCM dựng sẵn, ngắn (1,5 s / 3 s).

## [2.2.6] - 2026-11-05

- Thử loa & micro: sửa icon bị ô vuông; âm thử nhỏ hơn (-18 dB) và vào/ra êm để tránh sụt áp gây khởi động lại.

## [2.2.5] - 2026-11-05

- Thử 4 nút bấm: chỉ hiện Nút 1–4 (trái → phải), bớt chữ.
- Sửa lỗi bấm một nút bị ghi nhận thêm nút IO21: bỏ qua lần nhấn "ma" xảy ra gần như cùng lúc với nút khác; log mức GPIO cả 4 nút để chẩn đoán.

## [2.2.4] - 2026-11-05

- Cài đặt: mục đổi tên "Dành cho nhà phát triển" (công tắc bên trong vẫn là "Chế độ nhà phát triển").
- Gỡ bỏ hoàn toàn tính năng Shadowing (ô Home, màn hình, icon, chuỗi, API luồng video).

## [2.2.3] - 2026-11-05

- Thử 4 nút bấm: 4 ô một hàng ở đáy màn hình, đúng vị trí nút thật (IO2, IO3, IO14, IO21).
- Thử Wi-Fi: giao diện mới (vạch tín hiệu, vòng tiến độ 60 s, thẻ số liệu, kết luận màu, RSSI min/TB/max).
- Thử micro chuyển vào Chế độ nhà phát triển, đổi tên "Thử loa & micro", thêm thử loa (âm 1 kHz, quét tần số).

## [2.2.2] - 2026-11-05

- Cài đặt > Chế độ nhà phát triển: màn hình riêng gồm công tắc bật/tắt, Thử 4 nút bấm (bấm lần lượt B1–B4, Đạt khi đủ 4) và Thử Wi-Fi (SSID, RSSI, IP; 60 s gửi HTTP tới máy chủ, đếm thành công/lỗi, độ trễ TB/max, số lần mất kết nối).

## [2.2.1] - 2026-11-05

- Phát hành lại đầy đủ thay đổi 2.2.0; icon đen-trắng (tương phản) trên bảng nhanh.

## [2.2.0] - 2026-11-05

- Wi-Fi: tăng bộ đệm RX (ổn định hơn khi OTA).
- Logo FDict chỉ hiện lúc khởi động / bật từ nút Ngủ.
- Sắp xếp câu: tùy chọn phát âm sau mỗi câu trước khi Bắt đầu.
- Bảng nhanh: icon đen-trắng đổi sang biểu tượng tương phản (nửa vòng).

## [2.1.9] - 2026-11-05

- Sửa rè/méo loa ở mức âm lượng cao: âm lượng tối đa giờ không vượt mức gốc của bộ giải mã (0 dB).
- Thanh âm lượng chỉnh đều tai hơn (giảm dần theo dB): 100% to nhất không méo, 50% khoảng -20 dB.
- Mức âm lượng ở 70% trở xuống sẽ nhỏ hơn trước; tăng lên nếu cần.
- Bảng kéo xuống: nút Home thay bằng nút bật/tắt màn hình đen trắng.

## [2.1.8] - 2026-11-05

- Thêm màn "Thử micro" (Cài đặt): ghi âm 5 giây từ micro trên máy, hiện thời lượng và mức âm, nghe lại qua loa hoặc xóa bản ghi.
- Bản ghi lưu trong bộ nhớ máy (một file, ghi đè lần trước), kiểm tra dung lượng trống trước khi ghi.
- Khi nghe lại, âm lượng được giữ ở mức vừa phải để tránh rè.

## [2.1.7] - 2026-11-05

- Sắp xếp câu: mỗi từ là một thẻ, chạm lần lượt để ghép câu, đủ từ là tự chấm ngay; chạm vào câu để xóa từ vừa chọn.
- Học được khi không có mạng: dùng bộ câu đã tải hoặc câu mẫu có sẵn, chấm ngay trên máy; kết quả tự đồng bộ khi có mạng trở lại.
- Ô "Sắp xếp câu" có biểu tượng riêng (mảnh ghép).

## [2.1.6] - 2026-11-04

- Thêm bài học mới "Sắp xếp câu": xếp các thẻ từ đã xáo trộn thành câu tiếng Anh hoàn chỉnh bằng nút bấm hoặc chạm, kiểm tra đáp án ngay, xem câu đúng và nghĩa tiếng Việt. Câu lấy từ ví dụ trong bộ từ của bạn, chưa có thì dùng câu mẫu.

## [2.1.5] - 2026-11-04

- Thêm chế độ đen trắng trong Cài đặt.

## [2.1.4] - 2026-11-04

- Kiểm tra cập nhật ổn định hơn: tự thử kết nối lại khi mạng chập chờn; chỉ kiểm tra khi mở màn Thông tin; tải xong tự khởi động lại.

## [2.1.3] - 2026-11-03

- Flashcard và Quiz học cả từ quét bài học / bộ từ trên Mini App.

## [2.1.2] - 2026-11-02

- Bước 2 hiện mã kích hoạt bảo hành nhanh hơn: xin mã ngay (bỏ lần hỏi trạng thái trước), dùng lại mã còn hạn khi mở lại màn.

## [2.1.1] - 2026-11-02

- Man Ghep chi con 2 buoc: Buoc 1 Dinh danh, Buoc 2 Kich hoat bao hanh (thay Lien ket Zalo). Nhap ma 6 so trong Mini App = lien ket Zalo + kich hoat bao hanh.
- Buoc 2 xong khi server bao bao hanh da kich hoat (zalo-link/status warranty_activated, ban ghi bao hanh rieng theo thiet bi). Bo khoi Buoc 3.

## [2.1.0] - 2026-11-02

- Màn _Ghép thiết bị_: Bước 3 _Kích hoạt bảo hành_. Khi đã liên kết Zalo mà chưa kích hoạt: "Bước 3: Kích hoạt bảo hành" + "Kích hoạt trong Zalo Mini App Fdict" (tự hỏi lại mỗi 10 s). Đã kích hoạt: "Đã kích hoạt bảo hành" + ngày hết hạn (dd/mm/yyyy, giờ VN).
- Trạng thái bảo hành đọc từ `POST /api/devices/zalo-link/status` (`warranty_activated`, `warranty_expires_at`). Không có thao tác kích hoạt trên máy (chỉ trong Zalo Mini App).
- Cài đặt: hàng Ghép thiết bị báo "Chưa kích hoạt bảo hành" (màu cảnh báo); _Thông tin_ thêm hàng _Bảo hành_.

## [2.0.1] - 2026-11-02

- Home: thêm ô _Shadowing_ (🎬) mở trình phát video toàn màn hình (ngang 320x240; máy đang dọc thì tạm xoay ngang, thoát trả lại hướng cũ, không lưu NVS).
- Video cố định `https://www.youtube.com/watch?v=Gp340_5dT5g`, phát qua server: `GET /api/devices/media/stream` (Bearer thiết bị, `fd_ota_base_url()`), luồng FDMS v1 = MJPEG 320x240 ~10 fps + PCM s16 mono 16 kHz.
- Giải mã JPEG bằng TJpgDec trong ROM vào 2 bộ đệm PSRAM; âm thanh qua ES8311 bằng API luồng mới `fd_audio_stream_*` (bộ đệm jitter 3 s, bắt đầu phát khi đủ 0,8 s). Đồng bộ: âm thanh là đồng hồ, khung trễ > 200 ms bị bỏ.
- Trạng thái: đang tải / chưa WiFi / chưa ghép / server bận (429/503) / lỗi mạng / hết video. Chạm hoặc vuốt mép để thoát.

## [2.0.0] - 2026-11-02

- Màn _Ghép thiết bị_ thành 2 bước: thanh bước (1) Định danh → (2) Liên kết Zalo. Bước 1 giữ nguyên QR + web (Gmail/OTP) + poll.
- Định danh xong tự chuyển thẳng Bước 2: mã 6 số (5 phút, đếm ngược, "Lấy mã mới", "Để sau"), nhập trong Mini App FDict trên Zalo. Mở lại khi đã ghép nhưng chưa liên kết Zalo -> vào thẳng Bước 2. Đã liên kết -> 2 bước đều ✓ + tài khoản / Hủy ghép đôi như cũ.
- Cài đặt: bỏ hàng "Bước 2: Liên kết Zalo" của 1.3.7; thẻ ghép mở màn Ghép thiết bị, hiện "Chờ liên kết Zalo" khi đã ghép mà chưa liên kết.

## [1.3.7] - 2026-11-02

- Cài đặt: thêm hàng "Bước 2: Liên kết Zalo" dưới thẻ định danh (Bước 1). Chưa định danh thì mờ; chưa liên kết hiện "Chờ liên kết Zalo", đã liên kết hiện "Đã liên kết Zalo".
- Hộp mã 6 số (hết hạn 5 phút, đếm ngược, "Lấy mã mới", "Để sau"); nhập mã trong Mini App FDict trên Zalo. Thiết bị poll `/api/devices/zalo-link/poll` mỗi 4 s; mã không ghi log.
- Khởi động và khi mở Cài đặt: hỏi `/api/devices/zalo-link/status` (task nền `fd_zlink`).

## [1.3.6] - 2026-10-27

- Lab/dev: doi base URL sang `https://fdict-dev.fkit.vn` (QR `/pairing-device`); HTTPS dung chung certificate bundle nhu production, khong tat kiem tra chung chi. Van cho phep `http://` Lab neu cau hinh lai thanh HTTP LAN.
- Che do nha phat trien bat van chon Lab qua `fd_ota_base_url()` / `fd_ota_pair_web_url()`; tat van dung `https://dict.fkit.vn`.

## [1.3.5] - 2026-10-26

- Cập nhật firmware: hạ ngưỡng pin tối thiểu để bắt đầu cập nhật từ 30% xuống 10%.

## [1.3.4] - 2026-10-26

- Cài đặt: chỉ báo chưa ghép thiết bị tinh tế hơn: bỏ nền và viền nổi bật, chỉ giữ chữ trạng thái màu cam và một chấm cam nhỏ ở góc biểu tượng.

## [1.3.3] - 2026-10-26

- Thông tin: dòng Chip chỉ hiện tên rút gọn (vd "ESP32-S3").
- Cài đặt: khi chưa ghép thiết bị, mục Ghép thiết bị được làm nổi bật (nền vàng nhạt, viền và chữ cam, biểu tượng cảnh báo).

## [1.3.2] - 2026-10-26

- Cài đặt: mục Ngôn ngữ nằm ngay dưới Wi-Fi, nhãn chỉ hiện theo ngôn ngữ hiện tại; chọn ngôn ngữ xong tự quay về Cài đặt.
- Dịch Việt/Anh: Ghép thiết bị, Mã PIN, hộp thoại Ngủ, bảng nhanh, màn chào, thông báo.
- Thông tin: RAM nội bộ và PSRAM hiển thị dạng "đã dùng / tổng (%)" như dòng Dữ liệu.

## [1.3.1] - 2026-10-26

- Học tập (Anh-Việt): khi bật Tự động phát (1 lần / 2 lần), máy tự đọc từ vựng mỗi khi chuyển sang câu hỏi mới, kể cả câu đầu tiên và câu sau khi tải thêm; mỗi câu chỉ đọc một lượt.

## [1.3.0] - 2026-10-26

- Giao diện song ngữ Tiếng Việt / English (lv_i18n): Trang chủ, Cài đặt, Thông tin, Wi-Fi, Học tập, Flash card và các màn cài đặt con.
- Cài đặt: thêm mục “Ngôn ngữ / Language” để chọn ngôn ngữ, lưu lại sau khi khởi động lại (mặc định Tiếng Việt).
- Màn Thông tin: RAM hiển thị dạng đã dùng (% / tổng), MAC chuyển sang nhóm Kết nối, giọng đọc ghi “(SVOX Pico)”, bỏ chữ OK.

## [1.2.7] - 2026-10-26

- Màn hình Thông tin phiên bản: tách RAM thành hai dòng RAM nội bộ và PSRAM, hiển thị đã dùng / tổng.

## [1.2.6] - 2026-10-26

- Màn hình Thông tin phiên bản: bỏ chữ "Chính thức" sau địa chỉ máy chủ.

## [1.2.5] - 2026-10-26

- Bản thử cập nhật OTA, không đổi tính năng.

## [1.2.4] - 2026-10-25

- Màn Thông tin: khi chưa kết nối Wi-Fi, bấm dòng “Cần Wi-Fi để kiểm tra cập nhật” (gạch chân) để mở nhanh màn cài đặt Wi-Fi.

## [1.2.3] - 2026-10-25

- Màn hình chào: chữ “FDict One - Máy học từ vựng” nhỏ hơn một cỡ (Noto 14), vẫn một dòng, căn giữa dưới logo.

## [1.2.2] - 2026-10-25

- Bản kiểm thử cập nhật OTA từ 1.2.1, không đổi tính năng.
- Log khởi động ghi rõ build_id và độ dài (10 ký tự).

## [1.2.1] - 2026-10-25

- Sửa mã bản dựng chỉ có 9 ký tự (máy chủ báo lỗi 400): nay đủ 10 ký tự hex đầu SHA256 của ELF.
- Thêm DNS dự phòng khi Wi-Fi không phân giải được tên máy chủ (lỗi: mạng).
- Máy đang chạy 1.1.9/1.2.0 cần nạp lại qua USB.

## [1.2.0] - 2026-10-25

- Màn hình chào: dòng chữ “FDict One - Máy học từ vựng” dưới logo hiển thị trên một dòng, không còn bị xuống dòng.

## [1.1.9] - 2026-10-25

- Màn hình chào hiển thị logo và dòng “FDict One - Máy học từ vựng”.
- Thống nhất tên gọi: thiết bị là FDict One, phần mềm máy tính là FDict (menu cấu hình, tài liệu, thông báo).

## [1.1.8] - 2026-10-25

- Đổi tên hiển thị của máy thành FDict One; phần mềm máy tính tên là FDict.
- Phiên bản chỉ còn dạng “FDict One - x.y.z” (màn Thông tin hiển thị đúng dạng này); màn khởi động chỉ còn logo và chữ FDict One.
- Mã build mới: 10 ký tự hex đầu của SHA256 file ELF.
- Máy đang chạy bản cũ (FDICT-x.y.z) cần nạp lại qua USB.

## [1.1.7] - 2026-10-25

- Đổi định dạng mã build: bỏ tiền tố fdictdm, chỉ còn 2 chữ số + 4 ký tự hex (ví dụ 10a3f9).
- Đổi tên hiển thị của máy thành Fdict One.
- Nạp firmware trực tiếp qua USB từ trình duyệt (Chrome/Edge): cắm cáp USB, mở https://fkit.vn/update?product=fkit, bấm Kết nối, chọn cổng rồi làm theo hướng dẫn.

## [1.1.6] - 2026-10-25

- Flash card lấy thẻ từ máy chủ (bộ từ của tài khoản) qua HTTPS với token thiết bị, lưu bộ nhớ đệm để dùng khi offline; chưa ghép hoặc chưa có dữ liệu thì dùng bộ từ mẫu.

## [1.1.5] - 2026-10-25

- Đồng hồ trên bảng cài đặt nhanh cập nhật mỗi phút thay vì mỗi giây.

## [1.1.4] - 2026-10-25

- Đồng hồ trên bảng cài đặt nhanh cập nhật mỗi phút thay vì mỗi giây.

## [1.1.3] - 2026-10-25

- Thêm đồng hồ (giờ:phút) cạnh biểu tượng pin trên bảng cài đặt nhanh (vuốt từ trên xuống), tự cập nhật; hiện --:-- khi chưa đồng bộ giờ.

## [1.1.2] - 2026-10-25

- Kiểm tra cập nhật OTA không còn chờ đồng bộ giờ (SNTP); chỉ cần có WiFi.

## [1.1.1] - 2026-10-24

- Thêm nút Khởi động lại ngay sau khi cập nhật OTA xong để áp dụng bản mới tức thì (vẫn tự khởi động lại khi rảnh).

## [1.1.0] - 2026-10-24

- Bản kiểm tra cập nhật OTA tự động; không thay đổi tính năng.

## [1.0.9] - 2026-10-24

- Kiểm tra cập nhật OTA hoạt động cả khi thiết bị chưa ghép (vẫn gửi device_id), không còn báo "Lỗi: mạng".

## [1.0.8] - 2026-10-24

- Bản kiểm tra luồng cập nhật OTA (sau bản vá device_id của 1.0.7); không thay đổi tính năng.

## [1.0.7] - 2026-10-24

- Sửa lỗi cập nhật OTA báo "Lỗi: mạng" và mất ghép: tự thêm device_id vào URL tải firmware khi thiết bị đã ghép.

## [1.0.6] - 2026-10-24

- Sửa bước cài gh khi tạo GitHub Release; hạ log tên WiFi (SSID) xuống mức DEBUG.

## [1.0.5] - 2026-10-24

- CI đẩy cả app.bin và full.bin của cùng một bản build lên máy chủ (lưu trên S3) và tự tạo GitHub Release (full.bin, app.bin, SHA256SUMS); chỉ thử lại khi lỗi mạng/429/5xx. README bổ sung phần app.bin và full.bin.

## [1.0.4] - 2026-10-24

- CI tự đẩy file -full.bin của cùng bản build lên server để nạp USB trên web; chỉ thử lại khi lỗi mạng/5xx.

## [1.0.3] - 2026-10-24

- Đổi định dạng tên phiên bản firmware từ FDICT-DM-x.y.z thành FDICT-x.y.z (ví dụ FDICT-1.0.3). Thiết bị chấp nhận ảnh OTA có tiền tố FDICT-; Build ID giữ nguyên dạng fdictdm10 + 4 hex SHA256 ELF.

## [1.0.2] - 2026-10-23

- Loa: sửa mất tiếng sau khi ngủ/thức (ES8311 giữ mute DAC 0x31 qua reset; nay luôn bỏ mute sau init codec); giữ PA tắt qua deep sleep.

## [1.0.1] - 2026-10-23

- Flash card: màn cài đặt trước phiên (kiểu Học tập): Số thẻ 10 / 20 / Tất cả, Thứ tự, Mặt trước (Từ / Nghĩa), Tự động phát; lưu NVS `fc_cfg`; thay màn danh sách thẻ.

## [1.0.0] – 2026-10-23 – Phát hành đầu tiên / Initial release

- Thông tin phiên bản: thêm Bộ nhớ flash, Dữ liệu (/data đã dùng / tổng), Giọng đọc (OK / Thiếu), RAM trống (Nội bộ · PSRAM).
- Thông tin phiên bản: sắp xếp theo nhóm Thiết bị / Phần mềm / Bộ nhớ / Kết nối; nút Kiểm tra cập nhật ở đầu; "Không có bản nâng cấp" khi đã mới nhất.
- Loa: bấm phát âm khi đang phát (hoặc ngay sau âm đúng/sai) được xếp hàng thay vì bị bỏ qua; bỏ log lỗi i2s lúc khởi động.
- Giao diện LVGL 9, bố cục dọc và ngang, font Noto Sans tiếng Việt.
- Học tập: flashcard, trắc nghiệm 4 đáp án lưới 2x2, tự phát âm x1 / x2 / Tắt.
- Dữ liệu giọng Pico (~1,4 MB) chuyển sang phân vùng flash `voice` (mmap, kiểm tra header + CRC32); ứng dụng còn ~1,5 MB. Bảng phân vùng mới: `storage` 6,06 MB + `voice` 1,75 MB — lần đầu phải nạp USB bằng `-full.bin`. Thiếu dữ liệu giọng: TTS tắt, máy vẫn chạy.
- Giảm kích thước firmware ~110 KB: font Montserrat 24/32 rút gọn + nén, logo RGB565A8, Log V2, bỏ IPv6, bỏ Wi-Fi OWE/SAE-PK, bỏ mbedTLS PEM-write/CRL/P-521.
- Học tập: Số câu 10 / 20 / Vô tận (nối nhiều phiên máy chủ, nạp nền trước khi hết câu; offline học vòng lại cache); kết quả từng phiên vào hàng chờ gửi.
- Học tập: Tự động phát Tắt / 1 lần / 2 lần; đáp án không còn tiền tố A–D; nút Bắt đầu ghim đáy màn.
- Học tập mở câu hỏi ngay từ cache trên máy (cache-first), tải bổ sung ở nền; kết nối HTTPS giữ lại (keep-alive) giữa các lần gọi API.
- Học offline: cache bài học từ `/api/study/start` trên LittleFS.
- Kết quả học (online lẫn offline) lưu ngay trên máy (`/data/outbox`, ghi nguyên tử, lưu tiến độ sau mỗi câu), tự gửi `POST /api/study/result` khi có mạng (thử lại có backoff, chống trùng theo `session_id`, giới hạn 50 bản / 512 KB). Màn Home hiển thị số kết quả chờ đồng bộ.
- Phát âm offline bằng SVOX Pico TTS (en-US) nhúng trong firmware.
- WiFi manager, ghép thiết bị bằng QR, OTA (SHA256 + rollback, slot 4 MB).
- Thông báo lỗi HTTP thân thiện (401/410/429/5xx).
- Màn _Thông tin_ hiển thị kích thước firmware.
- Màn chào: logo Fdict 1 giây mỗi lần bật màn hình (khởi động và khi thức dậy), chặn thao tác trong lúc hiện.
- Học tập: âm "ting" khi trả lời đúng, âm trầm hai nốt khi sai (tổng hợp trên máy, theo âm lượng); phát trước phần đọc từ.
- Chế độ nhà phát triển (server Lab LAN) mặc định tắt.
- Mã nguồn mở theo Apache-2.0; URL máy chủ là tuỳ chọn Kconfig (placeholder).
