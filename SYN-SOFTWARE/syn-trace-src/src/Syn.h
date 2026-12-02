// The SYN theme's colours, and how sizes, speeds and times are written.
//
// qt6ct fills the Qt palette from the active SYN theme (window = SYN_BG,
// base = SYN_BG_ALT, button = SYN_PANEL, light = SYN_PANEL_HOVER,
// highlight = SYN_ACCENT, mid = SYN_BORDER, text = SYN_TEXT), so most
// colours are palette roles. SYN_ACCENT_DIM and SYN_URGENT have no role:
// they are read from the theme file ~/.config/syn-os/current-theme names,
// and worked out from the accent where that can't be read.
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>

struct Syn {
  QColor bg, bgAlt, panel, hover, accent, accentDim, text, border, urgent;

  static Syn from(const QPalette &pal);
  // Read the theme file again: call when the palette changes.
  static void reload();
  // The palette qt6ct would make of the named theme, and that theme's
  // file read for the two extra colours from then on, whatever the
  // current theme is. For pictures of the window in a theme that isn't
  // the active one (--theme, test builds). False if there's no such theme.
  static bool useTheme(const QString &name, QPalette *out);
  // The same palette of the current theme, for where there's no qt6ct
  // to make it (Windows, where the theme is SYN-WIN's). False if no
  // theme can be found.
  static bool currentPalette(QPalette *out);
  // The files a theme switch rewrites: the one naming the current theme,
  // and the themes.
  static QStringList themeFiles();
};

QString fmtSize(qint64 bytes);
QString fmtRate(qint64 bytesPerSec);   // empty for 0
QString fmtMs(double ms);              // "12.3 ms"; empty for < 0

// An address and a name as they're shown. As they are, unless
// SYN_TRACE_MASK=1: then most of each address is hidden and names
// aren't shown, for pictures of the window.
QString showAddr(const QString &ip);
QString showName(const QString &name);
