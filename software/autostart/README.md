# Start at power-on

With this, the Jetson starts BB's agent, shows its face on the monitor and takes [commands from the network](../network/README.md) by itself, without anyone logging in.

```sh
sudo ~/bb/share/bb-autostart/install.sh          # BB starts now and at every power-on
sudo ~/bb/share/bb-autostart/install.sh remove   # no longer
```

This is for a BB folder made with `cmake --install`, here `~/bb`. BB runs from that folder as the user who calls `sudo`, so `bb run` works for that user as before. An agent that was started by hand has to be ended first, with `pkill -x bb-agent`.

## The monitor

BB has a text console of its own, so the desktop and the logins stay:

| Keys | What they show |
| --- | --- |
| Ctrl-Alt-F8 | BB |
| Ctrl-Alt-F7 | The desktop |
| Ctrl-Alt-F1 | A login on a text console |

- At power-on the desktop comes up first, and BB takes the monitor a few seconds later.
- Ctrl-Q ends the display and goes to the desktop, or to the login if there is no desktop. The agent keeps running. `sudo systemctl start bb-display` brings the face back.
- After a failure all of them start again by themselves. The display then does not take the monitor away from the desktop.

## Looking after it

```sh
systemctl status bb-agent bb-display bb-network          # do they run?
journalctl -b -u bb-agent -u bb-display -u bb-network # what they said since power-on
sudo systemctl restart bb-agent                         # after new programs or a new bb.mrsd
sudo systemctl restart bb-display                       # after a change in display.conf or face.txt
```

New programs in `~/bb` need only the restarts. Run `install.sh` again when something in this folder changed.

| File | What it is |
| --- | --- |
| `bb-agent.service`, `bb-display.service`, `bb-network.service` | The systemd services |
| `bb-screen` | Switches the monitor to BB and back. `install.sh` copies it to `/usr/local/lib/bb`, because it runs as root |
| `install.sh` | Sets all of this up, or removes it |
