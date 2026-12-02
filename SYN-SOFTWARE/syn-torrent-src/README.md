# SYN-TORRENT

Magnet links and torrents, in the SYN theme, with every peer on a map.

![SYN-TORRENT downloading, SYN-OS-GREEN](screenshots/green.png)

It wears whichever SYN theme is active, and changes with it while it runs:

| | |
|---|---|
| ![SYN-OS-BLUE](screenshots/blue.png) SYN-OS-BLUE | ![SYN-OS-HALO-CRIMSON](screenshots/halo-crimson.png) SYN-OS-HALO-CRIMSON |
| ![SYN-OS-PURPLE](screenshots/purple.png) SYN-OS-PURPLE, a wider window: the boxes move beside the map | ![SYN-OS-FLATLINE-LIGHT-SKY](screenshots/flatline-light-sky.png) SYN-OS-FLATLINE-LIGHT-SKY |

The pictures are a real download of the Arch Linux ISO, with most of each
peer's address hidden.

```
syn-torrent [--save-path DIR] [MAGNET-LINK | FILE.torrent ...]
```

Qt 6 for the window, libtorrent-rasterbar for BitTorrent, libmaxminddb
for where an address is.

## The window

- **The torrents**, top: name, a progress bar, size, speeds, peers and
  seeds, time left, state.
- **The piece bar**, under them: the selected torrent's download, piece
  by piece. Each column of pixels is as bright as the share of its pieces
  that are had, so what's missing shows where it is in the file.
- **The peer map**: a node where the peers are, sized by how many, a line
  from each to this machine. A line carrying data is lit and its dashes
  run the way the data does. Beside it, the peers counted by country and
  the throughput of the last two minutes. Hover a node for who is there.
- **The peers**: country, city, address, client, flags, how much of the
  torrent each has, speeds and totals. Click a heading to sort; click a
  peer and its node on the map is ringed.

One torrent selected shows its peers; none or several shows everyone's.

| Key | Does |
|---|---|
| `Ctrl+N` | Add a magnet link or a .torrent file |
| `Ctrl+V` | Add the magnet link that's copied |
| `Space` | Pause / resume the selected torrents |
| `Delete` | Remove them (asks; deleting the files is a separate button) |
| `Ctrl+O`, double click | Open where the torrent saves |
| `Ctrl+Q` | Quit |

Magnet links and .torrent files can also be dropped on the window, and
the `.desktop` file registers it for `magnet:` links, so a link clicked
in a browser opens the add dialog. One instance runs: a second
`syn-torrent LINK` hands the link to the window that's there and leaves.

Peer flags: `D`/`d` downloading from it / want to but choked, `U`/`u`
uploading to it / it wants but choked, `S` seed, `I` it connected to us,
`E` encrypted, `P` uTP, `X` snubbed.

## Colours

Every colour is a Qt palette role, which qt6ct fills from the active SYN
theme, the same as SYN-SHELL: a theme switch recolours the window as it
runs. `SYN_ACCENT_DIM` and `SYN_URGENT` have no palette role and are read
from the theme file `~/.config/syn-os/current-theme` names (`src/Syn.h`).

## GeoIP

Any MaxMind-format database (`.mmdb`) works. The first found is used, a
city one before a country one:

1. `$SYN_TORRENT_GEOIP`
2. `~/.local/share/syn-torrent/*.mmdb`
3. `/usr/share/GeoIP`, `/var/lib/GeoIP`
4. qBittorrent's copy, `~/.local/share/qBittorrent/GeoDB`

A city database (GeoLite2-City, DB-IP City Lite) puts each peer at its
city. A country database puts every peer of a country at one point in
the middle of it. With none, the map says so and the **GEOIP** button
fetches DB-IP's City Lite (about 60 MB down, 130 MB on disk; CC BY 4.0,
db-ip.com) into `~/.local/share/syn-torrent`. Nothing is fetched unless
that button is pressed and confirmed. No address is ever sent anywhere
to be looked up: the database is read on this machine.

"YOU" on the map is this machine's public address as peers and trackers
report it, looked up in the same database.

## What it keeps

Under `~/.local/share/syn-torrent`:

- `resume/<info-hash>.fastresume`: one per torrent. What it is, where it
  saves, which pieces are had. Written when a torrent is added, every
  minute, and on quitting, so the list comes back as it was.
- `session.state`: the DHT routing table.

Window size and the last save folder are in
`~/.config/syn-os/syn-torrent.conf`.

## Building

```
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Needs `qt6-base`, `libtorrent-rasterbar`, `libmaxminddb`, `zlib`, and
`boost` to build (libtorrent's headers include it). `-DSYN_TORRENT_TEST=ON`
adds what the pictures here were taken with: `--shot FILE` saves a
picture of the window and leaves (`--shot-after SECONDS`, `--shot-size
WxH`), `--theme NAME` draws in a SYN theme that isn't the active one,
and `SYN_TORRENT_MASK=1` hides most of each peer's address. With
`QT_QPA_PLATFORM=offscreen` no window shows.

## The map data

`resources/world.txt` is made by `tools/make-world.py` from Natural Earth
(public domain): the 1:110m coastlines, and a point and a name per
country from the 1:50m countries.

## Source

| File | What |
|---|---|
| `src/Engine.*` | The libtorrent session: torrents, peers, resume data |
| `src/GeoIp.*` | Address to country, city and a point |
| `src/World.*` | Coastlines and country points |
| `src/MapView.*` | The peer map, countries and throughput |
| `src/PieceBar.*` | The selected torrent's piece bar |
| `src/Models.*` | The two tables and the progress bar in their cells |
| `src/MainWindow.*` | The window, the add dialog, the GeoIP fetch |
| `src/Syn.*` | Theme colours; how sizes, speeds and times are written |
