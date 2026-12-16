# Dual Raspberry Pi UDP Multiplayer Game

[完整架構與 Phase 0–9 驗收計畫](PROJECT_PLAN.md)
· [兩台 Raspberry Pi 3B 的 Ethernet 直連步驟](docs/architecture/ethernet-direct.md)

目前提供 C++17 診斷程式、直連驗收、UDP 收發、SDL2 本機對戰、headless evdev 診斷與 Phase 5 雙機對戰。雙機直連使用 Host `192.168.77.2` 和 Client `192.168.77.1`。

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
sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-mixer-dev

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

在 Host 專案目錄建置。Host 需要 `libsdl2-dev`、`libsdl2-image-dev`（2.6 以上）與 `libsdl2-mixer-dev`。在電腦上也能執行本機模式，由程式模擬第二位玩家。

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
| 左鍵 | 射擊，按住時每 1.5 秒發射一發 |
| Esc | 離開 |

畫面顯示雙方 HP、各自準星與沿飛行方向的長條子彈。橘色 P2 的移動、準星和射擊由固定 tick 序列控制。雙方起始血量各為 9 HP。一般子彈命中對手時扣 1 HP，同一 tick 的雙方擊倒會判平局。遊戲更新固定為 60 Hz，`--fps 30` 和 `--fps 60` 調整畫面更新上限。P1 優先使用相對滑鼠模式，SDL 不支援時會使用視窗內的絕對座標。 [SDL2 相對滑鼠](https://wiki.libsdl.org/SDL2/SDL_SetRelativeMouseMode)

```bash
./build-phase3/phase3_game --demo --fps 30
./build-phase3/phase3_game --verify
```

`--demo` 自動重播兩位玩家的操作，結束後按 Enter 可再播一次。`--verify` 使用隱藏 SDL2 視窗，將同一組輸入以兩種畫面節奏重播，核對位置、HP、子彈和勝負。預期顯示 `replay_status=PASS`。單元測試另涵蓋對角移動、邊界、扣血、冷卻、平局、重開及跳過過期 tick。

P1 與 P2 使用 `pro_p1.gif` 和 `pro_p2.gif`。有勝負時，左半邊對應 P1，右半邊對應 P2，各自顯示 `winner.gif` 或 `loser.gif`。每局結算時播放一次 `result_music.mp3`，按 Enter 重開時停止。CMake 會把素材複製到執行檔旁的 `assets/`，移動執行檔時請一起帶上該資料夾。

對戰場地使用 `arena_background.png`，兩位玩家的 `gum.jpg` 槍口會隨射擊方向轉動。從開局到結算前，`bgm.ogg` 持續循環播放。進入結算時切換到 `result_music.mp3`。

## Phase 4 Client 鍵鼠診斷

在 **Client `192.168.77.1`** 的專案目錄編譯。也可以從 Host 登入 Client 執行，鍵盤和滑鼠要接在 Client 的 USB 埠。

```bash
cmake -S . -B build-phase4 -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=OFF
cmake --build build-phase4 --parallel 2
(cd build-phase4 && ctest --output-on-failure -R '^phase4_')
```

如果 Client 只有 C++ 編譯器，可以直接建置。

```bash
mkdir -p build-phase4
c++ -std=c++17 -O2 -I. client/input/evdev_state.cpp client/input/evdev_devices.cpp client/input/evdev_probe.cpp -o build-phase4/evdev_probe
```

先列出裝置。若顯示 `Permission denied`，可用 `sudo ./build-phase4/evdev_probe --list` 查看能力與路徑，再以相同權限做短時診斷。常駐部署時應只授權服務帳號讀取指定鍵鼠的 event 裝置。

```bash
./build-phase4/evdev_probe --list
```

從輸出選 `keyboard=1` 和 `mouse=1` 的裝置，優先用 `/dev/input/by-id/`，其次用 `by-path`。兩個路徑替換成剛列出的值。

```bash
keyboard=/dev/input/by-id/你的-event-kbd
mouse=/dev/input/by-id/你的-event-mouse
env -u DISPLAY -u WAYLAND_DISPLAY ./build-phase4/evdev_probe \
  --keyboard "$keyboard" --mouse "$mouse" --seconds 30
```

- 按住並放開 **W**，確認 `buttons` 的 1 位元設起並清除；A、S、D 對應 2、4、8，左鍵對應 16。
- 移動滑鼠，確認 `aim_x` 和 `aim_y` 變動，值域為 0–65535。
- 按住鍵或左鍵時拔掉對應裝置，再插回原本 USB 埠。應看到 `status=offline`、該裝置的按住狀態清除，接回後顯示 `status=online`。

未指定路徑時會自動挑選唯一相容裝置，有多個匹配就會要求明確指定。裝置掉線後每秒重試。固定的 `eventN` 路徑適合短測，USB 拔插後若裝置號碼改變，可改用穩定別名。收到 `SYN_DROPPED` 時會清除受影響的按住狀態，丟棄到下一個 `SYN_REPORT`，再向核心查詢目前鍵鈕狀態。診斷程式只輸出遊戲輸入、裝置狀態與計數。 [Linux evdev 事件與同步規格](https://docs.kernel.org/input/event-codes.html)

## Phase 5 雙機 UDP 對戰

更新兩台的專案原始碼。在 **Host**（`192.168.77.2`）建置後，從接 HDMI 的桌面終端機啟動。

```bash
cmake -S . -B build-phase5 -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-phase5 --parallel 2
(cd build-phase5 && ctest --output-on-failure -R '^phase5_')
./build-phase5/phase3_game --listen 192.168.77.2 192.168.77.1 47000
```

在 **Client**（`192.168.77.1`）建置並啟動，裝置路徑換成自己的 `evdev_probe --list` 結果。

```bash
cmake -S . -B build-phase5 -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=OFF
cmake --build build-phase5 --parallel 2 --target phase5_client
./build-phase5/phase5_client 192.168.77.1 192.168.77.2 47000 \
  --keyboard /dev/input/by-id/usb-CX_2.4G_Wireless_Receiver-event-kbd \
  --mouse /dev/input/by-id/usb-Logitech_USB_Receiver-if02-event-mouse
```

如果 Client 只有 C++17 編譯器，可直接建置發送端，再用上一段的方式啟動。

```bash
mkdir -p build-phase5
c++ -std=c++17 -O2 -I. common/protocol/input_packet.cpp common/protocol/session_transport.cpp \
  client/input/evdev_state.cpp client/input/evdev_devices.cpp client/input/evdev_input.cpp \
  client/network/phase5_client.cpp -o build-phase5/phase5_client
```

Host 畫面出現 `P2 LIVE` 後按 **Enter**。兩人各用自己的 WASD、滑鼠和左鍵，在 Host 畫面看對戰。P2 的絕對準星與按鍵狀態以 60 Hz 送入。Host 約 250 ms 收不到新的有效輸入時會保留最後準星並停止移動與射擊。Session 約 2 秒未收到有效活性訊息後過期。接回網路或重啟 Client 時會自動重新握手。

要自動驗收，可在 Host 加 `--auto-start --seconds 15`，Client 改用 `--scripted --seconds 10` 取代裝置參數。Host 會在收到 P2 輸入後開始對戰，並在終端機輸出連線、輸入過期、勝負與計數。程式在普通未指定 `--listen` 時仍可跑 Phase 3 本機原型。 [Session 與封包規格](PROJECT_PLAN.md#5-udp-協定草案-v1)

## 雙執行緒 Server

在接 HDMI 的 Host 額外建置 `threaded_server`。Client 沿用上一節的 `phase5_client` 指令。

```bash
cmake -S . -B build-threaded -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_THREADED_SERVER=ON
cmake --build build-threaded --parallel 2
./build-threaded/threaded_server --listen 192.168.77.2 192.168.77.1 47000
```

遊戲執行緒接收 UDP 輸入、更新遊戲，並發布帶有遞增 `tickId` 的快照。主執行緒負責 SDL 輸入與繪圖，透過同一個 mailbox 傳回 P1 操作。快照只保留最新一份。顯示跟不上時，遊戲可繼續更新，舊快照會被覆蓋。

可用以下指令在 Host 本機測試雙執行緒的 CPU 負載。`--game-cpu 1 --display-cpu 2` 可指定 CPU。結束時會輸出遊戲 tick、顯示幀數及快照覆蓋次數。使用 `(cd build-threaded && ctest --output-on-failure -R threaded)` 執行雙執行緒的自動測試。

```bash
./build-threaded/threaded_server --demo --seconds 5 --game-work-ms 50 --display-work-ms 50
```

## EOS 雙人搶答

用上節的 Host 與 Client 指令啟動兩人對戰。更新程式後，兩端都要重新建置。Host 畫面有雙方答對數和剩餘時間。

- 每場最多 **100 秒對戰時間**，第 **20、40、60、80 秒**出題。出題時倒數、移動、子彈與冷卻一起暫停，直到有人作答。
- 題目與三個選項顯示在共用螢幕。顯示「準備搶答」2 秒後，兩人可用各自鍵盤的 **1、2、3**（也支援數字鍵盤），或以自己的準星點擊選項。
- Host 只採計第一個有效答案。答對可獲得一次攻擊強化（下一發命中扣 2 HP）或一次護盾。答錯會顯示正解並立即扣該玩家 **1 HP**，護盾無法抵銷。扣至 0 HP 就結束該場。
- 滿 100 秒時由 HP 較高者獲勝，HP 相同為平局。10 題依序輪替，下一場會從題庫上一次的位置繼續。

題目文字在 `common/game/quiz.hpp`。中文字形已內嵌，Host 使用現有 SDL2 即可顯示。修改題庫或搶答 UI 的字串後，可用 `scripts/generate_quiz_glyphs.py` 重建字形表。 [字型授權](docs/assets/noto-cjk-OFL.txt)

## Host 七段顯示器

兩顆裸式、單位數的共陰極七段顯示器都接 Host Pi 3B。第一顆顯示 P1 血量，第二顆顯示 P2 血量。下表的實體腳位指 Host 40-pin 排針，A 到 G 指顯示器的段名。顯示器本身的腳號依料號的腳位圖確認。 [Raspberry Pi GPIO 腳位與電氣規格](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html#gpio)

| 段 | P1 BCM GPIO | P1 實體腳位 | P2 BCM GPIO | P2 實體腳位 |
| --- | ---: | ---: | ---: | ---: |
| A | 18 | 12 | 5 | 29 |
| B | 17 | 11 | 6 | 31 |
| C | 27 | 13 | 12 | 32 |
| D | 22 | 15 | 13 | 33 |
| E | 23 | 16 | 16 | 36 |
| F | 24 | 18 | 20 | 38 |
| G | 25 | 22 | 26 | 37 |

先關機並拔掉電源再接線。兩顆顯示器的 COM 接 GND，第二顆可用實體腳 **39**。A 到 G 每段各串 **一顆 1 kΩ 電阻**再接 GPIO，DP 留空。GPIO 使用 **3.3 V**，請勿接入 5 V。 [Raspberry Pi GPIO 電氣規格](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html#gpio)

在同步新版的 Host 專案根目錄執行。模組需要與 `uname -r` 相符的核心建置目錄。若舊版七段顯示模組還在使用，先退出使用它的程式並卸載舊模組。

```bash
make -C "/lib/modules/$(uname -r)/build" M="$PWD" modules &&
sudo insmod ./sevenseg.ko &&
sudo chgrp "$(id -gn)" /dev/sevenseg /dev/sevenseg2
```

先讓第一顆顯示 8、第二顆顯示 3，檢查段線是否接對。可以再交換數字驗證兩個裝置可獨立更新。

```bash
printf '8' > /dev/sevenseg
printf '3' > /dev/sevenseg2
```

重新建置並開啟 Host 的顯示功能。

```bash
cmake --build build --parallel 2 --target phase3_game &&
./build/phase3_game --listen 192.168.77.2 192.168.77.1 47000 --sevenseg
```

開局顯示 `9`，子彈命中或答錯時更新對應玩家，扣至 0 HP 顯示 `0`，下一局恢復 `9`。P2 使用原本的 Client 啟動指令。

## Host 搶答蜂鳴器

| 玩家 | BCM GPIO | Host 實體腳位 | 裝置 |
| --- | ---: | ---: | --- |
| P1 | 19 | 35 | `/dev/buzzer` |
| P2 | 21 | 40 | `/dev/buzzer2` |
| 共地 | GND | 34 | |

驅動在高電位時啟動蜂鳴器，適用於高電位觸發的有源蜂鳴器或對應的驅動電路。GPIO 是 3.3 V 控制訊號。蜂鳴器的供電依額定電壓及電流，兩腳裸蜂鳴器使用合適的電晶體或 MOSFET 驅動。 [Raspberry Pi GPIO 腳位與電氣規格](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html#40-pin-gpio-header)

同步新版原始碼，使用與 Host 正在執行的核心相符的建置目錄編譯 `buzzer.ko`。在 PC 上，可使用本專案現有的 ARM64 核心建置目錄（對應 `6.1.93-v8+`）。 [Linux 核心模組建置文件](https://docs.kernel.org/kbuild/modules.html)

```bash
make -C ~/linux-rpi-6.1-gpio M="$PWD" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- buzzer.ko
```

將 `buzzer.ko` 放到 Host 專案目錄。載入後用 `b` 各測一聲，脈衝約 120 ms 並由核心自動關閉。

```bash
cd ~/Eos_finalproject
sudo insmod ./buzzer.ko &&
sudo chgrp "$(id -gn)" /dev/buzzer /dev/buzzer2 &&
printf 'b' > /dev/buzzer &&
sleep 1 &&
printf 'b' > /dev/buzzer2
```

Host 使用新版 `phase3_game` 並加上 `--buzzer`。七段顯示器可以同時啟用。

```bash
./build/phase3_game --listen 192.168.77.2 192.168.77.1 47000 --sevenseg --buzzer
```

Host 只對該題第一個有效且正確的答案觸發一聲，聲音從作答玩家的蜂鳴器發出。
