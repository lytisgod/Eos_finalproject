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
sudo apt install libsdl2-dev
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release -DDUAL_RPI_BUILD_HOST=ON
cmake --build build-host
(cd build-host && ctest --output-on-failure)
./build-host/sdl2_smoke