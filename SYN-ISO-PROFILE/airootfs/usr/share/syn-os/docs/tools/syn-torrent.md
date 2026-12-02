# SYN-TORRENT

Magnet links and torrents, with every peer on a map of the world.

## Getting there

Open SYN-TORRENT from the main menu, or click a magnet link in a browser:
it opens asking where to save. `syn-torrent LINK` from a terminal does
the same.

## Adding something

Press **+ MAGNET** (or `Ctrl+N`), paste the link or pick a `.torrent`
file, choose the folder, and press Add. If a magnet link is already
copied, `Ctrl+V` adds it straight away to the last folder you used. You
can also drop a link or a `.torrent` file on the window.

## What you're looking at

- **The list** at the top: each torrent with its progress bar, speeds,
  peers, and how long is left.
- **The piece bar** under it: the selected torrent's download, drawn
  piece by piece, so you can see which parts of the file have arrived.
- **The peer map**: a dot wherever your peers are, bigger where there are
  more, each joined to you by a line. A line lights up and moves while
  data is flowing on it. Hover a dot to see who is there. Beside the map:
  your peers counted by country, and your speed over the last two minutes.
- **The peer list**: each peer's country, city, address, program, and
  speeds. Click a heading to sort by it. Click a peer and its dot on the
  map gets a ring.

Select one torrent to see just its peers. With none selected you see
everyone's.

## Keys

- `Space` pauses or resumes the selected torrents.
- `Delete` removes them. It asks first, and keeps your files unless you
  choose the button that deletes them.
- `Ctrl+O`, or a double click, opens the folder a torrent saves to.

## Where peers are

Peers are placed with a GeoIP database kept on your machine: no address
is sent anywhere to be looked up. If there isn't one yet, the map says
so. Press **GEOIP** to fetch one (DB-IP City Lite, about 60 MB); it asks
before downloading. With a city database each peer sits at its city.

## Closing it

Closing the window stops the transfers. Everything is remembered: open
it again and the list is as you left it, and carries on.

It follows your theme, and changes with it while it's running.
