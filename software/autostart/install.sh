#!/bin/sh
# Makes BB start at power-on, or stops that again. For the BB folder this script is in, and the user who calls sudo.
#   sudo install.sh          sudo install.sh remove
set -eu
units="bb-agent.service bb-display.service bb-network.service"

fail() {
	echo "install.sh: $*" >&2
	exit 1
}

[ "$(id -u)" = 0 ] || fail "run it with sudo"
here=$(cd "$(dirname "$0")" && pwd)

case ${1:-} in
remove)
	# shellcheck disable=SC2086
	systemctl disable --now $units || true
	for unit in $units; do
		rm -f "/etc/systemd/system/$unit"
	done
	rm -f /usr/local/lib/bb/bb-screen
	rmdir /usr/local/lib/bb 2>/dev/null || true
	systemctl daemon-reload
	echo "BB no longer starts at power-on."
	exit 0
	;;
"") ;;
*) fail "usage: sudo install.sh [remove]" ;;
esac

user=${SUDO_USER:-}
[ -n "$user" ] && [ "$user" != root ] || fail "run it with sudo as the user BB should run as, not as root"
bb=$(cd "$here/../.." && pwd)
case $bb$user in
*[!A-Za-z0-9/._-]*) fail "the folder $bb has characters that do not fit into a service file" ;;
esac
for program in bb-agent bb-display bb-network; do
	[ -x "$bb/bin/$program" ] || fail "no $program in $bb/bin"
done
[ -e /dev/tty8 ] || fail "there is no text console 8"

# An agent that was started by hand holds the socket.
if pgrep -u "$user" -x bb-agent >/dev/null && ! systemctl is-active --quiet bb-agent.service; then
	fail "an agent started by hand is running; end it with 'pkill -x bb-agent' and run this again"
fi

mkdir -p /usr/local/lib/bb
install -o root -g root -m 755 "$here/bb-screen" /usr/local/lib/bb/bb-screen
for unit in $units; do
	sed -e "s|@USER@|$user|g" -e "s|@BB@|$bb|g" "$here/$unit" >"/etc/systemd/system/$unit"
	chmod 644 "/etc/systemd/system/$unit"
done
rm -f /run/bb-display.retry
systemctl daemon-reload
# shellcheck disable=SC2086
systemctl enable $units
# shellcheck disable=SC2086
systemctl restart $units
echo "BB runs now and at every power-on. It takes commands from the network once there is a key: bb key add."
echo "On the monitor: Ctrl-Alt-F8 BB, Ctrl-Alt-F7 desktop, Ctrl-Alt-F1 login."
