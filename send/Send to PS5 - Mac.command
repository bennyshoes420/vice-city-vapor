#!/bin/bash
# Double-click to send FruitBasket-Puffco-AIO.elf to the PS5's ELF loader (port 9021). No Python needed.
cd "$(dirname "$0")" || exit 1
ELF="FruitBasket-Puffco-AIO.elf"
PORT=9021

finish() { echo; read -r -p "Press Enter to close this window" _; exit "$1"; }

if [ ! -f "$ELF" ]; then
    echo "Can't find $ELF next to this file. Unzip the whole download, then try again."
    finish 1
fi

last=""
[ -f ps5-ip.txt ] && last="$(tr -d ' \r\n' < ps5-ip.txt)"
echo "Send FruitBasket + Puffco to your PS5"
echo "(The PS5's IP is in Settings > Network > Connection Status > View Connection Status)"
echo
if [ -n "$last" ]; then read -r -p "PS5 IP address (press Enter for $last): " ip
else read -r -p "PS5 IP address: " ip; fi
ip="$(printf '%s' "$ip" | tr -d ' \r')"
ip="${ip:-$last}"
if [ -z "$ip" ]; then echo "No IP address entered."; finish 1; fi
case "$ip" in *:*) PORT="${ip##*:}"; ip="${ip%:*}";; esac    # 192.168.1.50:9020 for another port

# macOS's nc: -G = give up connecting after 5 s, -w = close 2 s after the last byte (the loader then runs it)
opts=(-w 2)
nc -h 2>&1 | grep -q -- '-G' && opts=(-G 5 -w 2)
nc -h 2>&1 | grep -q -- ' -N' && opts+=(-N)
echo "Sending to $ip:$PORT ..."
if nc "${opts[@]}" "$ip" "$PORT" < "$ELF"; then
    printf '%s\n' "$ip" > ps5-ip.txt 2>/dev/null
    echo "Sent. Wait for \"FruitBasket is ready\" on the PS5, then start GTA VI."
    finish 0
else
    echo "Couldn't reach $ip on port $PORT."
    echo "Check that the PS5 is jailbroken with its ELF loader running, that the IP is right,"
    echo "and that this Mac is on the same network as the PS5."
    finish 1
fi
