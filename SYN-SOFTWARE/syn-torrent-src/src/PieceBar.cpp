#include "PieceBar.h"

#include "Syn.h"

#include <QPainter>

PieceBar::PieceBar(QWidget *parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QSize PieceBar::sizeHint() const { return QSize(400, fontMetrics().height() * 2 + 30); }

void PieceBar::setTorrent(const TorrentRow *row) {
  m_has = row != nullptr;
  if (row) m_row = *row;
  update();
}

void PieceBar::paintEvent(QPaintEvent *) {
  QPainter p(this);
  const Syn c = Syn::from(palette());
  p.fillRect(rect(), c.bg);
  const int fh = fontMetrics().height();
  const QRect textRow(8, 4, width() - 16, fh + 2);
  const QRect bar(8, textRow.bottom() + 3, width() - 16, height() - textRow.bottom() - 9);

  p.setPen(c.border);
  p.fillRect(bar, c.bgAlt);
  p.drawRect(bar.adjusted(0, 0, -1, -1));
  if (!m_has) {
    p.drawText(textRow, Qt::AlignLeft | Qt::AlignVCenter, tr("NO TORRENT SELECTED"));
    return;
  }

  const bool error = m_row.state == TorrentRow::Error;
  const bool idle = m_row.state == TorrentRow::Paused || m_row.state == TorrentRow::Queued;
  const QColor fill = error ? c.urgent : idle ? c.border : c.accent;

  // Left: the name. Right: how far, how much, how fast, how long.
  QStringList facts;
  facts << QStringLiteral("%1%").arg(m_row.progress * 100.0, 0, 'f', 2);
  if (m_row.size > 0) facts << tr("%1 of %2").arg(fmtSize(m_row.done), fmtSize(m_row.size));
  if (m_row.down > 0) facts << QStringLiteral("↓ ") + fmtRate(m_row.down);
  if (m_row.up > 0) facts << QStringLiteral("↑ ") + fmtRate(m_row.up);
  if (m_row.eta >= 0) facts << tr("ETA %1").arg(fmtEta(m_row.eta));
  facts << m_row.stateText();
  const QString right = facts.join(QStringLiteral("  ·  "));
  QFont bold = font();
  bold.setBold(true);
  p.setFont(bold);
  p.setPen(error ? c.urgent : c.accent);
  p.drawText(textRow, Qt::AlignRight | Qt::AlignVCenter, right);
  const int rightW = QFontMetrics(bold).horizontalAdvance(right) + 16;
  p.setPen(c.text);
  p.drawText(textRow.adjusted(0, 0, -rightW, 0), Qt::AlignLeft | Qt::AlignVCenter,
             QFontMetrics(bold).elidedText(m_row.name, Qt::ElideMiddle, textRow.width() - rightW));

  const QRect in = bar.adjusted(2, 2, -2, -2);
  const std::size_t n = m_row.pieces.size();
  if (n == 0) {
    // No piece map yet (a magnet link still fetching its metadata).
    p.fillRect(in.left(), in.top(), int(in.width() * m_row.progress), in.height(), fill);
    return;
  }
  for (int x = 0; x < in.width(); ++x) {
    const std::size_t from = std::size_t(x) * n / std::size_t(in.width());
    std::size_t to = std::size_t(x + 1) * n / std::size_t(in.width());
    if (to <= from) to = from + 1;
    std::size_t have = 0;
    for (std::size_t i = from; i < to && i < n; ++i) have += m_row.pieces[i] ? 1 : 0;
    if (have == 0) continue;
    QColor col = fill;
    col.setAlphaF(0.25 + 0.75 * double(have) / double(to - from));
    p.fillRect(in.left() + x, in.top(), 1, in.height(), col);
  }
}
