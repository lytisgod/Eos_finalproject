# EOS Final Project 簡報完整講稿

> 對應簡報：`docs/EOS_Final_Project_Presentation.pptx`（共 12 頁，預估口頭報告時間約 10–11 分鐘；每頁講稿亦已同步內嵌於 PowerPoint 的「備忘稿 / Speaker Notes」中）

---

【Slide 1 講稿｜開場（約 30 秒）】
各位老師、同學大家好，今天我們要介紹的 EOS 期末專題是「雙機 Raspberry Pi 即時對戰與搶答系統」。
這個系統使用兩台 Raspberry Pi 3B 透過乙太網路線直連，結合了 C++17 即時遊戲模擬、UDP 自訂協定、Linux evdev 鍵鼠擷取、SDL2 畫面與音效輸出，以及我們自寫的兩個 Linux Kernel GPIO 驅動程式。
除了原本的單執行緒架構 phase3_game 之外，我們也進一步實作了雙執行緒解耦版本 threaded_server，透過 Mailbox、Mutex 與 Condition Variable 將遊戲邏輯與畫面渲染分離。接下來我會從系統架構、執行緒設計、OS 機制、封包協定、核心驅動到實測驗證，依序為大家說明。

---

【Slide 2 講稿｜系統總覽（約 1 分鐘）】
首先來看系統的核心設計理念。我們採用的是「Host 權威架構」，也就是所有的遊戲狀態、物理碰撞、血量與搶答裁判，統一由 Host 這台 Raspberry Pi 負責計算。
兩台 Raspberry Pi 3B 之間不經由路由器，而是直接用一條 RJ45 乙太網路線直連，設定 /30 的固定 IP：Host 是 192.168.77.2，Client 是 192.168.77.1，確保最低延遲且離線也能運作。
在角色分工上，Client Pi 是無螢幕的 Headless 裝置，只負責透過 Linux evdev 讀取 P2 的 USB 鍵鼠，並以 60 Hz 透過 UDP 送給 Host；Host Pi 則接收 P1 本機鍵鼠與 P2 遠端封包，跑 60 Hz 固定步長模擬，把畫面與背景音樂透過 SDL2 輸出到 HDMI，同時透過我們寫的核心驅動控制外接硬體。
遊戲玩法結合了雙人射擊與 EOS 搶答：雙方起始 9 HP，場地有可擋子彈的障礙物，每場限時 100 秒，會在第 20、40、60、80 秒暫停對戰並跳出 EOS 課程題目，兩位玩家可搶答拿「攻擊強化（2傷）」或「護盾」，答錯則直接扣 1 HP。

---

【Slide 3 講稿｜系統整體架構圖（約 1 分鐘）】
這張架構圖完整呈現了整個系統的資料流向。
最左邊是 Client Pi，P2 的 USB 鍵鼠經由 Linux 內建的 evdev 子系統產生 input_event，由 phase5_client 的單執行緒 poll() 迴圈讀取，並將按鍵與滑鼠相對位移轉換成標準化的 InputState，透過非阻塞 UDP Socket 送到 Host 的 47000 埠。
中間是 Host Pi 上的 threaded_server 行程，內部拆成兩條執行緒：
左邊的 Game Thread 專門負責 UDP 收發、60 Hz 物理模擬、搶答裁判，並在答對時觸發 /dev/buzzer 蜂鳴器；
右邊的 Display Thread 也就是主執行緒，專門負責擷取 P1 本機 SDL2 鍵鼠事件、把最新遊戲快照畫到 HDMI 螢幕，並更新背景音樂與 /dev/sevenseg 七段顯示器。
兩條執行緒之間不直接共享遊戲物件，而是透過行程記憶體內的 DisplayMailbox 交換資料：Game Thread 往右送出 DisplayPacket 快照，Display Thread 往左回送 P1 的 LocalControls 控制狀態。

---

【Slide 4 講稿｜架構演進：單執行緒 vs. 雙執行緒（約 1 分鐘）】
為什麼我們同時保留 phase3_game 與新的 threaded_server？
最初的 phase3_game 是單執行緒事件迴圈，優點是沒有多執行緒競爭、架構簡單，且在一般負載下很穩定。但它有一個根本限制：SDL 畫面渲染與遊戲模擬在同一個迴圈內排隊執行。如果 Raspberry Pi 畫面渲染偶爾變慢，例如每幀花了 50 毫秒，就會直接卡住 UDP 收包與 60 Hz 物理更新，甚至導致掉 tick。
因此我們透過 CMake opt-in target 並存建置了 threaded_server，保留所有既有 UDP 協定、Client 與啟動參數的相容性，但把 Host 拆成 Game Thread 與 Display Thread。
拆開之後，即使 Display Thread 渲染變慢，Game Thread 仍能穩定維持 60 Hz 模擬與即時網路收包；多出來的快照會在 Mailbox 裡安全覆蓋，Display 永遠畫出最新畫面。同時我們還加入了 CPU Affinity 綁核與模擬負載參數，方便做排程實驗與效能驗證。

---

【Slide 5 講稿｜Process 與 Thread 分工（約 50 秒）】
這張表清楚列出整個分散式系統裡所有的 Process 與 Thread。
在 Host Pi 的 threaded_server 中，我們嚴格遵守「資源單一所有權」：
第一條 Game Thread 是唯一能碰 Match、Simulation、QuizMatch、RemoteInput 與 UDP socket 的執行緒；它非阻塞收包後，用 FixedStep 推進 60 Hz 模擬，延遲時每次最多補 4 個 tick，避免螺旋延遲，答對時也由它直接觸發蜂鳴器。
第二條 Display Thread 則是主執行緒，因為 SDL2 規定視窗與事件輪詢必須在主執行緒執行，它也順便負責背景音樂與七段顯示器更新，最多等待 8 毫秒就會回去輪詢 SDL 事件，確保鍵鼠操作即時反應。
Client Pi 上的 phase5_client 維持精簡的單執行緒 poll() 迴圈，同時看管 3 個檔案描述子。
至於核心空間，七段顯示器是在呼叫者的 Process Context 同步寫入；蜂鳴器則是寫入後立刻返回，120 毫秒後由核心背景執行緒 kworker 關閉。

---

【Slide 6 講稿｜DisplayMailbox 同步設計（約 1 分 15 秒）】
接下來看雙執行緒最關鍵的元件：host/app/display_mailbox.hpp 裡的 DisplayMailbox。
它負責兩個方向的執行緒間通訊：
第一，Game 到 Display 傳遞 DisplayPacket，裡面包含跨回合遞增的 tickId、完整 GameState、QuizMatch 與雙方輸入副本。這裡我們刻意設計成「單槽最新快照（Single-Slot Mailbox）」而非 FIFO 佇列：如果 Display 還沒來得及畫，Game 的新快照會直接 swap 覆蓋舊快照並累加 overwritten_packets。這樣的好處是記憶體固定且不會產生畫面延遲累積，玩家看到的永遠是最新的戰況。
第二，Display 到 Game 傳遞 LocalControls。因為主執行緒輪詢很快，merge() 會保留最新的按鍵狀態，同時用位元 OR 保留期間發生的短按射擊與 Enter，避免漏掉點擊；如果視窗失去焦點，就會透過 focusLost 清除殘留事件。
在鎖的實作上，我們用同一把 std::mutex 保護槽位、控制與關閉旗標，但把所有耗時工作——包括組裝快照、notify_all()、UDP I/O 與 SDL 繪圖——全部放在臨界區之外。takeUntil() 搭配 condition_variable 的 while 迴圈檢查，避免假喚醒；最後透過 RAII 的 GameThread 解構函式保證 close() 與 join() 一定被執行，不會留下孤兒執行緒。

---

【Slide 7 講稿｜OS 機制盤點（約 55 秒）】
這張表總結了我們在整個專案中使用到的 Linux 作業系統機制，以及沒有使用時的設計考量。
首先是 IPC：跨 Pi 通訊使用非阻塞 UDP Socket；Host 使用者空間與核心驅動透過 Character Device 的 open/write 與 copy_from_user 溝通；Client 則是透過 evdev 的 read/ioctl 搭配 poll() 做 I/O 多工。
第二是 Mutex：User-Space 在 threaded_server 的 DisplayMailbox 使用 std::mutex；Kernel-Space 則在七段顯示器與蜂鳴器驅動各自使用 Linux kernel struct mutex 保護臨界區間。
第三，我們沒有使用 Semaphore 與 timerfd：執行緒同步用 mutex 加 condition_variable 更貼合單槽快照語意；計時則直接用 steady_clock、poll() timeout 以及核心的 delayed_work，減少額外檔案描述子開銷。
第四，自寫驅動都是純 GPIO 輸出，沒有註冊 request_irq，但底層仍依賴 USB HID、網卡與核心 Timer Tick 中斷。
最後在 Signal 部分，Client 與診斷工具都透過 sigaction 捕捉 SIGINT 與 SIGTERM，搭配 sig_atomic_t 旗標與 EINTR 檢查，確保 Ctrl+C 時能優雅釋放資源並印出統計摘要。

---

【Slide 8 講稿｜UDP 封包傳遞格式（約 1 分鐘）】
為了讓 64-bit 與不同架構主機都能正確解析，我們設計了 Big-Endian 網路位元組序的 UDP Protocol v1。
所有封包都以固定 40 bytes 的共用標頭開頭：包含 2 bytes Magic 0x4450、版本號 1、封包類型 type、payload 長度、保留欄位、8 bytes session_id、單調遞增的 sequence、搶答專用的 event_id，以及微秒級 timestamp_us。
下方表格列出全部 6 種封包：
連線階段使用 48 bytes 的 HELLO 與 WELCOME，透過 64-bit 隨機 nonce 防重放並分配 session_id。
對戰期間 Client 以 60 Hz 送出 46 bytes 的 INPUT_STATE，payload 只有 6 bytes：1 byte 的 5-bit 按鍵遮罩（WASD 與左鍵）、1 byte padding、以及各 2 bytes 的絕對準星座標 aimX 與 aimY（0 到 65535）。
背景每 250 毫秒交換 40 bytes HEARTBEAT 與 57 bytes HEARTBEAT_REPLY，Host 會把目前的 round_id、question_id 與 stage 夾帶在回覆裡，讓 Client 知道何時出題。
最後搶答時 Client 送出 58 bytes 的 ANSWER_EVENT，附帶 round_id、question_id 與選項 1 到 3，Host 會嚴格比對避免跨局或過期答案誤判。

---

【Slide 9 講稿｜完整互動與容錯流程（約 1 分鐘）】
這張流程圖把一場完整對戰拆成四個階段來看。
階段 A 是三段式握手：Client 送 HELLO 帶隨機 nonce，Host 回 WELCOME 給 session_id，接著 Client 送出第一包 HEARTBEAT，收到 HEARTBEAT_REPLY 後雙方正式進入連線狀態，Host 畫面顯示 P2 LIVE。
階段 B 是 60 Hz 即時對戰：P1 按 Enter 開局，Client 透過 evdev 讀取 P2 鍵鼠以 60 Hz 送 INPUT_STATE；Game Thread 合併 P1 與 P2 輸入做物理模擬，透過 Mailbox 交給 Display Thread 渲染，當任一方血量變動時同步更新七段顯示器。
階段 C 是搶答流程：第 20、40、60、80 秒一到，Host 暫停倒數與子彈，並透過 HEARTBEAT_REPLY 把非零的 question_id 通知 Client；2 秒準備時間後開放搶答，兩邊誰先送出有效答案就立刻結算，答對由 Game Thread 觸發對應玩家的蜂鳴器響 120 毫秒，答錯直接扣 1 HP。
階段 D 是容錯機制：如果網路短暫抖動超過 250 毫秒沒收到 P2 新輸入，Host 會進入 stale 狀態，保留準星但清除按鍵，避免角色一直亂跑或連射；若斷線超過 2 秒，Session 自動過期並回到階段 A 重新握手。Client 端拔插 USB 鍵鼠也會自動每秒重掃並用 ioctl 同步按鍵。

---

【Slide 10 講稿｜Linux Kernel GPIO 驅動（約 1 分鐘）】
為了讓實體對戰更有臨場感，我們在 Host Pi 上撰寫了兩個 Linux Kernel Module，皆透過 miscdevice 註冊字元裝置，讓 User-Space 只要用標準的 open 與 write 就能控制硬體。
左邊是 Ctest.c 編譯出的 sevenseg.ko，控制兩顆共陰極七段顯示器，分別掛載為 /dev/sevenseg 與 /dev/sevenseg2，使用 14 支 BCM GPIO 並串聯 1 kΩ 限流電阻。驅動內用 DEFINE_MUTEX(display_lock) 確保寫入 7 個區段時不會被其他行程打斷；User-Space 的 SevenSegmentHp 類別也會快取 lastHp_，只有在血量真的改變時才發起 write() 系統呼叫，減少不必要的核心切換。
右邊是 buzzertest.c 編譯出的 buzzer.ko，控制 P1 與 P2 各自的蜂鳴器（GPIO 19 與 21）。這裡有一個很重要的嵌入式系統設計細節：我們絕不能在 write() 裡用 msleep(120) 等它響完，否則會卡住 Game Thread 整整 120 毫秒、造成 7 個 tick 延遲！因此我們改用每顆蜂鳴器獨立的 mutex 搭配 kernel delayed_work：write('b') 拉高 GPIO 後就排程 120 ms 後由 kworker 執行 buzzer_turn_off() 拉低，write() 立即返回，完全不影響 60 Hz 遊戲流暢度。

---

【Slide 11 講稿｜排程實驗與自動化驗證（約 1 分鐘）】
為了用客觀數據驗證我們的雙執行緒架構與系統穩定度，我們設計了 CPU 負載實驗與完整的 CTest 自動化測試。
上方是 CPU 綁核與模擬負載實驗：透過 --game-cpu 1 --display-cpu 2 可以把兩條執行緒綁在 Raspberry Pi 3B 不同的核心上；再用 --display-work-ms 50 透過 CLOCK_THREAD_CPUTIME_ID 精準消耗執行緒 CPU 時間，刻意讓每一幀渲染都花費 50 毫秒。
實驗結果與 phase3_threaded_slow_display 測試證明：即使顯示端降到不到 20 FPS，Game Thread 依然能以接近 60 Hz 持續推進 game_ticks，多餘的快照在 DisplayMailbox 被安全覆蓋（overwritten_packets > 0），且最後一幀繪出的 last_tick_id 確實追上最新狀態。
下方表格列出我們的自動化測試涵蓋範圍：從 Phase 2 UDP 封包與 loopback、Phase 3 雙幀率確定性重播、Phase 4 evdev 狀態機，到 Phase 5 雙行程網路斷線重連，以及 Phase 7 搶答暫停與扣血規則，全部納入 CTest 一鍵驗證。

---

【Slide 12 講稿｜總結與 Q&A（約 40 秒）】
最後幫大家快速總結這個專題的四個核心成果：
第一，我們完成了兩台 Raspberry Pi 3B 乙太網路直連的 Authoritative Host 對戰與 EOS 搶答系統，支援 60 Hz 穩定輸入與自動斷線重連；
第二，我們在保留原版單執行緒架構的同時，實作雙執行緒 threaded_server，透過單槽 DisplayMailbox 與最小臨界區設計成功解耦模擬與渲染；
第三，我們自寫了七段顯示器與蜂鳴器兩個 Linux Kernel Module，並以 mutex 與 delayed_work 確保核心安全與非阻塞即時性；
第四，我們建立了從單元測試、雙行程 UDP loopback 到慢顯示負載實驗的完整 CTest 驗證。
下方附上實際在兩台 Pi 上啟動的指令。以上是我們的報告，謝謝大家，歡迎各位老師同學提問或進入實機 Demo！

---
