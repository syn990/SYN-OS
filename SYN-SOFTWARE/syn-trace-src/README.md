# SYN-TRACE

This machine's connections, and the route each one takes, on a map.

![SYN-TRACE, SYN-OS-GREEN](screenshots/green.png)

A monitor, not a lookup tool: there is nowhere to type a host in. It
lists what this machine is connected to right now, traces the route to
each of those hosts the way `traceroute` does, and draws the routes
through where each router on the way actually is. The lines on the map
are the hops, in order, not a straight line from here to there.

It wears whichever SYN theme is active, and changes with it while it runs:

![SYN-OS-BLUE](screenshots/blue.png)

The pictures have most of each address hidden.

```
syn-trace
```

Qt 6 for the window, libmaxminddb for where an address is. The
connections and the probes are the kernel's own interfaces: no capture
library, and no root.

## The window

- **The hosts**, left: every address this machine has a connection to.
  The program that owns the connection, the host's name or address,
  where it is, how many hops away, how long it takes to answer, what is
  moving each way now, and the total since it was first seen. A host
  whose connections have closed goes grey and leaves after a minute.
  Click a heading to sort.
- **The map**: a dot for every host that has a place, this machine
  marked YOU, and each traced route as a line through its hops. A route
  carrying data is lit and its dashes run the way the data does. Select a
  host and its route is drawn heavy, the hops numbered and named by city
  where the city changes. Hops at the same spot are one node ("3–7").
- **Throughput**: all TCP traffic, the last two minutes.
- **Answer time by hop**: the selected route, a line through each hop's
  average, a bar from its best to its worst, a cross for a hop that
  never answers, red for one that lost its last probe.
- **The hops**, bottom right: the selected route as a list. Address,
  name, where, whose network, how many probes were lost, and the last,
  average and best answer times.

| Key | Does |
|---|---|
| click a host, or its dot | Select it: its route is probed every second |
| `Esc` | Select nothing |
| wheel, drag | Zoom and move the map |
| `F`, double click | Fit the selected route |
| `W` | The whole world |
| `F5` | Trace the selected route again from nothing |
| `Space` | Pause: nothing read, nothing sent |
| `M` | Sound on / off |
| `Ctrl+Q` | Quit |

**AUTO** traces every host as it appears (three at a time, three probes
a hop). Off, only the selected host is traced. **NAMES** asks the
system's DNS for the name of each address; off, nothing is asked.

One instance runs: started again, it raises the window that's there.

## Sound

**SOUND** (`M`) is on to begin with. A blip when a host appears, a
fainter falling one when it leaves the list. For the selected route: a
tick as each hop is found, a semitone higher per hop, so a route is
heard climbing away (`F5` plays it again from the start); two notes
when the host itself answers; a low note if it never does, and a low
thud when a host that does answer misses a probe. Other hosts' routes
finishing are a faint high tick. Events that come together are played
one after another; forty hosts appearing at once are one blip.

The tones are made by the program and played with PipeWire's `pw-play`
(`paplay` or `aplay` where that isn't installed; with none, the button
is off). `volume=0..100` in `~/.config/syn-os/syn-trace.conf` sets how
loud, 50 unless it says.

## What it reads and what it sends

- **Connections** come from the kernel's socket list
  (`NETLINK_SOCK_DIAG`, what `ss` reads): every TCP connection and every
  connected UDP socket. Byte counts are TCP's own (`tcp_info`), so UDP
  (QUIC, WireGuard) is listed but its traffic isn't counted. The program
  is found through `/proc/<pid>/fd`, which shows this user's programs
  only; another user's connection has no program named. Nothing is
  captured off the wire.
- **Probes** are ICMP echo with a rising hop limit, sent on an
  unprivileged "ping" socket (`net.ipv4.ping_group_range`); each
  router's "time exceeded" is read from the socket's error queue. Where
  the kernel doesn't allow ping sockets it falls back to UDP to
  traceroute's ports, read the same way. IPv4 and IPv6. Only hosts this
  machine already has a connection to are probed.
- **Names** are reverse DNS lookups through the system resolver, which
  therefore sees the addresses. NAMES off stops that.
- Nothing else leaves the machine. Places and networks are looked up in
  databases on disk.

## Reading the map honestly

- A router's place is the GeoIP database's opinion, and for routers it
  is often wrong (filed under the owner's head office; anycast). So each
  place is checked against physics: an answer that came back in *t* ms
  can't be from further than about *t* × 100 km. A hop or host that
  fails is marked `?`, and isn't drawn where the database says.
- A hop with no place (a private address, one marked `?`) is drawn
  hollow, part way between the placed hops either side. A hop that never
  answers isn't drawn; the numbers skip it.
- Many hosts don't answer probes. Their route is drawn as far as it is
  known, then dotted to where the host is. The list shows `7+`.
- Hosts on private addresses (the LAN, Tailscale, a VPN) are listed and
  traced but have no place in the world: "not on the map".
- "YOU" is where the database puts a public address this machine itself
  has (IPv6, usually). With none, it is the nearest router that has a
  place. To set it, put `home=LAT,LON` in
  `~/.config/syn-os/syn-trace.conf`.

## GeoIP

Any MaxMind-format databases (`.mmdb`) work: one for places (a city
database, or a country one), and optionally one for networks (the file
with `asn` in its name). The first found of each is used:

1. `$SYN_TRACE_GEOIP`, `$SYN_TRACE_ASN`
2. `~/.local/share/syn-trace/*.mmdb`
3. SYN-TORRENT's, `~/.local/share/syn-torrent/*.mmdb`
4. `/usr/share/GeoIP`, `/var/lib/GeoIP`

With none, the map says so. **GEOIP** fetches DB-IP's City Lite and ASN
Lite (about 70 MB down, 140 MB on disk; CC BY 4.0, db-ip.com) into
`~/.local/share/syn-trace`. Nothing is fetched unless that button is
pressed and confirmed.

## What it keeps

Window size and the AUTO, NAMES and SOUND buttons, in
`~/.config/syn-os/syn-trace.conf`. No history of connections is written
anywhere.

## Building

```
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Needs `qt6-base`, `libmaxminddb`, `zlib`; `pw-play` (pipewire) at run time
for sound. `-DSYN_TRACE_TEST=ON` adds what the
pictures here were taken with: `--shot FILE` saves a picture of the
window and leaves (`--shot-after SECONDS`, `--shot-size WxH`), and
`--theme NAME` draws in a SYN theme that isn't the active one.
`SYN_TRACE_MASK=1` hides most of each address and all names. With
`QT_QPA_PLATFORM=offscreen` no window shows.

## Windows

The same window, built from the same source; what Linux is asked for the
connections and the probes, Windows is asked its own way
(`src/Conns_win.cpp`, `src/Tracer_win.cpp`).

```
.\build-windows.ps1 -Zip        # on Windows, with MSYS2
./build-windows.sh -z            # on SYN-OS, the same toolchain under wine
```

Either leaves a folder with `syn-trace.exe` and every DLL it needs; copy
it anywhere and run it. No installer, no administrator.

What differs:

- **TCP only.** Windows lists UDP sockets without who they talk to, so
  there are no UDP hosts.
- **Bytes need an administrator.** A connection's byte counters are
  theirs alone; started as one, ↓ ↑ and TOTAL count from when SYN-TRACE
  first sees a connection. Started normally those columns stay empty and
  the list isn't ordered by traffic.
- **Probes** are ICMP echoes through Windows' own ICMP service (what
  `tracert` uses).
- **Theme and font** come from SYN-WIN, found as SYN-SHELL finds it
  (`%SYN_WIN_SHELL%`, else `%USERPROFILE%\SYN-WIN\shell`), and follow a
  theme switch; without SYN-WIN it wears Qt's own colours.
- **Settings** are in `%APPDATA%\syn-os\syn-trace.ini`, the databases in
  `%LOCALAPPDATA%\syn-trace`.
- **Sound** is played by Windows itself, one tone after another.

Under wine the build runs and draws, lists wine's own connections and
counts hops, but wine reports every hop as the destination's address, so
routes have only been seen whole on Linux. It has not yet been run on a
real Windows.

## The map data

`resources/world.txt` is made by `tools/make-world.py` from Natural Earth
(public domain): the 1:110m coastlines, and a point and a name per
country from the 1:50m countries.

## Source

| File | What |
|---|---|
| `src/Conns.*` | The kernel's socket list: connections, bytes, owners (`Conns_win.cpp`: Windows' TCP table) |
| `src/Tracer.*` | One route: the probes, a thread per route (`Tracer_win.cpp`: Windows' ICMP service) |
| `src/Engine.*` | Hosts from connections, which routes run, the place check |
| `src/GeoIp.*` | Address to place and to network |
| `src/World.*` | Coastlines and country points |
| `src/MapView.*` | The map, throughput, answer time by hop |
| `src/Sound.*` | The tones, and playing them |
| `src/Models.*` | The two tables |
| `src/MainWindow.*` | The window, the GeoIP fetch |
| `src/Syn.*` | Theme colours; how sizes, speeds and times are written |
