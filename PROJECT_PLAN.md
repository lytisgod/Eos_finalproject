# Dual Raspberry Pi UDP Multiplayer Game 專案規劃

**建議架構**　Host 主執行緒獨占遊戲狀態並負責 SDL2，另用一條 UDP 接收執行緒。Headless Client 以單一 `poll()` 迴圈讀取 evdev、定期發送輸入並處理回覆。Phase 6 驗收雙機 MVP，Phase 7 加入完整答題玩法，Phase 8 驗收重要事件可靠性，Phase 9 執行正式實驗。

## 1. 需求分析

| 狀態 | 內容 |
| --- | --- |
| 已確認的部署需求 | 兩台 Raspberry Pi 3 Model B 以 Ethernet IPv4 直連。Host 接唯一的 HDMI 螢幕，兩台各接一組 USB 鍵盤與滑鼠。兩人共用畫面，遊戲通訊只需兩板和直連網路，無 PC Server、Internet 或 Router 依賴。 |
| 已確認的技術與邊界 | C++17、CMake、POSIX UDP、Host SDL2 事件與渲染、Client Linux evdev、`std::thread` 與 `std::mutex`。Host 管理所有正式遊戲狀態。Raspberry Pi OS 以 64-bit 為目標，依型號核實支援。單元、整合及實機驗收皆須納入。 |
| 已確認的玩法 | 兩人同時 WASD 移動、獨立瞄準、左鍵射擊；子彈、碰撞、HP、傷害、死亡、勝負、開始與重開；限時答題與攻擊或護盾強化。畫面呈現雙方角色、準星及 HP，初期以幾何圖形為主。 |
| 已確認的研究需求 | 可切換三種 Queue 同步模式，比較 30／60／120 Hz 輸入、封包受損、遊戲迴圈與跨板效能。保留可重現工作負載、原始 CSV、重複試驗及圖表。兩台機器的 `steady_clock` 僅提供各自時間域內的時間差。 |
| 規劃假設，等待實機驗證 | 可用的 Ethernet 介面、SDL2 影像與相對滑鼠、headless evdev 權限及穩定供電。初值為邏輯 60 Hz、渲染上限 60 FPS、輸入預設 60 Hz、輸入失效 250 ms、Session 失效 2 s。所有初值需在 Phase 0 或對應功能階段檢核。 |
| 必須量測 | 兩台板的 Host 適任程度、各輸入頻率的尾端延遲與 CPU 成本、Queue 模式在不同負載下的排序、SDL present 的阻塞時間、可靠性與延遲的取捨。 |

Phase 0 先建立每台板的盤點表，包含型號與 revision、CPU／核心、架構、RAM、OS image 與核心版本、編譯器／CMake／SDL2 版本、Ethernet 介面與實際協商速率、USB／HDMI、顯示驅動、電源與散熱。先比較兩台的同版 C++ 短時工作負載及 SDL2 視窗／輸入 smoke test，暫定 Host，於 Phase 9 以實際雙機負載複驗。可用 `lscpu`、`uname -m`、`getconf LONG_BIT`、`/etc/os-release`、`free -h`、`ip link`、`ethtool`、`lsusb` 與 `sdl2-config --version` 留存資訊。3B 具備內建 100 Mb/s Ethernet 並支援 Raspberry Pi OS 64-bit，仍需檢查各自已安裝的 OS 與實際協商結果。 [Raspberry Pi 3B 規格](https://www.raspberrypi.com/products/raspberry-pi-3-model-b/) · [Raspberry Pi OS 相容型號](https://www.raspberrypi.com/software/operating-systems/)

## 2. 硬體連線

[兩台 Raspberry Pi 3B 的逐步直連指南](docs/architecture/ethernet-direct.md)

```mermaid
flowchart LR
    P1["P1 USB 鍵盤與滑鼠"] -->|"USB"| H["Raspberry Pi 1<br/>Host 與 Game Server<br/>192.168.77.2/30"]
    P2["P2 USB 鍵盤與滑鼠"] -->|"USB"| C["Raspberry Pi 2<br/>Headless Client，lyt<br/>192.168.77.1/30"]
    C <-->|"Ethernet 直連，UDP IPv4"| H
    H -->|"HDMI"| D["唯一螢幕<br/>P1 與 P2 共用"]
```

直連網段為 `192.168.77.0/30`。遊戲 Client `lyt`（`192.168.77.1`）將 UDP 封包送至 Host `192.168.77.2:47000`，埠號採規劃預設。直連介面只需同子網的 route，該 profile 的 gateway 與 DNS 留空。Phase 1 確認兩端的 link、介面址與 `ip route get <peer>`，再以綁定直連來源的雙向 ping 和 SSH 驗證，並確認重開機後靜態 profile 生效。Phase 2 驗證 UDP。持久設定依實際管理工具操作，使用 NetworkManager 的映像以 `nmcli` 管理。 [Raspberry Pi 網路設定文件](https://www.raspberrypi.com/documentation/computers/configuration.html) · [Raspberry Pi OS 網路遷移指南](https://pip-assets.raspberrypi.com/categories/1261-transitioning/documents/RP-006519-WP-1-Transitioning%20from%20Bullseye%20to%20Bookworm.pdf)

## 3. Host 與 Client 軟體架構

```mermaid
flowchart LR
    subgraph C["Client，單一 event loop"]
        EV["evdev 鍵盤與滑鼠"] --> CI["本機 InputState 與虛擬準星"]
        TIMER["timerfd"] --> NET["UDP sender、Session 與 ACK handler"]
        CI --> NET
    end

    subgraph H["Host"]
        subgraph RX["UDP receiver thread"]
            DEC["非阻塞 UDP 接收<br/>解碼、Session 與序號檢查"]
        end

        Q["Mutex inbox<br/>最新 snapshot 與有界事件 FIFO"]

        subgraph M["Main thread"]
            SDL["SDL2 本機輸入"] --> G["Fixed tick 與 GameState"]
            G --> R["SDL2 渲染與 HDMI"]
            G --> REP["事件處理結果"]
        end

        DEC --> Q
        Q --> G
        G -->|"短鎖發布狀態摘要"| Q
        Q -->|"Heartbeat 所需摘要"| DEC
    end

    NET -->|"snapshot、控制訊息與事件"| DEC
    DEC -->|"WELCOME 與 HEARTBEAT_REPLY"| NET
    REP -->|"非阻塞 ACK"| NET
```

**Host 主執行緒。** `SdlInput` 收 P1 事件，匯成共用的 `InputState` 與離散操作。失去視窗焦點時清除本機持續操作。以 SDL2 相對滑鼠模式管理 P1 準星，P2 準星來自 Client 的絕對目標。SDL2 事件及畫面輸出都留在主執行緒。 `GameSimulation` 是唯一可修改 `GameState` 的模組，透過唯讀狀態供 `SdlRenderer` 在同執行緒繪圖。記分、碰撞、冷卻及答題結果以 Host tick 為準。 [SDL2 事件](https://wiki.libsdl.org/SDL2/SDL_PollEvent) · [SDL2 渲染](https://wiki.libsdl.org/SDL2/SDL_RenderPresent) · [SDL2 相對滑鼠](https://wiki.libsdl.org/SDL2/SDL_SetRelativeMouseMode)

**Client 事件迴圈。** `EvdevInput` 每次讀取完整的 `struct input_event` 記錄。`EV_KEY` 值 1／0 更新下壓／釋放，忽略值 2 所造成的重複觸發。`EV_REL` 的 `REL_X`、`REL_Y` 在 `SYN_REPORT` 提交，累積並限住虛擬場地內的游標位置。收到 `SYN_DROPPED` 後丟棄至下一個 `SYN_REPORT`（含該筆），清除未完成的位移及邊緣事件，再以 `EVIOCGKEY` 恢復鍵鈕狀態。遺失的相對位移無法重建，等下一次移動修正。 [Linux input 介面](https://docs.kernel.org/5.18/input/input.html) · [Linux input event codes](https://cdn.kernel.org/doc/html/latest/input/event-codes.html)

Client 設定優先指定 `/dev/input/by-id/` 下的鍵鼠路徑，必要時指定 `by-path` 或掃描 `/dev/input/event*` 並以 `EVIOCGBIT` 檢查鍵鼠能力。若有多組候選，要求啟動設定明確選擇。遇到 `POLLHUP`、`POLLERR` 或拔除讀取錯誤，立即清掉該裝置的持續輸入並關閉 FD，每秒重掃一次。重開裝置時先同步鍵鈕狀態，已按住的鍵只恢復持續狀態，新按下才產生離散事件。使用僅授權所需裝置的服務帳號與 udev 規則或同等權限配置，驗收開機無登入時仍可存取。Headless 端的診斷模式只輸出遊戲控制狀態、設備上下線及計數。

Client 對鍵盤、滑鼠、UDP 與 `timerfd` 使用非阻塞 FD 和 `poll()`。每輪以有界批次處理可讀 FD，再處理發送與重傳的 deadline。定期輸入 timer 依單調時鐘排程，讀出多次到期時只發一次最新 snapshot，另計 missed send slots。幾個 FD 即可運作，若未來 FD 明顯增加再比較 `epoll()`。 [poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html) · [timerfd_create(2)](https://man7.org/linux/man-pages/man2/timerfd_create.2.html) · [epoll_wait(2)](https://man7.org/linux/man-pages/man2/epoll_wait.2.html)

## 4. 執行緒、所有權與同步

| 資源 | 使用方式 |
| --- | --- |
| SDL2、P1 input、`GameState`、事件執行結果 | Host 主執行緒獨占。Receiver 不接觸 GameState，Heartbeat 只讀主執行緒發布的固定大小摘要。 |
| UDP ingress、遠端 peer、Session 與 snapshot 序號 | Host receiver thread 管理。透過 inbox 將目前 Session epoch、最新可信 snapshot 及離散事件交給主執行緒。每個 tick 依擷取時的 epoch 取用。 |
| UDP FD | Host 物件持有，Receiver 負責接收與控制回覆，主執行緒於事件處理後非阻塞送 ACK。兩執行緒各有自己的封包緩衝區，FD 在 receiver join 後關閉。 |
| Client FD、鍵鼠狀態、Session 與待確認事件 | Client 單一迴圈持有，由 RAII 物件在退出時關閉。 |

Receiver 用 `poll()` 同時等待 UDP FD 與停止用的 `eventfd`，以有限收包批次避免 UDP 流量延誤停止。Host 離開時通知 `eventfd`，join receiver，釋放 socket 及 SDL 資源。C++17 以可 join 的 RAII 包裝確保錯誤路徑走相同清理順序。一般收發錯誤計數後回到迴圈，持續性 FD 錯誤以有界錯誤狀態通知主執行緒。 [eventfd(2)](https://man7.org/linux/man-pages/man2/eventfd.2.html)

### Queue 容量、超額與實驗介面

- 每個 Session 一個最新輸入欄位。收到更新且合法的 snapshot 即覆蓋，獨立記錄 coalescing 數量。主執行緒每 tick 讀一次；超時時清掉 WASD 與 held fire，最後準星可保留作畫面回饋。
- 離散事件用容量初值 64 的 FIFO，每 tick 最多處理擷取當下已排入的 64 筆。外加一組最多 64 筆的可重用本機批次容器供 Swap 模式。版本化 Session epoch 隨 snapshot 及每筆事件傳遞，換 Session 時清除舊的共享項目。Fine-grained 每次 pop 在鎖內確認 epoch 仍相同，發現變更就結束本批，避免提早取出新 Session 的事件。已擷取項目按該 tick 的 epoch 處理，變更最晚下一 tick 生效。Phase 6 以滿載及斷線測試驗證這個界線。
- FIFO 滿時保留已入列事件，拒絕新事件並增加 `event_queue_full`。Receiver 繼續收取狀態，未入列事件等待 Client 定時重傳，滿載期間無成功 ACK。Client 待送事件初值上限 16 筆、最多一筆 in flight，滿時明確回報輸入未提交。由收發端限速和有界緩衝提供 backpressure。
- 只有 Coarse 刻意在 Queue Mutex 內執行同一個事件 handler。封包傳送、記錄寫檔與渲染在鎖外。各模式按相同 FIFO 順序處理 tick 開頭已排入的筆數 `n`。A 處理 `n` 筆期間新進項目留給下個 tick，B 中 producer 等待解鎖，C 中新進項目寫入交換後的共享容器。

| 模式 | Consumer 鎖範圍 | 取捨與驗證方式 |
| --- | --- | --- |
| A Fine-grained，預設 | 短鎖擷取輸入與 `n`，每次 pop 再短暫加鎖，handler 在鎖外。 | 容易追蹤每筆行為，測量多次 lock/unlock 對 CPU 與 producer 等待的影響。 |
| B Coarse-grained | 擷取輸入後持有同一 mutex，依序執行整批 handler，再解鎖。 | 一次加鎖，producer 被同批處理成本阻擋，測試 p99 等待與 overflow 是否上升。 |
| C Queue Swap | 鎖內擷取輸入，將完整共享 FIFO 與空的本機容器交換，解鎖後處理。 | 一次短鎖，需管理與重用兩個有界容器。選擇可常數時間交換的容器，測量尾延遲及實際配置與 CPU 成本。 |

同一 API 與 handler 用於三個模式，避免因改變事件語意而誤判效能。以固定且未超載的重播驗收處理順序與結果一致，再以過載情境比較拒收率、鎖競爭與 Game Tick 影響。

## 5. UDP 協定草案 v1

每個 datagram 恰好一筆訊息。使用大端序與固定寬度的 unsigned 欄位，逐欄讀寫 byte buffer。最大 datagram 初值為 256 bytes，decoder 驗證完整 header、magic、version、方向、型別、精確長度、保留位元、欄位範圍，再檢查 peer 與 Session。接收可用 `recvmsg()` 偵測截斷並在實驗時取得 socket overflow 輔助資訊。Phase 2 以已知 byte vector、短封包、錯誤長度和未知 enum 測試 codec。 [udp(7)](https://man7.org/linux/man-pages/man7/udp.7.html) · [recvmsg(2)](https://man7.org/linux/man-pages/man2/recvmsg.2.html) · [socket(7)](https://man7.org/linux/man-pages/man7/socket.7.html)

| Offset | 欄位 | 大小 | 規則 |
| --- | --- | --- | --- |
| 0 | `magic` | u16 | `0x4450` |
| 2 | `version` | u8 | `1` |
| 3 | `type` | u8 | 見訊息表 |
| 4 | `payload_length` | u16 | 實際 datagram 長度減 40 |
| 6 | `reserved` | u16 | 0 |
| 8 | `session_id` | u64 | Host 配發；0 保留給 `HELLO` 與 Phase 2 診斷 |
| 16 | `sequence` | u64 | `INPUT_STATE` 與 `HEARTBEAT` 各有獨立序列，從 1 遞增；`HEARTBEAT_REPLY` 回送探測序號；其餘填 0 |
| 24 | `event_id` | u64 | 每 Session 從 1 遞增，`RELIABLE_EVENT` 和 `ACK` 使用；重傳保留原值；其餘填 0 |
| 32 | `timestamp_us` | u64 | 送方相對本機程式啟動的 monotonic 微秒；只做本機診斷與紀錄關聯 |

| Type | 方向 | Payload，依欄位順序 |
| --- | --- | --- |
| 1 `HELLO` | Client → Host | `client_nonce:u64`，8 bytes，非零 |
| 2 `WELCOME` | Host → Client | 回送 `client_nonce:u64`，8 bytes；非零 Session ID 放在 header |
| 3 `INPUT_STATE` | Client → Host | `buttons:u8, reserved:u8, aim_x:u16, aim_y:u16`，6 bytes。bit 0–3 依序為 W、A、S、D，bit 4 為 held fire，其餘與 reserved 填 0。兩軸分別以 0–65535 表示固定場地範圍，Host 用準星目標及玩家座標算方向。 |
| 4 `RELIABLE_EVENT` | Client → Host | `kind:u8, round_id:u64` 後接事件專屬資料。kind 1 `FIRE_ONCE` 接 `aim_x:u16, aim_y:u16`，共 13 bytes；kind 2 `ANSWER` 接 `question_id:u64, choice:u8`，共 18 bytes；kind 3 `START_RESTART` 共 9 bytes。 |
| 5 `ACK` | Host → Client | `status:u8`，1 byte。1 `APPLIED`、2 `REJECTED_CONTEXT`、3 `REJECTED_RULE`、4 `STALE_EVENT`。答錯且被記為有效作答仍是 `APPLIED`，答題結果顯示在 Host。 |
| 6 `HEARTBEAT` | Client → Host | 空 payload；header sequence 為探測 ID |
| 7 `HEARTBEAT_REPLY` | Host → Client | `round_id:u64, question_id:u64, stage:u8`，17 bytes。stage 1 lobby、2 playing、3 round over、4 match over。初始 lobby 的 round ID 為 0，無開放題目時 question ID 為 0。 |

`ANSWER` 的 choice 只允許 1–3，round ID 與 question ID 都須非零。`FIRE_ONCE` 的 round ID 須非零；`START_RESTART` 帶上 Client 最後確認的 round ID。事件另由 Host 檢核目前階段、回合、題目、冷卻或作答資格。計數器到達上限前重建 Session，Session 內使用嚴格遞增比較。

### Session、封包時效及可靠事件

1. Client 每 250 ms 以同一隨機非零 nonce 重送 `HELLO`。Host 只接受設定的直連 Client IPv4，將隨機非零 Session ID、來源 IP／UDP port 與 nonce 綁定。同一次 offer 回覆同一 `WELCOME`。Host 只保留一個有期限的 offer（初值 2 s），收到來自相同 endpoint 且帶該 ID 的合法 `HEARTBEAT` 或 `INPUT_STATE` 才啟用 Session。活躍 Session 可重回覆相同 endpoint 與 nonce 的 HELLO，其他握手等待 Session 失效。Client 只接受設定之 Host IP／port 的資料及 nonce 相符的 `WELCOME`，以符合新 Session 與在途 probe 的 `HEARTBEAT_REPLY` 確認連線，再送離散事件。握手嘗試逾 2 s 時換 nonce 並重設序列。
2. Client 週期發新 `INPUT_STATE`（預設 60 Hz），每次增加 snapshot sequence。Host 只接受嚴格較新的值，舊的、重複的只計數；遺失一包由下個 snapshot 修復。接收端以本機時間判斷自最後一筆有效新 snapshot 起是否達 250 ms，達標後於下一可執行 tick 清除持續操作。滑鼠座標採累積後的絕對值，下一次有效封包即可恢復完整瞄準資訊。
3. Client 每 250 ms 發新 heartbeat。Host 以最新合法的 heartbeat 或 snapshot 更新 Session 活性，Client 以最新且可配對的 heartbeat reply 更新活性。任一端逾 2 s 未見有效活性即退出該 Session，清除待處理的舊端點資料；Client 重新握手。Round ID 由 Host 進程遞增，換回合時清除舊回合的遊戲輸入邊緣及等待中的 Client 回合事件。Host 同時檢核 epoch 和事件上下文，防止舊操作套到新回合。Phase 2 另以顯式診斷模式允許 Session 0 傳輸測試，遊戲模式要求握手。
4. Phase 8 使用單筆 stop-and-wait。Client 每 100 ms 重送原 event ID 與 payload，單筆 in-flight 的本機期限初值 800 ms，玩家操作排隊也設 800 ms 上限並獨立記錄排隊失效。Host 主執行緒處理首次有效且較新的事件，記住最高已終結 ID 及其結果。相同 ID 重回既有 ACK，更舊 ID 回 `STALE_EVENT`。相同 ID 的變動 payload 只計數，不重新套用。ACK 在終結處理後於鎖外送出；滿載暫拒或送 ACK 失敗時，後續重傳有機會得到相同結果。
5. 重傳期限到而未見 ACK 時，Client 記錄「結果未知」並釋放 in-flight 欄位。先前 datagram 可能已在 Host 執行或仍在途；Host 仍依目前 Session、回合與題目有效窗裁決。此設計提供同一 Session 內至多一次套用與有期限的重試；新 Session 的舊事件不重播。主要代價是後續重要事件等待前一筆確認，Phase 8／9 量測排隊時間、逾時與錯誤；需要時再評估擴大 in-flight 視窗。

MVP 左鍵按住時依 Host 冷卻連射，放開由 snapshot 傳達。短於發送間隔的點擊可能未被取樣。Phase 8 增加單擊模式，每次 down edge 建立 `FIRE_ONCE`，同一場比賽兩端用同一模式，單擊模式的 held fire bit 為 0。兩種都由 Host 控制冷卻、HP 與命中。實驗 C 以相同的單擊事件時間表比較有重傳與只送一次，連發則用來測 snapshot 的復原能力。

## 6. Game Loop 與玩法

```mermaid
flowchart TD
    I["SDL2 事件與本機輸入"] --> A["累加 steady_clock 經過時間"]
    A --> T{"累積時間達固定 step？"}
    T -->|"是，且在補步上限內"| S["擷取遠端 snapshot 與批次"]
    S --> U["清除逾時輸入，裁決離散事件"]
    U --> P["更新移動、射擊、碰撞、HP 與回合"]
    P --> B["發布摘要，送出本批 ACK，扣除一個 step"]
    B --> T
    T -->|"否，或達補步上限"| M["計數並捨棄超過上限的整個 step"]
    M --> R["若到達 render deadline，繪圖與 present"]
    R --> W["等待下一個 tick 或 render deadline"]
    W --> I
```

- 以 `steady_clock` 與 accumulator 排定 60 Hz step，週期約 16.667 ms。以整數 tick 或商／餘數推導絕對 deadline，避免逐步截斷形成漂移。每個 step 以同一 `dt` 更新場地、彈速、射擊冷卻及 Buff，渲染到期時繪最新狀態。Phase 3 先直接繪圖，固定 60／30 FPS 重播同一 tick-indexed input，核對終態。若量測顯示視覺需要，再評估插值。
- 每 tick 先界定遠端批次與最新狀態，清理 stale input，處理開始與答題等離散操作，再移動玩家、生成子彈、移動與判定命中，最後計算雙方 HP 與勝負。同 tick 的傷害先彙整，雙方同時死亡時判平局。WASD 的相反方向抵消，對角移動正規化。用前後位置的線段與對手碰撞形狀測試命中，以覆蓋高速子彈跨過目標的案例。
- 每個外層 loop 最多補跑 4 個 tick，捨棄剩餘的整數 step 並保留未滿一個 step 的時間。捨棄數、deadline lateness 與補跑次數分開計數。嚴重過載時遊戲時間會落後真實時間，射擊、Buff 與題目倒數仍依已執行的 tick 推進。連線和輸入逾時用本機實際經過時間。
- 主執行緒以絕對 deadline 限制 render rate，無工作時 sleep 到下一個 tick 或畫面期限，持續擷取 SDL 事件。若啟用 vsync，量測 present 阻塞並記錄設定；優先降低渲染頻率或解析度以保護 tick。初期以同一解析度／顯示後端比較。固定 step 便於重播和測試碰撞；variable delta time 較省補跑邏輯，但長 frame 會放大每次積分位移與冷卻判定變異。以 30／60 FPS 與注入長 frame 的對照重播驗證差異。
- 最小對戰用 lobby、playing、round over，P1 Enter 開始或重開，顯示兩名玩家、獨立準星、HP 和勝負。Phase 7 加入 round win 記分與先得兩分的 match，平局不加分。重開時還原 HP、位置、子彈、冷卻與 Buff，並推進 round ID。
- EOS 搶答採用使用者提供的 10 題繁體中文題庫。Host 在對戰第 20、40、60、80 秒開題，並暫停倒數和遊戲狀態。玩家以 1、2、3 或各自準星點擊作答，Host 在短暫準備時間後只接受第一個有效答案。答對取得下一發攻擊強化或吸收一次命中的護盾。答錯直接扣答題玩家 10 HP，若扣至 0 HP 則立即結算，其餘情況續戰。P2 提交 round ID、question ID 及選項，Host 使用 heartbeat 回覆宣告題號。對戰滿 100 秒時以 HP 判勝負。

## 7. 候選架構比較

| 位置 | 候選 | 成本與適用條件 | 驗證 |
| --- | --- | --- | --- |
| Host | 單執行緒處理 SDL、模擬與非阻塞 UDP | 接線最少，Phase 5 可用於初次接通；present 或模擬過載會延後收包。 | 量測 present 增長時的應用層到達間隔、socket drop 和待處理事件。 |
| Host | 主執行緒 SDL 與 Game，另設 UDP receiver，推薦 | 讓接收能在主畫面阻塞時繼續，遊戲所有權仍單一；成本為跨執行緒傳遞、mutex 與 shutdown。 | Phase 6 驗收 thread lifecycle。Phase 9 對比 CPU、等待與 tick 消化速度。 |
| Host | SDL 主執行緒、獨立 Game thread、另設 UDP receiver | 可隔離 present 對遊戲的直接阻塞；需雙向輸入及 render snapshot，增加同步和至少一個交接點。 | 只在確認經過渲染調整後 present 仍使 tick lateness 過高時評估，對照相同場景下的尾端延遲。 |
| Client | A 單一 `poll()`／`timerfd` 迴圈，推薦 | 簡單、無共享輸入鎖。FD 服務需要有界批次，避免 mouse burst 阻塞 send deadline。 | 以 30／60／120 Hz、滑鼠 burst 和 USB 熱插拔驗證 CPU 與 input-to-send p95／p99。 |
| Client | B Input Thread 加 UDP Network Thread | 可讓核心分別處理兩條路徑；需共享狀態 mutex、離散事件交接、兩條喚醒及 join。喚醒、競爭成本可能抵消並行收益。 | 若 A 出現 timer slip，在相同 trace 下實驗性比較兩方案的發送節奏、CPU、context switches 與端到端代理指標。 |

## 8. 開發 Roadmap 與階段依賴

```mermaid
flowchart LR
    P0["0 硬體與建置"] --> P1["1 Ethernet"]
    P1 --> P2["2 Minimal UDP"]
    P2 --> P3["3 本機原型"]
    P3 --> P4["4 Headless Input"]
    P4 --> P5["5 雙機整合"]
    P5 --> P6["6 佇列與執行緒"]
    P6 --> P7["7 答題與回合"]
    P7 --> P8["8 Reliability"]
    P8 --> P9["9 OS 實驗"]
```

箭頭表示開發與驗收順序。Phase 3 的本機遊戲可獨立執行，Phase 4 的 evdev 診斷也可獨立執行；Phase 5 才匯合 Phase 2–4 的成果。每個階段保留建置方式、測試輸入、輸出及通過結果，待該階段驗收通過再進下一階段。

這次依使用者指定，先在 Phase 5 的主執行緒收包架構上交付 Phase 7 的 EOS 搶答。Phase 6 的接收執行緒與佇列比較之後再進行。

| Phase | 可執行成果 | 驗收條件 |
| --- | --- | --- |
| 0 硬體與 Repo | 建立 Git、CMake、硬體盤點、C++17 smoke target 和 SDL2 smoke target。 | 兩台 Pi 編譯執行基本 target，確認實際 OS 架構。候選 Host 驗證 HDMI、SDL2 視窗及滑鼠鍵盤，記錄初測結果。 |
| 1 Ethernet | 兩端直連靜態 IPv4 設定與診斷紀錄。 | 確認 link、route、重開機持久性、雙向 ping 與 SSH；離線直連重測。SSH 可於測試時暫停以減少背景流量。 |
| 2 Minimal UDP | C++ 診斷 sender、receiver 和封包 codec。 | loopback 與兩台實機均可核對送收序號。錯誤長度和型別被拒，統計可顯示重複、亂序、間隔及收發錯誤。 |
| 3 本機原型 | SDL2 視窗、P1 實際輸入及可重播 P2 模擬輸入。 | 共用畫面可看到雙方移動、準星、子彈、HP 及勝負。相同 tick trace 在 rendering 30／60 FPS 的遊戲終態一致。 |
| 4 Headless Input | 讀取 evdev 鍵鼠的 Client 診斷模式。 | 無顯示器、無桌面登入可讀指定鍵鼠；實測按下／放開及熱插拔，單元或事件錄製測試覆蓋 `SYN_DROPPED`。 |
| 5 雙機整合 | 基本 Session、最新 snapshot、Player 2 遠端控制，Host 暫可在主迴圈非阻塞收包。 | 兩組鍵鼠在單一螢幕對戰。實測拔線、遠端按住後斷線、復線與 Client 重啟，確認持續操作按逾時規則停止且可重新連線。 |
| 6 Queue 與 Thread | Receiver thread、有界 inbox、A／B／C 同步切換及 clean shutdown。 | 壓力測試涵蓋拒收、coalescing 及 shutdown。可用支援 TSan 的開發機驗證併發路徑，然後雙機至少 30 分鐘操作／重播，核對程序存活、佇列有界且可退出。 |
| 7 進階玩法 | 10 題 EOS 共用答題 UI、搶答暫停、100 秒對戰時限、答對獎勵與答錯扣 10 HP。先以單次 UDP 提交和 Host 規則檢查接通 P2。 | 兩端可搶答，Host 只接受第一份有效答案。驗證暫停期間的倒數和 tick、錯誤題號、重答、扣血與 100 秒結算。 |
| 8 Reliability | ACK、event ID、重傳、去重、遠端開始／重開及單擊模式。 | deterministic loss injector 依序丟首次事件／首次 ACK，再注入重複、亂序及舊 Session 封包。核對事件至多套用一次、ACK 可回復、重傳期限可終止。雙機用 netem 複驗。 |
| 9 OS 實驗 | 可重播的 C++ benchmark sender、各實驗 runner、原始 CSV 與分析圖。 | 依第 11 節完成可行條件的重複試驗、保存環境與參數，重跑同一 trace 可核對計數，報告差異與限制。 |

## 9. 專案目錄與模組責任

使用工作區作為未來 repo 根目錄。建議結構保留共用 codec／input、Host 模擬與平台轉接層；各目錄隨 Phase 建立。

```text
dual-rpi-game/
├── CMakeLists.txt                C++17、target 邊界、Threads、CTest
├── README.md                     建置、直連、操作及診斷入口
├── PROJECT_PLAN.md                本規劃
├── docs/
│   ├── architecture/             硬體盤點、擁有權、執行流程
│   ├── protocol/                 wire schema、狀態轉換、測試向量
│   └── experiments/              實驗 runbook、結果與限制
├── common/
│   ├── protocol/                 PacketHeader、PacketType、encode／decode
│   ├── input/                    InputState、AimTarget、Action
│   ├── game/                     GameSimulation、GameState、GameConfig
│   └── utility/                  UniqueFd、共用診斷型別
├── host/
│   ├── app/                      HostApp、固定 tick 排程及本機操作
│   ├── network/                  UdpReceiver、Session、RemoteInbox、ACK 發送
│   └── rendering/                SdlInput、SdlRenderer
├── client/
│   ├── input/                    EvdevInput、鍵鼠辨識及重新開啟
│   └── network/                  ClientApp、ClientSession、PendingEvent
├── tests/
│   ├── unit/                     codec、input、physics、timing、queue、reliability
│   └── integration/              UDP loopback、重播、丟包及關閉
├── benchmarks/                   C++ 負載產生、run config、CSV 格式
├── scripts/                      實驗操作與選用的 Python CSV 分析
└── assets/                       依玩法需要加入題庫與字型
```

CMake 讓兩端共用 `protocol`、`input` 及 Linux FD 工具。Host 與測試連結純 C++ `game`，其介面只吃輸入與操作型別，依賴方向保持由應用到共用程式。Codec 自己依賴固定寬度型別；遊戲邏輯、SDL2 與 evdev 不進入 codec。提供可分開開關的 Host／Client target，使 headless Pi 建 Client 時不用安裝 SDL2。單獨 CTest 可跑 codec、固定 tick replay、冷卻、碰撞、答題、queue，以及注入時間的 Session 和重傳測試。

## 10. MVP Definition

完成 Phase 6 即達 MVP。使用兩台實體 Pi、兩組鍵鼠及一個 HDMI 螢幕，兩位玩家可同時移動、各自瞄準、按住射擊。可看到雙方 HP、死亡和勝負，並透過 Host 操作開始與重開。以 60 Hz 邏輯為初始設定，Client 週期傳送含序號的輸入，Host 驗證遠端 peer、清除逾時輸入、限制 Queue 容量並可安全結束。至少完成一場雙人對戰、重開、遠端斷線／復線及持續壓力驗收。Phase 7 帶入完整答題與回合功能，Phase 8 達成重要事件可靠性，Phase 9 形成 OS 課程實驗成果。

## 11. Performance Evaluation Plan

### 試驗方法與原始資料

- 以 C++ sender 依種子與時間表重播含 idle、WASD 變換、滑鼠 burst、按住／單擊射擊及離散事件的 trace。遊戲結束後的行為及重開同樣要可重播。固定 build 類型、commit、seed、地圖、起始狀態、場景與設定；保存設定差異。正式實驗使用 Release；TSan、功能測試及 trace 診斷另跑。
- 每個條件先 pilot 驗證飽和點、資料量與量測開銷，再固定條件與門檻。預設每次暖機 15 s、量測 120 s、至少 5 次獨立執行。以配對 seed 及分區隨機化順序執行對照，依相同條件重置 session 與場景，讓待確認事件與網路尾包在明訂的 drain window 內結案。灌入與送達可依 ID 對帳。尾端事件樣本不足時延長固定的重播時長並保留樣本數。
- 每 run 保存板型、OS／kernel、編譯器／SDL2、Governor、溫度與降頻、供電、顯示後端／解析度／vsync、網路介面與鏈路速率、qdisc、程序 CPU 設定及背景服務。保持同組比較的選項一致，避免 SSH／大量寫檔干擾。量測事件存於預先限制容量的緩衝，離開關鍵路徑後輸出，記錄 instrumentation drops，並與診斷關閉的短跑對照。
- 以 run 為重複試驗單位。每 run 報告樣本量、P50／P95／P99、CPU、錯誤與事件率；跨 run 報告中位數、IQR 與個別點。對照可報配對差值與其分布，樣本充分時加上以 run 為單位的信賴區間。保留試驗順序、異常與排除理由。可用 Python 繪 ECDF、箱型圖、時間序列及吞吐量曲線。

| CSV | 核心欄位 |
| --- | --- |
| `runs.csv` | run_id、experiment、commit、seed、role、board、mode、target_hz、duration_s、workload、version、溫度與顯示／連線設定索引 |
| `packets.csv` | run_id、role、session_id、direction、kind、seq、event_id、attempt、local_timestamp_ns、stage、result |
| `events.csv` | run_id、session_id、event_id、event_kind、producer_before_lock_ns、enqueued_ns、handler_start_ns、handler_end_ns、apply_tick、outcome |
| `locks.csv` | run_id、thread、operation、batch_size、before_lock_ns、acquired_ns、before_unlock_ns |
| `ticks_frames.csv` | run_id、tick_slot 或 frame_index、scheduled_ns、start_ns、end_ns、present_ns、catchup、skipped_tick_slots |
| `counters.csv` | run_id、role、interval_ms、process_cpu_ns、receiver_cpu_ns、system_cpu、queue_depth、coalesced、queue_full、rx_overflow、tx_errors、disconnects、temperature |

所有時間欄位附上來源角色及本機單調時間域。CPU 百分比以 CPU time 除以同一量測窗的 elapsed time；100% 代表占用一顆核心，另報整板負載。實驗圖表標出是否含 SDL、在哪台 Pi 執行、實際送達速率及採樣數。

### 指標定義

| 指標 | 定義 |
| --- | --- |
| Mutex wait、lock hold | call lock 前至成功持鎖，及成功持鎖至呼叫 unlock 前。分 producer／consumer 和操作或批次統計。 |
| Queue waiting、event processing | 成功入列至 handler 開始，以及 handler 開始至結束，皆為 Host 本機時間。另記從 producer 嘗試入列至實際套用的時間，讓 B 模式阻塞在 Queue 外的成本也能比較。 |
| Event age、input responsiveness | Host 收取至 tick 套用，以及 Client 讀取輸入至發出，各自量測。以 trace transition 關聯事件，未上屏或被 coalesced 的 transition 單獨計數。若要評估真人操作至畫面變化的完整時間，可用同鏡頭拍觸發與 HDMI 反應，報影格量化誤差。 |
| Packet rate、UDP loss | 同一 run／Session 的發送成功序號集合，扣除 drain 後 Host 實際收到的唯一序號，分母為發送成功數。接收序號在應用層 stale filter 前計入，可區分亂序補到、重複、socket overflow、應用拒絕、Queue coalescing 和 Client skipped slots。UDP `sendto()` 成功只代表本機送交核心，無法單憑應用計數定位缺失發生在哪一層。 |
| RTT、可靠性開銷 | Client 以同一 clock 量 heartbeat 發送至相對應回覆，也量事件首次傳送至終結 ACK。回覆測到的 RTT 包含端點受理時間；事件 ACK 還可能包含等 tick 與重傳。記錄每筆嘗試數、重複、未知結案、唯一套用、額外 datagrams／bytes，並分別呈現成功事件延遲和端到端成功率。 |
| Tick duration、jitter、missed tick、frame time | tick duration 為開始至結束；lateness 為實際開始減預定 slot，jitter 用相鄰啟動間隔偏離 16.667 ms，catch-up 與跳 slot 分組統計。missed tick 為丟棄 slot，另報期限晚到及執行超過 step 兩種 overrun。frame time 用相鄰 present 完成時間，另記 render CPU 時間和 present 呼叫耗時。 |

### A–E 實驗矩陣

| 實驗 | 操弄與控制 | 判讀 |
| --- | --- | --- |
| A Queue Synchronization | 先以共用 inbox 的獨立 benchmark 重播每 tick 固定批次與 burst，再做雙機整合對照。對每種鎖模式使用同一事件時程、容量、種子、handler 及每筆工作量。pilot 後固定低／接近飽和兩檔負載，輪替模式。 | 同一正常負載核對事件數、FIFO 順序與結果。比較 wait／hold、queue waiting、event processing、尾端延遲、accepted／applied events/s、CPU 及拒收率。 |
| B UDP Input Rate | 30／60／120 Hz，固定 tick、render、Queue 模式與 seed，重播同一連續控制軌跡。記錄發送 timer slip 和合併項目。 | 比較實際 packet rate、收包缺失、receiver CPU、Client 輸入至發送時間、Host 收包至套用時間、tick overrun 與輸入變化被看見的比例。判斷增頻是否縮短等待或提高輸入重現度。 |
| C Packet Loss | 基準 0%、1%、5%、10% loss；另設延遲 20 ms 加 5 ms jitter、含 delay 的 10% reorder，以及雙向 5% loss 的 ACK 情境。用各 Pi 的專用 Ethernet egress 控制資料與回覆方向，保存 `tc -s qdisc`、版本、方向及參數；可設 seed 時記錄 seed，功能驗收另用 deterministic fault schedule。 | 相同腳本比單發與 ACK 重傳，分辨觸發、規則拒絕、入列、套用、確認。報唯一套用率、重複套用數、結果未知率、延遲分布。以固定 WASD／hold trace 檢查丟包期間的位移、釋放反應與 blackout timeout。 |
| D Game Loop Stability | 比較 idle、固定高彈量、網路 burst 及組合壓力；固定場景、解析度與種子，分組比較 30／60 FPS。可另設單一受控長 frame 蒐集補步行為。 | 比較 tick duration、lateness、jitter、missed slots、FPS、frame time、present time、CPU 與溫度。檢查 30／60 FPS 的 tick-indexed trace 是否形成相同結果。 |
| E 兩台 3B 角色互換 | 同一軟體版本和 trace，讓兩台同型號 3B 輪流做 Host，將同一 HDMI 螢幕與設定移給當次 Host。固定電源／散熱條件或記錄差異，另跑各板同一 host-only 固定模擬 trace 並記錄 client-only 發送負載。 | 比較每角色 CPU、FPS、tick 穩定性、尾端延遲與掉包。結論適用於兩台 3B 的角色與實體設備差異。跨型號比較仍需另一型號的資料。 |

netem 規則於專用連線施加，run 結束回復基準並保存統計。相同 seed 有助重跑；啟用重傳會改變封包時序與數量，netem 的隨機決策可能落到不同的 datagram。對照指定事件應用程式的 deterministic fault schedule 可直接驗證相同情境。 [tc-netem(8)](https://man7.org/linux/man-pages/man8/tc-netem.8.html)

實驗 A 的 pilot 可從每 tick 一筆常態事件及每 8 個 tick 集中送 32 筆的 burst 起步，用絕對時間排程並由 ID 核對，不隨各模式消化速度調整送出時程。實驗 B–E 共用的正常負載可用 10 秒循環，包含 2 秒 idle、4 秒方向切換、2 秒準星掃動與 2 秒射擊，另存射擊及離散事件的時間點與初始 seed。正式試驗前把各條件採用的 trace 與負載參數固定成檔案。

跨板因果鏈用 Session、sequence 或 event ID 關聯。事件等待、RTT 和模擬耗時可用各自本機時鐘量測。若研究另需單向延遲，先建立時鐘同步／外部共同時間基準並報告其不確定度。

## 12. Risk Assessment

| 風險 | 影響 | 緩解與驗證 |
| --- | --- | --- |
| 板子 revision、OS 架構、Ethernet 或 SDL2 backend 待驗證 | 阻礙建置、連線或顯示 | Phase 0 確認 board revision、OS、link、SDL renderer、畫面與相對滑鼠。相對模式不可用時，評估在視窗內用 SDL 絕對滑鼠映射 P1 準星。 |
| evdev 權限、USB 重新編號、設備拔除或 `SYN_DROPPED` | Headless 輸入消失或卡鍵 | 穩定裝置選擇及限縮讀取權限。驗證無登入開機、鍵按住拔除、重插及事件同步恢復。 |
| 網路抖動、切換網線與舊封包 | 卡移動、遲到操作或 Session 錯配 | 最新 snapshot、接收端 stale timeout、固定 peer 與 Session epoch。Phase 5／8 用實體拔線、舊封包重播與雙向受損驗證。 |
| 事件重試、過期及 ACK 遺失 | 重複套用、事件結果未知或隔回合誤用 | 用單調 ID、Host 終結紀錄與 round／question context。以已套用後丟 ACK、持續拒收入列及過期答題驗證。 |
| Queue contention、長 frame 或突發負載 | 掉 tick、延遲增加或容量耗盡 | 限制容量、補步上限及子彈生命週期，調整渲染預算。記錄 producer wait、queue overflow、present time 並用等負載比較三模式。 |
| Mermaid／玩法文件與實作規格漂移 | 階段驗收和實驗資料無法互相解釋 | 以 wire test vectors、tick replay、相同的事件紀錄欄位對應文件與測試。各 Phase 留下實際使用的參數和版本。 |
| 溫度、降頻、螢幕設定與個別板況差異 | 兩板比較結果混雜 | 規範暖機、設定與試驗順序，記錄狀態並完成角色互換或明確註記無法互換的範圍。 |
| 量測本身消耗 CPU 或跨時鐘誤判 | 推論偏差 | 限制熱路徑記錄負擔，比較開關 instrumentation，使用本機延遲、RTT 及可核對的計數。 |
