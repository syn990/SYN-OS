#include "Syn.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>

namespace {
bool g_loaded = false;
QColor g_accentDim, g_urgent;

QString g_forced;   // useTheme()'s, instead of the current theme

// The folder the themes are in and the file naming the current one.
// SYN-OS: ~/.config/syn-os/themes and current-theme beside it. Windows:
// SYN-WIN's shell (themes\ and .state\current-theme), found as SYN-SHELL
// finds it: %SYN_WIN_SHELL%, else %USERPROFILE%\SYN-WIN\shell, else
// %USERPROFILE%\SYN-OS-WINDOWS; "" for both when there is none.
#ifdef Q_OS_WIN
QString winRoot() {
  const QString env = qEnvironmentVariable("SYN_WIN_SHELL");
  if (!env.isEmpty()) return QDir::fromNativeSeparators(env);
  for (const QString &dir : {QDir::homePath() + QStringLiteral("/SYN-WIN/shell"),
                             QDir::homePath() + QStringLiteral("/SYN-OS-WINDOWS")})
    if (QFileInfo::exists(dir + QStringLiteral("/.state/current-theme"))) return dir;
  return QString();
}
QString themesDir() {
  const QString root = winRoot();
  return root.isEmpty() ? QString() : root + QStringLiteral("/themes/");
}
QString currentFile() {
  const QString root = winRoot();
  return root.isEmpty() ? QString() : root + QStringLiteral("/.state/current-theme");
}
#else
QString themesDir() { return QDir::homePath() + QStringLiteral("/.config/syn-os/themes/"); }
QString currentFile() { return QDir::homePath() + QStringLiteral("/.config/syn-os/current-theme"); }
#endif

// A file's text without the byte-order mark Windows PowerShell starts
// one with.
QString readText(QFile &f) {
  QString text = QString::fromUtf8(f.readAll());
  if (text.startsWith(QChar(0xFEFF))) text.remove(0, 1);
  return text;
}

QString currentName() {
  QFile cur(currentFile());
  if (cur.fileName().isEmpty() || !cur.open(QIODevice::ReadOnly)) return QString();
  return readText(cur).trimmed();
}

// A theme file's colours by key (SYN_BG, SYN_ACCENT, ...).
QHash<QString, QColor> readTheme(const QString &name) {
  QHash<QString, QColor> out;
  const QString dir = themesDir();
  QFile theme(dir + name + QStringLiteral(".theme"));
  if (dir.isEmpty() || name.isEmpty() || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
      !theme.open(QIODevice::ReadOnly))
    return out;
  static const QRegularExpression line(QStringLiteral("^\\s*(SYN_[A-Z_]+)=\"(#[0-9a-fA-F]{6})\""));
  const QStringList lines = readText(theme).split(QLatin1Char('\n'));
  for (const QString &l : lines) {
    const auto m = line.match(l);
    if (m.hasMatch()) out.insert(m.captured(1), QColor(m.captured(2)));
  }
  return out;
}

void loadExtras() {
  g_loaded = true;
  g_accentDim = g_urgent = QColor();
  const auto colours = readTheme(g_forced.isEmpty() ? currentName() : g_forced);
  g_accentDim = colours.value(QStringLiteral("SYN_ACCENT_DIM"));
  g_urgent = colours.value(QStringLiteral("SYN_URGENT"));
}

// The palette qt6ct makes of a theme: SYN-OS's qt6ct-colors template,
// role by role in QPalette::ColorRole order (WindowText ..
// PlaceholderText); the last is the accent at half alpha.
bool paletteOf(const QHash<QString, QColor> &theme, QPalette *out) {
  if (!theme.contains(QStringLiteral("SYN_BG")) || !theme.contains(QStringLiteral("SYN_ACCENT"))) return false;
  static const char *const active[] = {
      "SYN_TEXT", "SYN_PANEL", "SYN_PANEL_HOVER", "SYN_PANEL", "SYN_BG_ALT", "SYN_BORDER",
      "SYN_TEXT", "SYN_TEXT", "SYN_TEXT", "SYN_BG_ALT", "SYN_BG", "SYN_BG_ALT",
      "SYN_ACCENT", "SYN_TEXT", "SYN_ACCENT", "SYN_ACCENT_DIM", "SYN_BG_ALT", "SYN_TEXT",
      "SYN_BG_ALT", "SYN_TEXT", "SYN_ACCENT",
  };
  static const char *const disabled[] = {
      "SYN_BORDER", "SYN_PANEL", "SYN_PANEL_HOVER", "SYN_PANEL", "SYN_BG_ALT", "SYN_BORDER",
      "SYN_BORDER", "SYN_BORDER", "SYN_BORDER", "SYN_BG_ALT", "SYN_BG", "SYN_BG_ALT",
      "SYN_ACCENT_DIM", "SYN_BORDER", "SYN_ACCENT_DIM", "SYN_ACCENT_DIM", "SYN_BG_ALT", "SYN_BORDER",
      "SYN_BG_ALT", "SYN_BORDER", "SYN_ACCENT",
  };
  QPalette pal;
  for (int r = 0; r < 21; ++r) {
    const auto role = QPalette::ColorRole(r);
    if (role == QPalette::NoRole) continue;
    QColor a = theme.value(QLatin1String(active[r])), d = theme.value(QLatin1String(disabled[r]));
    if (role == QPalette::PlaceholderText) {
      a.setAlpha(0x80);
      d.setAlpha(0x80);
    }
    pal.setColor(QPalette::Active, role, a);
    pal.setColor(QPalette::Inactive, role, a);
    pal.setColor(QPalette::Disabled, role, d);
  }
  // A 21-colour scheme has no accent of its own: it's the highlight.
  for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
    pal.setColor(group, QPalette::Accent, pal.color(group, QPalette::Highlight));
  *out = pal;
  return true;
}
}  // namespace

bool Syn::useTheme(const QString &name, QPalette *out) {
  if (!paletteOf(readTheme(name), out)) return false;
  g_forced = name;
  loadExtras();
  return true;
}

bool Syn::currentPalette(QPalette *out) { return paletteOf(readTheme(currentName()), out); }

QStringList Syn::themeFiles() {
  QStringList files;
  const QString dir = themesDir();
  if (dir.isEmpty()) return files;
  files << currentFile();
  const QStringList themes = QDir(dir).entryList({QStringLiteral("*.theme")});
  for (const QString &t : themes) files << dir + t;
  return files;
}

void Syn::reload() { loadExtras(); }

Syn Syn::from(const QPalette &pal) {
  if (!g_loaded) loadExtras();
  Syn s;
  s.bg = pal.color(QPalette::Window);
  s.bgAlt = pal.color(QPalette::Base);
  s.panel = pal.color(QPalette::Button);
  s.hover = pal.color(QPalette::Light);
  s.accent = pal.color(QPalette::Highlight);
  s.text = pal.color(QPalette::Text);
  s.border = pal.color(QPalette::Mid);
  // Halfway from the accent to the background, where the theme can't say.
  s.accentDim = g_accentDim.isValid()
      ? g_accentDim
      : QColor((s.accent.red() + s.bg.red()) / 2, (s.accent.green() + s.bg.green()) / 2,
               (s.accent.blue() + s.bg.blue()) / 2);
  s.urgent = g_urgent.isValid() ? g_urgent : QColor(0xff, 0x55, 0x55);
  return s;
}

QString fmtSize(qint64 b) {
  static const char *const unit[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  double v = double(b);
  int u = 0;
  while (v >= 1024.0 && u < 4) { v /= 1024.0; ++u; }
  return QString::number(v, 'f', u == 0 ? 0 : (v < 10 ? 2 : 1)) + QLatin1Char(' ') + QLatin1String(unit[u]);
}

QString fmtRate(qint64 r) {
  return r <= 0 ? QString() : fmtSize(r) + QStringLiteral("/s");
}

QString fmtMs(double ms) {
  if (ms < 0) return QString();
  return QString::number(ms, 'f', ms < 100 ? 1 : 0) + QStringLiteral(" ms");
}

namespace {
bool masked() {
  static const bool on = qEnvironmentVariableIntValue("SYN_TRACE_MASK") == 1;
  return on;
}
}  // namespace

QString showAddr(const QString &ip) {
  if (!masked()) return ip;
  if (ip.contains(QLatin1Char(':'))) return ip.section(QLatin1Char(':'), 0, 1) + QStringLiteral(":…");
  return ip.section(QLatin1Char('.'), 0, 1) + QStringLiteral(".x.x");
}

QString showName(const QString &name) { return masked() ? QString() : name; }
