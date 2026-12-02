# SYN-TRACE

What your machine is connected to, and the route each connection takes,
on a map of the world.

## Getting there

Open SYN-TRACE from the main menu, or run `syn-trace`. It starts
watching straight away. It needs no password.

It is a monitor: it shows the connections your machine already has.
There is nowhere to type in a host to look up.

## What you're looking at

- **The list** on the left: every host you're connected to. Which
  program is talking to it, where it is, how many hops away, how quickly
  it answers, and how much is moving each way. A host you're no longer
  connected to goes grey, then leaves after a minute.
- **The map**: you are the box marked YOU. Each host is a dot. Each
  line is a route, drawn through the places the routers on the way
  really are, not straight from you to the host. A line lights up and
  moves while data is flowing on it.
- **Under the map**: your speed over the last two minutes, and how long
  each hop of the selected route takes to answer.
- **The hops** at the bottom right: the selected route as a list, one
  router per line, with its address, name, place, whose network it is,
  and its answer times.

## Following one route

Click a host in the list, or its dot on the map. Its route is drawn
heavy with the hops numbered, the map moves to fit it, and it is checked
again every second, so you can watch a slow or lossy hop. Click a
numbered hop to find it in the list. `Esc` selects nothing again.

## Keys

- Mouse wheel zooms the map, dragging moves it.
- `F`, or a double click, fits the selected route. `W` shows the world.
- `F5` traces the selected route again from the start.
- `Space` pauses everything.
- `M` turns the sound on and off.

## What you hear

A blip when your machine connects to a new host. Select a host and its
route is heard as it's found: a tick for each hop, each a little higher
than the last, then two notes when the host itself answers. `F5` plays
it again from the start. A low note means the host never answers; a low
thud means it missed one. The **SOUND** button silences all of it.

## The buttons

- **AUTO**: trace the route to every host as it appears. Turn it off
  and only the host you select is traced.
- **NAMES**: look up the name of each address. This asks your DNS
  server; turn it off and nothing is asked.
- **GEOIP**: fetch the databases that say where an address is and whose
  network it's on (about 70 MB). It asks before downloading. If
  SYN-TORRENT has already fetched one, SYN-TRACE uses that.

## Things that look odd but aren't

- **A `?` after a place** means the database's answer is impossible:
  the reply came back too quickly to have come from there. That hop
  isn't drawn there.
- **`7+` hops** means the host doesn't answer probes. The route is drawn
  as far as it's known, then dotted to where the host is.
- **Hollow numbered dots** are routers with no known place, drawn
  between their neighbours. Routers that never answer aren't drawn.
- **"Not on the map"** counts hosts with no place: your own network,
  a VPN, or one marked `?`.
- **Some traffic isn't counted.** Speeds and totals are for TCP. UDP
  connections (some video calls and browsers, WireGuard) are listed
  without them.

## What it sends

It reads your connections from the system; it doesn't capture your
traffic. To find a route it sends small ping packets toward hosts you
are already connected to, as `traceroute` does. Places are looked up in
a database on your machine, not online. Nothing is saved when you close
it.

It follows your theme, and changes with it while it's running.

## On Windows

The same program builds for Windows from the same source
(`build-windows.sh` on SYN-OS, `build-windows.ps1` on Windows): a folder
with `syn-trace.exe` to copy anywhere. There it shows TCP connections
only, counts bytes only when started as an administrator, and takes its
theme from SYN-WIN. See the README in `SYN-SOFTWARE/syn-trace-src`.
