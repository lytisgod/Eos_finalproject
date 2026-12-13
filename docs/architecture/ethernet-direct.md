# 兩台 Raspberry Pi 3B 的 Ethernet 直連

## 1. 接線與分配角色

1. 用一條普通 Cat5e 或 Cat6 RJ45 網路線，將兩台 3B 的內建 Ethernet 埠直接接在一起。
2. 兩台分別接 micro USB 電源與自己的 USB 鍵鼠。HDMI 螢幕最後留在 Host。
3. 只有一個螢幕時，先接 Client 完成網路設定，再將螢幕接回 Host。做雙向測試時可以用 SSH 開 Client 的終端機。3B 使用全尺寸 HDMI，內建 Ethernet 規格為 100 Mb/s。 [Raspberry Pi 3B 硬體規格](https://www.raspberrypi.com/products/raspberry-pi-3-model-b/)

| 板子 | 角色 | 直連 IPv4 | 對端 IPv4 |
| --- | --- | --- | --- |
| Pi A | Host、P1 鍵鼠與 HDMI | `192.168.77.2/30` | `192.168.77.1` |
| Pi B（主機名稱 `lyt`） | Client、P2 鍵鼠 | `192.168.77.1/30` | `192.168.77.2` |

`/30` 是遮罩 `255.255.255.252`。直連使用 `192.168.77.0/30`，Gateway 與 DNS 留白。先用 `ip -4 route` 檢查 Wi-Fi 或其他介面已有的網段。如果既有網路涵蓋這兩個位址，兩台一起改用另一段空閒的私有子網，並同步調整以下命令。

## 2. 在兩台設定固定 IPv4

以下使用由 NetworkManager 管理 Ethernet 的 Raspberry Pi OS。兩板開機後各自在終端機執行，找 `TYPE` 為 `ethernet` 的介面。例子用 `eth0`；若該板名稱不同，改成看到的名稱。用本機終端機設定可避免切換既有 Ethernet 設定時中斷管理連線。 [Raspberry Pi 網路設定](https://www.raspberrypi.com/documentation/computers/configuration.html#networking)

```bash
systemctl is-active NetworkManager
nmcli device status
ip -br link
ip -4 route
```

在 **Pi A** 終端機設定這三個變數。

```bash
IFACE=eth0
LOCAL_IP=192.168.77.2
PEER_IP=192.168.77.1
```

在 **Pi B** 終端機設定對應變數。

```bash
IFACE=eth0
LOCAL_IP=192.168.77.1
PEER_IP=192.168.77.2
```

接著在**各自同一個終端機**貼上下面這段。它會建立或更新名為 `eos-direct` 的設定，讓該介面加入直連子網。每台用自己的 `LOCAL_IP`。這個設定會在有線連線可用時自動啟用，並讓其他介面維持各自的預設路由。 [NetworkManager 命令](https://networkmanager.dev/docs/api/latest/nmcli.html) · [連線與 IP 設定欄位](https://networkmanager.dev/docs/api/latest/nm-settings-nmcli.html)

```bash
if nmcli connection show id eos-direct >/dev/null 2>&1; then
    sudo nmcli connection modify id eos-direct \
        connection.interface-name "$IFACE" \
        ipv4.method manual ipv4.addresses "$LOCAL_IP/30" \
        ipv4.gateway "" ipv4.dns "" ipv4.never-default yes \
        ipv6.method disabled \
        connection.autoconnect yes connection.autoconnect-priority 100
else
    sudo nmcli connection add type ethernet ifname "$IFACE" con-name eos-direct \
        ipv4.method manual ipv4.addresses "$LOCAL_IP/30" ipv4.never-default yes \
        ipv6.method disabled \
        connection.autoconnect yes connection.autoconnect-priority 100
fi
sudo nmcli connection up id eos-direct ifname "$IFACE"
```

如果 `NetworkManager` 未啟用，可先用下列方式在兩板測直連。位址只保留到重開機或其他網路管理工具重新設定介面。要完成重啟後仍可直連的驗收，需依實際系統的網路管理工具保存位址。 [Linux ip-address(8)](https://man7.org/linux/man-pages/man8/ip-address.8.html)

```bash
sudo ip link set dev "$IFACE" up
sudo ip -4 address replace "$LOCAL_IP/30" dev "$IFACE"
```

## 3. 驗證雙向通訊

兩台都設定完成後，分別在前述終端機執行。

```bash
ip -br link show dev "$IFACE"
ip -br -4 address show dev "$IFACE"
ip -4 route get "$PEER_IP" from "$LOCAL_IP"
ping -I "$LOCAL_IP" -c 4 "$PEER_IP"
```

- `ip link` 應顯示 `LOWER_UP`，代表實體鏈路已建立。
- 有線介面應顯示本機的 `192.168.77.x/30`，往對端的 route 應走 `dev eth0` 或實際有線介面。
- 雙方 ping 都應收到回覆。短測可先以兩端 `0% packet loss` 為預期。重開兩台後，使用同樣的檢查確認固定 IP 仍在。重開後 shell 變數需重新輸入。
- 要驗證離線運作，可在本機 HDMI 終端機停用 Wi-Fi 或拔除其他上網連線，再做雙向 ping；保留兩台之間的網路線。

## 4. 用 SSH 操作無螢幕的 Pi B

在拔下 Client 的螢幕前，可在 Pi B 啟用 SSH，並確認要登入的帳號。已在 Imager 開啟 SSH 的話直接確認服務狀態即可。 [Raspberry Pi SSH 安裝與設定](https://www.raspberrypi.com/documentation/computers/remote-access.html#enable-the-ssh-server)

```bash
whoami
sudo systemctl enable --now ssh
systemctl is-active ssh
```

回 Pi A，將例子中的 `your_user` 換成 Pi B 上 `whoami` 顯示的帳號。登入後可執行 `hostname` 確認顯示 `lyt`，並反向 ping Host。

```bash
ssh your_user@192.168.77.1
```

```bash
hostname
ping -I 192.168.77.1 -c 4 192.168.77.2
```

| 現象 | 先檢查 |
| --- | --- |
| `NO-CARRIER` 或沒有 `LOWER_UP` | 確認兩台都開機、RJ45 兩端插牢、選到有線介面。換一條網路線重測。 |
| 有連線但介面沒有正確 IP | 用 `nmcli connection show --active` 看有線介面是否使用 `eos-direct`，必要時重新以 `nmcli connection up` 啟用。 |
| 有 IP，route 卻經 Wi-Fi | 檢查 Wi-Fi 或 VPN 的網段是否與直連重疊，確認兩端都配置同一段的 `/30`。 |
| route 正確，ping 仍失敗 | 在兩端確認 IP 分別為 `.1` 與 `.2`，跑一次 ping 後用 `ip neigh show dev "$IFACE"` 查對端是否可被解析，並檢查是否有本機 ICMP 防火牆規則。 |
| ping 通，SSH 顯示 `Connection refused` | 在 Pi B 檢查 `systemctl status ssh`。若是 `Permission denied`，核對登入帳號與 Imager 設定的驗證方式。 |

雙向 ping 確認基本 IP 連線。遊戲的 UDP 封包收發由 Phase 2 的 sender／receiver 驗證。

## 5. 從 PC 經 Wi-Fi 管理 Host

用 PC 寫程式時，可以讓 Host 和 PC 加入同一個可互通的 Wi-Fi。Codex 留在 PC，從 Wi-Fi 登入 Host。Host 與 Client 的直連網路仍使用各自的 Ethernet 埠。 [Raspberry Pi SSH 管理指南](https://www.raspberrypi.com/documentation/computers/remote-access.html#ssh)

在 Host 的 HDMI 終端機操作，確認登入帳號與 Wi-Fi IP。

```bash
whoami
ip -br -4 addr show wlan0
sudo systemctl enable --now ssh
```

在 PC 終端機進入專案目錄，將 `your_user@192.168.50.123` 換成 Host 的實際登入帳號和 **Wi-Fi IP**。如果 Host 尚未收到驗收腳本，可以在同一次操作傳過去。

```bash
pi_host=your_user@192.168.50.123
ssh "$pi_host" 'mkdir -p ~/EOS_final_project/scripts'
scp scripts/phase1_check.sh "$pi_host:~/EOS_final_project/scripts/"
ssh "$pi_host"
```

登入 Host 後，進入 `~/EOS_final_project`，依 README 跑兩端驗收。在 Host 上用 `192.168.77.1` 登入 Client，遊戲與驗收用的封包可繼續走直連。做停用 Wi-Fi 的離線驗收時，改在 Host 的 HDMI 終端機操作。
