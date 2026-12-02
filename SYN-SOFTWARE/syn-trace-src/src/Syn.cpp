#include "Syn.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>

namespace {
bool g_loaded = false;
QColor g_accentDim, g_urgent;

QString g_forced;   // useTheme()'s, instead of the current theme

QString themeDir() { return QDir::homePath() + QStringLiteral("/.config/syn-os/"); }

// A theme file's colours by key (SYN_BG, SYN_ACCENT, ...).
QHash<QString, QColor> readTheme(const QString &name) {
  QHash<QString, QColor> out;
  QFile theme(themeDir() + QStringLiteral("themes/") + name + QStringLiteral(".theme"));
  if (name.isEmpty() || !theme.open(QIODevice::ReadOnly)) return out;
  static const QRegularExpression line(QStringLiteral("^(SYN_[A-Z_]+)=\"(#[0-9a-fA-F]{6})\""));
  while (!theme.atEnd()) {
    const auto m = line.match(QString::fromUtf8(theme.readLine()));
    if (m.hasMatch()) out.insert(m.captured(1), QColor(m.captured(2)));
  }
  return out;
}

void loadExtras() {
  g_loaded = true;
  g_accentDim = g_urgent = QColor();
  QString name = g_forced;
  if (name.isEmpty()) {
    QFile cur(themeDir() + QStringLiteral("current-theme"));
    if (!cur.open(QIODevice::ReadOnly)) return;
    name = QString::fromUtf8(cur.readAll()).trimmed();
  }
  const auto colours = readTheme(name);
  g_accentDim = colours.value(QStringLiteral("SYN_ACCENT_DIM"));
  g_urgent = colours.value(QStringLiteral("SYN_URGENT"));
}
}  // namespace

bool Syn::useTheme(const QString &name, QPalette *out) {
  const auto c = readTheme(name);
  if (!c.contains(QStringLiteral("SYN_BG")) || !c.contains(QStringLiteral("SYN_ACCENT"))) return false;
  g_forced = name;
  loadExtras();
  const QColor bg = c.value(QStringLiteral("SYN_BG")), text = c.value(QStringLiteral("SYN_TEXT"));
  const QColor border = c.value(QStringLiteral("SYN_BORDER"));
  QPalette p;
  for (auto role : {QPalette::Window, QPalette::ToolTipBase}) p.setColor(role, bg);
  for (auto role : {QPalette::Base, QPalette::AlternateBase}) p.setColor(role, c.value(QStringLiteral("SYN_BG_ALT")));
  for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
    p.setColor(role, text);
  p.setColor(QPalette::Button, c.value(QStringLiteral("SYN_PANEL")));
  p.setColor(QPalette::Light, c.value(QStringLiteral("SYN_PANEL_HOVER")));
  p.setColor(QPalette::Highlight, c.value(QStringLiteral("SYN_ACCENT")));
  p.setColor(QPalette::HighlightedText, QColor(Qt::white));
  for (auto role : {QPalette::Mid, QPalette::Dark, QPalette::Midlight, QPalette::PlaceholderText})
    p.setColor(role, border);
  p.setColor(QPalette::Shadow, bg);
  for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
    p.setColor(QPalette::Disabled, role, border);
  *out = p;
  return true;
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
