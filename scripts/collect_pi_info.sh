#!/usr/bin/env bash
set -u
export LC_ALL=C
shopt -s nullglob

read_value() {
    local value
    if value=$(cat -- "$1" 2>/dev/null) && [[ -n "$value" ]]; then
        printf '%s' "$value"
    else
        printf 'unavailable'
    fi
}

report_version() {
    local label=$1
    shift
    local output
    if command -v "$1" >/dev/null && output=$("$@" 2>/dev/null); then
        printf '%s=%s\n' "$label" "${output%%$'\n'*}"
    else
        printf '%s=unavailable\n' "$label"
    fi
}

printf 'collected_utc=%s\n' "$(date -u '+%Y-%m-%dT%H:%M:%SZ')"
model_file=/sys/firmware/devicetree/base/model
if [[ ! -r "$model_file" ]]; then
    model_file=/proc/device-tree/model
fi
if [[ -r "$model_file" ]]; then
    printf 'board_model=%s\n' "$(tr -d '\000' < "$model_file")"
else
    printf 'board_model=unavailable\n'
fi
revision=$(awk '$1 == "Revision" { print $NF; exit }' /proc/cpuinfo)
printf 'board_revision=%s\n' "${revision:-unavailable}"

awk '/^PRETTY_NAME=/ { print "os=" substr($0, 13) }' /etc/os-release
printf 'kernel=%s\n' "$(uname -r)"
printf 'machine=%s\n' "$(uname -m)"
printf 'userspace_bits=%s\n' "$(getconf LONG_BIT)"
grep -m 1 '^MemTotal:' /proc/meminfo
if command -v lscpu >/dev/null; then
    lscpu | awk '/^(CPU\(s\)|Model name|Thread\(s\) per core|Core\(s\) per socket):/'
fi

report_version compiler c++ --version
report_version cmake cmake --version
report_version sdl2_dev pkg-config --modversion sdl2
report_version soc_temperature vcgencmd measure_temp
report_version soc_throttle_flags vcgencmd get_throttled

printf '\n[Network interfaces]\n'
for interface in /sys/class/net/*; do
    name=${interface##*/}
    if [[ "$name" == lo ]]; then
        continue
    fi
    printf '%s state=%s carrier=%s speed_mbps=%s duplex=%s\n' \
        "$name" "$(read_value "$interface/operstate")" "$(read_value "$interface/carrier")" \
        "$(read_value "$interface/speed")" "$(read_value "$interface/duplex")"
done

printf '\n[HDMI connectors]\n'
hdmi_status=(/sys/class/drm/card*-HDMI-*/status)
if (( ${#hdmi_status[@]} == 0 )); then
    printf 'unavailable\n'
else
    for status in "${hdmi_status[@]}"; do
        connector=${status%/status}
        printf '%s=%s\n' "${connector##*/}" "$(read_value "$status")"
    done
fi

printf '\n[USB devices]\n'
if ! command -v lsusb >/dev/null || ! lsusb; then
    printf 'unavailable\n'
fi
