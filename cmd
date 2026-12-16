sudo nmcli connection add type ethernet ifname "$IFACE" con-name eos-direct \
  ipv4.method manual ipv4.addresses "$LOCAL_IP/30" ipv4.never-default yes \
  ipv6.method disabled \
  connection.autoconnect yes connection.autoconnect-priority 100

sudo nmcli connection up id eos-direct ifname "$IFACE"ls


ip -br -4 addr show dev "$IFACE"
ip -4 route get "$PEER_IP" from "$LOCAL_IP"
ping -I "$LOCAL_IP" -c 4 "$PEER_IP"

cd ~/EOS_final_project
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=OFF
cmake --build build-headless
(cd build-headless && ctest --output-on-failure)
./build-headless/cpp_smoke

cd ~/EOS_final_project
sudo apt install libsdl2-dev libsdl2-image-dev libsdl2-mixer-dev
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-host
(cd build-host && ctest --output-on-failure)
./build-host/sdl2_smoke

Host : 
cd ~/eos-phase7
ssh lyt@192.168.77.1 'mkdir -p ~/eos-phase7'
scp -r CMakeLists.txt README.md PROJECT_PLAN.md common host client tests scripts docs \
  lyt@192.168.77.1:~/eos-phase7/

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build --parallel 2 --target phase3_game
./build/phase3_game --listen 192.168.77.2 192.168.77.1 47000

P2 : 
cd ~/eos-phase7
mkdir -p build
c++ -std=c++17 -O2 -I. \
  common/protocol/input_packet.cpp common/protocol/session_transport.cpp \
  client/input/evdev_state.cpp client/input/evdev_devices.cpp client/input/evdev_input.cpp \
  client/network/phase5_client.cpp -o build/phase5_client

./build/phase5_client 192.168.77.1 192.168.77.2 47000 \
  --keyboard /dev/input/by-id/usb-CX_2.4G_Wireless_Receiver-event-kbd \
  --mouse /dev/input/by-id/usb-Logitech_USB_Receiver-if02-event-mouse



  reboot cmd :
   host : 
cd ~/EOS_final_project &&
./build/phase3_game --listen 192.168.77.2 192.168.77.1 47000

p2 : 
cd ~/EOS_final_project &&
./build/phase5_client 192.168.77.1 192.168.77.2 47000 \
  --keyboard /dev/input/by-id/usb-CX_2.4G_Wireless_Receiver-event-kbd \
  --mouse /dev/input/by-id/usb-Logitech_USB_Receiver-if02-event-mouse

  sudo nmcli connection modify eos-direct \
  ipv4.method manual ipv4.addresses 192.168.77.2/30 \
  ipv4.never-default yes connection.autoconnect yes \
  connection.autoconnect-priority 100 &&
sudo nmcli connection up id eos-direct ifname eth0


dual thread server implement:
 cd ~/eos-threaded && ./build/threaded_server --listen 192.168.77.2 192.168.77.1 47000  --sevenseg   --buzzer