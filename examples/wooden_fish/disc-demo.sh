#!/bin/sh

emit() {
    printf '%s\t%s\n' "$1" "$2"
}

fail() {
    emit STATUS "$*"
    exit 1
}

run() {
    "$@" <> "${command_input:-/dev/null}" &
    command_pid=$!
    wait "$command_pid"
    status=$?
    command_pid=
    return "$status"
}

stop_child() {
    if [ -n "$1" ]; then
        kill "$1" 2>/dev/null
        wait "$1" 2>/dev/null
    fi
}

cleanup() {
    trap '' HUP INT TERM
    stop_child "$command_pid"
    if [ "$wifi_started" = yes ]; then
        wifi_deconfigure
        stop_child "$radio_pid"
        ifconfig wlan0 down
    fi
    if [ -n "$bt_power" ]; then
        stop_child "$audio_pid"
        stop_child "$bluez_pid"
        hciconfig hci0 down
        stop_child "$radio_pid"
        printf '0\n' > "$bt_power"
    fi
    if [ -n "$work_dir" ]; then
        rm -f "$work_dir"/wlan0 "$work_dir"/wifi.conf "$work_dir"/results \
            "$work_dir"/bt-input "$work_dir"/paired
        rmdir "$work_dir"
    fi
}

wifi() {
    run wpa_cli -p "$work_dir" -i wlan0 "$@"
}

wifi_config_header() {
    printf 'ctrl_interface=%s\nupdate_config=0\n' "$work_dir"
}

wifi_deconfigure() {
    if [ "$dhcp_started" = yes ]; then
        interface=wlan0 /usr/share/udhcpc/default.script deconfig >&2
        ip -4 route flush dev wlan0 >&2
        dhcp_started=
    fi
}

wifi_start() {
    [ -x /usr/share/udhcpc/default.script ] || fail 'Firmware DHCP script missing.'
    if pidof wpa_supplicant udhcpc >/dev/null; then
        fail 'Wi-Fi is already managed by another process.'
    fi
    wifi_started=yes
    run rfkill unblock wifi >&2 || fail 'Cannot unblock Wi-Fi.'
    run ifconfig wlan0 up >&2 || fail 'Cannot bring wlan0 up.'
    wifi_config_header > "$work_dir/wifi.conf"
    wpa_supplicant -i wlan0 -c "$work_dir/wifi.conf" </dev/null >&2 &
    radio_pid=$!

    attempt=0
    while [ "$attempt" -lt 10 ]; do
        kill -0 "$radio_pid" 2>/dev/null || fail 'Wi-Fi service failed to start.'
        wifi ping > "$result_file" 2>/dev/null && grep -qx PONG "$result_file" && return
        attempt=$((attempt + 1))
        sleep 1
    done
    fail 'Wi-Fi control interface unavailable.'
}

wifi_scan() {
    wifi scan > "$result_file" 2>&1
    if ! grep -Eq '^(OK|FAIL-BUSY)$' "$result_file"; then
        emit STATUS 'Wi-Fi scan failed'
        return
    fi
    sleep 5
    if ! wifi scan_results > "$result_file" 2>&1 || ! grep -q '^bssid' "$result_file"; then
        emit STATUS 'Wi-Fi scan results unavailable'
        return
    fi
    awk -F '\t' 'NR > 1 && NF == 5 && length($1) == 17 && length($5) {
        print "ROW\t" $1 "\t" $4 "\t" $5
        if (++count == 32) exit
    }' "$result_file"
    emit STATUS 'Select a network'
}

wifi_connect() {
    case "$ssid" in ''|*[!0-9a-f]*) emit STATUS 'Invalid Wi-Fi network'; return ;; esac
    wifi_deconfigure
    emit LINK ''
    {
        wifi_config_header
        printf 'network={\nssid=%s\nbssid=%s\n' "$ssid" "$address"
        if [ -z "$password" ]; then
            printf 'key_mgmt=NONE\n'
        elif [ "${#password}" -eq 64 ]; then
            printf 'key_mgmt=WPA-PSK\npsk=%s\n' "$password"
        else
            printf 'key_mgmt=WPA-PSK\npsk="%s"\n' "$password"
        fi
        printf '}\n'
    } > "$work_dir/wifi.conf"
    password=
    if wifi reconfigure > "$result_file" 2>&1 && grep -qx OK "$result_file"; then
        wifi reconnect >&2
        attempt=0
        while [ "$attempt" -lt 20 ]; do
            wifi status > "$result_file" 2>&1
            if grep -qx 'wpa_state=COMPLETED' "$result_file" &&
                grep -Fixq "bssid=$address" "$result_file"; then
                dhcp_started=yes
                if run udhcpc -i wlan0 -f -n -q -t 4 -T 2 >&2 &&
                    run ifconfig wlan0 > "$result_file"; then
                    wifi_ip=$(sed -n 's/.*inet addr:\([^ ]*\).*/\1/p' "$result_file")
                    if [ -n "$wifi_ip" ]; then
                        wifi_config_header > "$work_dir/wifi.conf"
                        emit LINK "$address"
                        emit STATUS "IPv4: $wifi_ip"
                        return
                    fi
                fi
                emit STATUS 'Unable to get an IPv4 address'
                wifi_disconnect
                return
            fi
            attempt=$((attempt + 1))
            sleep 1
        done
    fi
    wifi_disconnect
    emit STATUS 'Connection failed. Check the password.'
}

wifi_disconnect() {
    wifi_config_header > "$work_dir/wifi.conf"
    wifi disconnect >&2
    wifi_deconfigure
    emit LINK ''
}

bluetooth_start() {
    bt_patch=/lib/firmware/bt_bcm/BCM4343A1_001.002.009.1026.1055.hcd
    [ -r "$bt_patch" ] || fail 'DISC Bluetooth firmware missing.'
    if pidof bluetoothd bluealsa brcm_patchram_plus hciattach >/dev/null; then
        fail 'Bluetooth is already managed by another process.'
    fi
    mkfifo "$work_dir/bt-input" || fail 'Cannot prepare Bluetooth control.'
    for device in /sys/class/rfkill/rfkill*; do
        [ -r "$device/type" ] && [ -r "$device/name" ] || continue
        [ "$(cat "$device/type")" = bluetooth ] || continue
        case "$(cat "$device/name")" in hci[0-9]*) continue ;; esac
        bt_power=$device/state
        break
    done
    [ -n "$bt_power" ] || fail 'Bluetooth power control unavailable.'
    printf '0\n' > "$bt_power" || fail 'Cannot reset Bluetooth power.'
    sleep 1
    printf '1\n' > "$bt_power" || fail 'Cannot power on Bluetooth.'
    sleep 1
    brcm_patchram_plus --enable_hci --no2bytes --tosleep 200000 --baudrate 3000000 \
        --patchram "$bt_patch" /dev/ttyS0 </dev/null >&2 &
    radio_pid=$!

    attempt=0
    while [ "$attempt" -lt 20 ]; do
        kill -0 "$radio_pid" 2>/dev/null || fail 'Bluetooth firmware loader exited.'
        if run hciconfig hci0 up 2>/dev/null && run hciconfig hci0 version >/dev/null 2>&1; then
            break
        fi
        attempt=$((attempt + 1))
        sleep 1
    done
    [ "$attempt" -lt 20 ] || fail 'Bluetooth controller did not start.'
    command_input=$work_dir/bt-input
    /usr/project/bluetoothd -n --noplugin=sap --plugin=a2dp,avrcp --mode=source </dev/null >&2 &
    bluez_pid=$!
    attempt=0
    while [ "$attempt" -lt 8 ]; do
        if bt show > "$result_file" && grep -q '^Controller ' "$result_file"; then
            bt power on >&2 || fail 'Cannot enable Bluetooth adapter.'
            bluealsa -S --device=hci0 --profile=a2dp-source --codec=sbc --initial-volume=48 </dev/null >&2 &
            audio_pid=$!
            return
        fi
        kill -0 "$bluez_pid" 2>/dev/null || fail 'Bluetooth service failed to start.'
        attempt=$((attempt + 1))
        sleep 1
    done
    fail 'Bluetooth adapter not found.'
}

bt() {
    run bluetoothctl --timeout 3 "$@"
}

bluetooth_scan() {
    run bluetoothctl --timeout 9 scan on > "$result_file" 2>&1
    if ! grep -Eq 'Discovery started|Discovering: yes|InProgress' "$result_file"; then
        emit STATUS 'Bluetooth discovery failed'
        return
    fi
    if ! bt devices > "$result_file" 2>&1; then
        emit STATUS 'Bluetooth device list unavailable'
        return
    fi
    bt paired-devices > "$work_dir/paired" 2>&1
    awk 'FILENAME == ARGV[1] { if ($1 == "Device") paired[$2] = 1; next }
    /^Device [[:xdigit:]:]+ / {
        address = $2
        sub(/^Device [^ ]+ /, "")
        gsub(/[[:cntrl:]]/, " ")
        print "ROW\t" address "\t" (paired[address] ? "paired" : "-") "\t" $0
        if (++count == 32) exit
    }' "$work_dir/paired" "$result_file"
    emit STATUS 'Select a device'
}

bluetooth_connect() {
    if [ -n "$bt_link" ] && [ "$bt_link" != "$address" ]; then
        next_address=$address
        address=$bt_link
        bluetooth_disconnect || return
        address=$next_address
    fi

    bt info "$address" > "$result_file" 2>&1
    if grep -q 'Connected: yes' "$result_file"; then
        bt_link=$address
        emit LINK "$address"
        emit STATUS 'Connected'
        return
    fi

    # 已配对设备直接连接，不要先走配对流程。
    run bluetoothctl --timeout 15 connect "$address" >&2
    bt info "$address" > "$result_file" 2>&1
    if grep -q 'Connected: yes' "$result_file"; then
        bt_link=$address
        emit LINK "$address"
        emit STATUS 'Connected'
        return
    fi

    # 连不上时再看配对状态；已配对的不重复配对。
    if ! grep -q 'Paired: yes' "$result_file"; then
        run bluetoothctl --agent NoInputNoOutput --timeout 25 pair "$address" >&2
        bt info "$address" > "$result_file" 2>&1
        if ! grep -q 'Paired: yes' "$result_file"; then
            emit STATUS 'Pairing failed. Check pairing mode.'
            return
        fi
        run bluetoothctl --timeout 15 connect "$address" >&2
        bt info "$address" > "$result_file" 2>&1
    fi

    if grep -q 'Connected: yes' "$result_file"; then
        bt_link=$address
        emit LINK "$address"
        emit STATUS 'Connected'
    else
        emit STATUS 'Paired, but connection failed'
    fi
}

bluetooth_disconnect() {
    bt disconnect "$address" >&2
    if bt info "$address" > "$result_file" 2>&1 && grep -q 'Connected: no' "$result_file"; then
        bt_link=
        emit LINK ''
        emit STATUS 'Disconnected'
    else
        emit STATUS 'Bluetooth disconnect failed'
        return 1
    fi
}

case "$1" in wifi|bluetooth) ;; *) exit 2 ;; esac
# Accept both session manager modes. Keep blocking normal playback.
# Match complete arguments, including when the mode is last in ps output.
if ps w | awk '/[m]q_player/ && !/[ \t]--app(-power)?([ \t]|$)/ { found = 1 } END { exit !found }'; then
    fail 'Launch Wooden Fish from the DISC app menu.'
fi
export LC_ALL=C
umask 077
trap 'cleanup >&2' EXIT
trap 'exit 1' HUP INT TERM
work_dir=$(mktemp -d /tmp/wooden-fish-demo.XXXXXX) || fail 'Cannot create temporary directory.'
result_file=$work_dir/results
separator=$(printf '\t')
mode=$1

"${mode}_start"
emit READY ''
while IFS="$separator" read -r operation address ssid password; do
    case "$address" in ''|??:??:??:??:??:??) ;; *) continue ;; esac
    case "$address" in *[!0-9a-fA-F:]*) continue ;; esac
    case "$operation" in
        scan) "${mode}_scan" ;;
        connect) "${mode}_connect" ;;
        disconnect)
            "${mode}_disconnect"
            [ "$mode" != wifi ] || emit STATUS 'Disconnected'
            ;;
    esac
    emit DONE ''
done
