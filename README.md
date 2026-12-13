# Dual Raspberry Pi UDP Multiplayer Game

[完整架構與 Phase 0–9 驗收計畫](PROJECT_PLAN.md)
· [兩台 Raspberry Pi 3B 的 Ethernet 直連步驟](docs/architecture/ethernet-direct.md)

目前提供 C++17 診斷程式、直連驗收腳本、UDP 收發工具和 Phase 3 的 SDL2 本機對戰原型。雙機直連使用 Host `192.168.77.2` 和 Client `192.168.77.1`。

## 已實作的步驟

1. 初始化 Git，在 CMake 建立 Host 與無 SDL2 依賴的 headless 建置選項。
2. 實作 `cpp_smoke`，檢查 C++17 和固定工作負載的 checksum，另提供五次短跑的 CPU 初測 CSV。
3. 實作 `sdl2_smoke`，檢查一個 SDL2 畫面的建立及繪製，並可互動驗證 W、滑鼠移動和左鍵。優先試硬體加速 renderer 與相對滑鼠模式，記錄使用的後端。
4. 將 C++ 和 SDL2 dummy video 測試接入 CTest，並提供硬體盤點腳本。

## 你需要準備

- 兩台 Raspberry Pi 3B、各自的 microSD 與 micro USB 電源、兩組 USB 鍵鼠、一個螢幕及標準 HDMI 線。
- 一條 RJ45 Ethernet 網路線，接兩台 3B 的內建網路埠。
- 3B 支援 Raspberry Pi OS 64-bit。若需要安裝系統，可用 Raspberry Pi Imager 為 Host 準備 Desktop 版、為 Client 準備 Lite 版。兩台都已有可用系統時可先沿用。若兩台都裝 Desktop，也可輪流接同一螢幕測試。 [Raspberry Pi 3B 規格](https://www.raspberrypi.com/products/raspberry-pi-3-model-b/) · [64-bit 相容型號](https://www.raspberrypi.com/software/operating-systems/)

## 兩台 Pi 都要執行

將專案檔案複製到兩台 Pi，並在各自的專案目錄執行。安裝套件所需的連線可在準備期間使用，正式對戰走 Ethernet 直連。

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config git usbutils

mkdir -p phase0-reports
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=OFF
cmake --build build-headless
(set -o pipefail; (cd build-headless && ctest --output-on-failure -R '^phase0_') | tee phase0-reports/ctest-headless.txt)
(set -o pipefail; ./build-headless/cpp_smoke | tee phase0-reports/cpp-smoke.txt)
./build-headless/cpp_smoke --benchmark > phase0-reports/cpu.csv
bash scripts/collect_pi_info.sh > phase0-reports/hardware.txt
```

核對 CTest 為 `1/1` 通過，且 `cpp_smoke` 印出 `status=PASS`、`cxx_standard=201703`。若準備的是 64-bit 系統，同時核對硬體報告的 `userspace_bits=64` 和程式的 `pointer_bits=64`。兩台的 CPU 初測請用相同 Release 設定，在空閒時執行。比較 checksum 與五輪耗時的中位數，並記下供電、散熱與是否有背景負載。Ethernet 未接時，速率欄位可能顯示 `unavailable`，協商結果在連接後補記。

## 候選 Host 接 HDMI 後執行

在該板的桌面終端機執行。若兩台都能作為候選 Host，可以依序使用同一個螢幕和同一套測試。

```bash
sudo apt install libsdl2-dev

mkdir -p phase0-reports
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-host
(set -o pipefail; (cd build-host && ctest --output-on-failure -R '^phase0_') | tee phase0-reports/ctest-host.txt)
(set -o pipefail; ./build-host/sdl2_smoke 2>&1 | tee phase0-reports/sdl2.txt)
bash scripts/collect_pi_info.sh > phase0-reports/hardware.txt
```

CTest 應顯示 `2/2` 通過。互動視窗開啟後，按下並放開 **W**，移動滑鼠並點一下左鍵。十字準星應跟著移動並在收齊操作後換色。按 **Esc** 結束，確認輸出 `input_status=PASS`，同時保留 `video_driver`、`renderer` 和 `relative_mouse`。若相對模式顯示 `UNAVAILABLE`，程式會使用絕對位置，這項結果要帶入 Phase 3 的瞄準設計。

## Phase 0 驗收交接

提供兩台 Pi 各自的 `phase0-reports/`，並註明各自的供電、散熱與 HDMI 顯示情況。最低驗收條件是兩台都通過 C++17 建置與執行，並有至少一台候選 Host 通過實體畫面和鍵鼠驗證。優先以已通過 HDMI 和 SDL2 測試的一台 3B 做 Host。下一階段依[直連指南](docs/architecture/ethernet-direct.md)設定固定 IPv4，做離線直連和雙向通訊驗收。

## Phase 1 乙太網路驗收

在接 HDMI 的 Host（`192.168.77.2`）進入專案目錄，執行以下兩次檢查。把 `your_user` 換成 Client（`192.168.77.1`）的登入帳號。兩台各自若使用不同的有線介面名稱，將該端的 `eth0` 修改為 `ip -br link` 所顯示的名稱。

```bash
mkdir -p phase1-reports
client_user=your_user

(set -o pipefail; bash scripts/phase1_check.sh host eth0 2>&1 | tee phase1-reports/host.txt)
(set -o pipefail; ssh -b 192.168.77.2 "$client_user@192.168.77.1" \
  'bash -s -- client eth0' < scripts/phase1_check.sh 2>&1 | tee phase1-reports/client.txt)
```

兩行都應印出 `PHASE1_LINK=PASS`，並各自收到 4 個 ping 回覆。第二行同時驗證透過直連網路的 SSH 登入。腳本檢查實體鏈路、預期的 `/30` 位址、往對端是否走指定 Ethernet 且無中繼閘道，以及該介面是否有預設 IPv4 路由。 [Linux route 查詢](https://man7.org/linux/man-pages/man8/ip-route.8.html) · [iputils ping](https://man7.org/linux/man-pages/man8/ping.8.html)

保存首次報告。兩台重新開機後，再用另一組檔名重跑。兩台各自的 `boot_id` 應不同於首次報告，兩次皆通過即可確認固定設定在重開機後生效。留存離線驗收證據時，在 Host 本機終端操作，保留直連網路線，停用其他上網路徑後重跑這兩行。若要用 PC 操作 Host，依 [Wi‑Fi 管理方式](docs/architecture/ethernet-direct.md#5-從-pc-經-wi-fi-管理-host)連線。

## Phase 2 UDP 收發

更新兩台 Pi 的專案原始碼後，在各台專案根目錄建置。兩個 UDP 工具都可在 headless 建置使用。安裝了 Python 3 時，CTest 也會註冊 loopback 整合測試。Python 僅用於啟動兩個 C++ 程式、送入測試封包和核對統計。

```bash
cmake -S . -B build-phase2 -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=OFF
cmake --build build-phase2 --parallel 2
(cd build-phase2 && ctest --output-on-failure -R phase2_)
```

若 Client 已有 `c++`，也可以直接建置發送端。

```bash
mkdir -p build-phase2
c++ -std=c++17 -O2 -I. common/protocol/input_packet.cpp client/network/udp_sender.cpp -o build-phase2/udp_sender
```

先在 **Host `192.168.77.2`** 啟動接收端，看到 `listening` 後，在 **Client `192.168.77.1`** 啟動發送端。

```bash
# Host 終端機
./build-phase2/udp_receiver 192.168.77.2 47000 192.168.77.1
```

```bash
# Client 終端機，以 60 Hz 發送 600 個模擬輸入
./build-phase2/udp_sender 192.168.77.1 192.168.77.2 47000 --rate 60 --count 600
```

Client 結束後，在 Host 按 **Ctrl+C** 印出接收統計。乾淨的直連測試預期 Client 有 `sent=600 send_errors=0`，Host 有 `unique=600 highest_seq=600 missing_through_highest=0`。可用 `--verbose` 逐包看序號，或把發送速率改成 30／120 Hz。每次重測重新啟動接收端，讓統計對應一個發送端的來源 IP 和 UDP port。

Phase 2 封包固定為 46 bytes，使用大端序的 v1 `INPUT_STATE` 和診斷 Session 0。接收端會計數格式錯誤、超長截斷、來源不符、重複、亂序與超出 1024 個序號觀察範圍的舊包。`missing_through_highest` 只反映從序號 1 至最高已收到序號的缺口，要找尾端缺包仍需對照 Client 的 `last_seq` 和發送統計。`gap_*` 是 Host 本機相鄰有效唯一收包的時間間隔，單位為微秒。 [封包欄位規格](PROJECT_PLAN.md#5-udp-協定草案-v1) · [Linux UDP 說明](https://man7.org/linux/man-pages/man7/udp.7.html)

## Phase 3 SDL2 本機對戰原型

在接 HDMI 的 Host 專案目錄建置。Host 需要 `libsdl2-dev`。這一階段由 Host 模擬第二位玩家。

```bash
cmake -S . -B build-phase3 -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-phase3 --parallel 2
(cd build-phase3 && ctest --output-on-failure -R '^phase3_')
./build-phase3/phase3_game
```

| 操作 | 效果 |
| --- | --- |
| Enter | 開始，或於勝負畫面重開 |
| WASD | 移動藍色 P1 |
| 滑鼠 | 移動 P1 準星 |
| 左鍵 | 射擊，按住時依冷卻間隔連射 |
| Esc | 離開 |

畫面顯示雙方 HP、各自準星與子彈。橘色 P2 的移動、準星和射擊由固定 tick 序列控制。子彈撞擊對手後消失並扣血，同一 tick 的雙方擊倒會判平局。遊戲更新固定為 60 Hz，`--fps 30` 和 `--fps 60` 調整畫面更新上限。P1 優先使用相對滑鼠模式，SDL 不支援時會使用視窗內的絕對座標。 [SDL2 相對滑鼠](https://wiki.libsdl.org/SDL2/SDL_SetRelativeMouseMode)

```bash
./build-phase3/phase3_game --demo --fps 30
./build-phase3/phase3_game --verify
```

`--demo` 自動重播兩位玩家的操作，結束後按 Enter 可再播一次。`--verify` 使用隱藏 SDL2 視窗，將同一組輸入以兩種畫面節奏重播，核對位置、HP、子彈和勝負。預期顯示 `replay_status=PASS`。單元測試另涵蓋對角移動、邊界、扣血、冷卻、平局、重開及跳過過期 tick。
