#include "Engine.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QUrl>

#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/bdecode.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/peer_info.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/session_stats.hpp>
#include <libtorrent/torrent_flags.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/write_resume_data.hpp>

#include <chrono>
#include <future>
#include <thread>
#include <sstream>

namespace lt = libtorrent;

namespace {

QString hashOf(const lt::torrent_handle &h) {
  std::ostringstream o;
  o << h.info_hashes().get_best();
  return QString::fromStdString(o.str());
}

QString hashOf(const lt::info_hash_t &ih) {
  std::ostringstream o;
  o << ih.get_best();
  return QString::fromStdString(o.str());
}

// What a torrent is called before its first status: the name it was
// added with (a magnet link's dn=), or its info-hash.
QString nameOf(const lt::add_torrent_params &atp) {
  if (atp.ti && !atp.ti->name().empty()) return QString::fromStdString(atp.ti->name());
  if (!atp.name.empty()) return QString::fromStdString(atp.name);
  return hashOf(atp.info_hashes);
}

// The letters in the peer table's Flags column (the README lists them).
QString peerFlags(const lt::peer_info &p) {
  QString f;
  using pi = lt::peer_info;
  if ((p.flags & pi::interesting) && !(p.flags & pi::remote_choked)) f += QLatin1Char('D');
  else if (p.flags & pi::interesting) f += QLatin1Char('d');
  if ((p.flags & pi::remote_interested) && !(p.flags & pi::choked)) f += QLatin1Char('U');
  else if (p.flags & pi::remote_interested) f += QLatin1Char('u');
  if (p.flags & pi::seed) f += QLatin1Char('S');
  if (!(p.flags & pi::outgoing_connection)) f += QLatin1Char('I');
  if (p.flags & (pi::rc4_encrypted | pi::plaintext_encrypted)) f += QLatin1Char('E');
  if (p.flags & pi::utp_socket) f += QLatin1Char('P');
  if (p.flags & pi::snubbed) f += QLatin1Char('X');
  return f;
}

}  // namespace

QString TorrentRow::stateText() const {
  switch (state) {
    case Checking: return QStringLiteral("CHECKING");
    case Metadata: return QStringLiteral("METADATA");
    case Downloading: return QStringLiteral("DOWNLOADING");
    case Finished: return QStringLiteral("FINISHED");
    case Seeding: return QStringLiteral("SEEDING");
    case Paused: return QStringLiteral("PAUSED");
    case Queued: return QStringLiteral("QUEUED");
    case Error: return QStringLiteral("ERROR");
  }
  return QString();
}

Engine::Engine(const QString &dataDir, GeoIp *geo, QObject *parent)
    : QObject(parent), m_dataDir(dataDir), m_geo(geo) {
  QDir().mkpath(m_dataDir + QStringLiteral("/resume"));

  lt::session_params sp;
  QFile state(m_dataDir + QStringLiteral("/session.state"));
  if (state.open(QIODevice::ReadOnly)) {
    const QByteArray buf = state.readAll();
    try {
      sp = lt::read_session_params(lt::span<char const>(buf.constData(), buf.size()));
    } catch (const std::exception &) {
      sp = lt::session_params();
    }
  }
  sp.settings.set_str(lt::settings_pack::user_agent, "SYN-TORRENT/" SYN_TORRENT_VERSION);
  sp.settings.set_int(lt::settings_pack::stop_tracker_timeout, 2);
  sp.settings.set_int(lt::settings_pack::alert_mask,
                      lt::alert_category::status | lt::alert_category::error | lt::alert_category::storage);
  m_ses = std::make_unique<lt::session>(std::move(sp));
  m_dhtMetric = lt::find_metric_idx("dht.dht_nodes");

  const auto files = QDir(m_dataDir + QStringLiteral("/resume"))
                         .entryInfoList({QStringLiteral("*.fastresume")}, QDir::Files, QDir::Time | QDir::Reversed);
  for (const QFileInfo &fi : files) {
    QFile f(fi.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly)) continue;
    const QByteArray buf = f.readAll();
    lt::error_code ec;
    lt::add_torrent_params atp = lt::read_resume_data(lt::span<char const>(buf.constData(), buf.size()), ec);
    if (ec) continue;
    m_ses->async_add_torrent(std::move(atp));
  }

  connect(&m_timer, &QTimer::timeout, this, &Engine::tick);
  m_timer.start(1000);
  QTimer::singleShot(0, this, &Engine::tick);
}

Engine::~Engine() { shutdown(); }

QString Engine::resumeFile(const QString &id) const {
  return m_dataDir + QStringLiteral("/resume/") + id + QStringLiteral(".fastresume");
}

void Engine::writeResume(const QString &id, const std::vector<char> &buf) {
  QSaveFile f(resumeFile(id));
  if (!f.open(QIODevice::WriteOnly)) return;
  f.write(buf.data(), qint64(buf.size()));
  f.commit();
}

bool Engine::add(const QString &magnetOrFile, const QString &saveDir, QString *why) {
  const QString in = magnetOrFile.trimmed();
  lt::add_torrent_params atp;
  lt::error_code ec;
  if (in.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive)) {
    lt::parse_magnet_uri(in.toStdString(), atp, ec);
  } else {
    QString path = in;
    if (path.startsWith(QLatin1String("file://"))) path = QUrl(path).toLocalFile();
    if (!QFile::exists(path)) {
      if (why) *why = tr("Not a magnet link, and no such file: %1").arg(in);
      return false;
    }
    atp = lt::load_torrent_file(QFile::encodeName(path).toStdString(), ec, lt::load_torrent_limits{});
  }
  if (ec) {
    if (why) *why = QString::fromStdString(ec.message());
    return false;
  }
  QDir().mkpath(saveDir);
  atp.save_path = QFile::encodeName(saveDir).toStdString();
  // Written now as well as on the minute, so a magnet link added and
  // closed before its metadata arrives is still there next time.
  const QString id = hashOf(atp.info_hashes);
  if (!QFile::exists(resumeFile(id))) writeResume(id, lt::write_resume_data_buf(atp));
  m_ses->async_add_torrent(std::move(atp));
  return true;
}

int Engine::rowOf(const lt::torrent_handle &h) const {
  for (int i = 0; i < m_rows.size(); ++i)
    if (m_rows[i].handle == h) return i;
  return -1;
}

const TorrentRow *Engine::torrent(const QString &id) const {
  for (const TorrentRow &r : m_rows)
    if (r.id == id) return &r;
  return nullptr;
}

QList<PeerRow> Engine::peers(const QString &id) const {
  if (!id.isEmpty()) return m_peers.value(id);
  QList<PeerRow> all;
  for (const TorrentRow &r : m_rows) all << m_peers.value(r.id);
  return all;
}

// A torrent the session manages itself (auto_managed) is started and
// stopped by its queue; pausing by hand takes it out of the queue first,
// or the queue would start it again.
void Engine::pause(const QString &id) {
  if (const TorrentRow *r = torrent(id); r && r->handle.is_valid()) {
    r->handle.unset_flags(lt::torrent_flags::auto_managed);
    r->handle.pause();
    r->handle.save_resume_data(lt::torrent_handle::save_info_dict);
  }
}

void Engine::resume(const QString &id) {
  if (const TorrentRow *r = torrent(id); r && r->handle.is_valid()) {
    r->handle.clear_error();
    r->handle.set_flags(lt::torrent_flags::auto_managed);
    r->handle.resume();
    r->handle.save_resume_data(lt::torrent_handle::save_info_dict);
  }
}

void Engine::remove(const QString &id, bool deleteFiles) {
  const TorrentRow *r = torrent(id);
  if (!r) return;
  QFile::remove(resumeFile(id));
  if (r->handle.is_valid())
    m_ses->remove_torrent(r->handle, deleteFiles ? lt::session::delete_files : lt::remove_flags_t{});
}

int Engine::listenPort() const { return m_ses ? m_ses->listen_port() : 0; }

void Engine::tick() {
  if (m_stopped) return;
  m_ses->post_torrent_updates(lt::torrent_handle::query_pieces | lt::torrent_handle::query_name |
                              lt::torrent_handle::query_save_path);
  m_ses->post_session_stats();
  handleAlerts();
  refreshPeers();

  m_down = m_up = 0;
  for (const TorrentRow &r : m_rows) {
    m_down += r.down;
    m_up += r.up;
  }
  if (++m_ticks % 60 == 0) {
    for (const TorrentRow &r : m_rows)
      if (r.handle.is_valid())
        r.handle.save_resume_data(lt::torrent_handle::save_info_dict | lt::torrent_handle::only_if_modified);
  }
  emit updated();
}

void Engine::handleAlerts() {
  std::vector<lt::alert *> alerts;
  m_ses->pop_alerts(&alerts);
  for (lt::alert *a : alerts) handleAlert(a);
}

void Engine::handleAlert(lt::alert *a) {
  if (auto *st = lt::alert_cast<lt::state_update_alert>(a)) {
    for (const lt::torrent_status &s : st->status) {
      const int i = rowOf(s.handle);
      if (i < 0) continue;
      TorrentRow &r = m_rows[i];
      r.name = QString::fromStdString(s.name);
      if (r.name.isEmpty()) r.name = r.id;
      r.savePath = QFile::decodeName(s.save_path.c_str());
      r.size = s.total_wanted;
      r.done = s.total_wanted_done;
      r.uploaded = s.all_time_upload;
      r.progress = s.progress;
      r.down = s.download_payload_rate;
      r.up = s.upload_payload_rate;
      r.peers = s.num_peers;
      r.seeds = s.num_seeds;
      r.eta = (s.download_payload_rate > 0 && s.total_wanted > s.total_wanted_done)
                  ? (s.total_wanted - s.total_wanted_done) / s.download_payload_rate
                  : -1;
      r.error = s.errc ? QString::fromStdString(s.errc.message()) : QString();
      const bool paused = bool(s.flags & lt::torrent_flags::paused);
      const bool managed = bool(s.flags & lt::torrent_flags::auto_managed);
      if (s.errc) r.state = TorrentRow::Error;
      else if (paused) r.state = managed ? TorrentRow::Queued : TorrentRow::Paused;
      else switch (s.state) {
        case lt::torrent_status::downloading_metadata: r.state = TorrentRow::Metadata; break;
        case lt::torrent_status::downloading: r.state = TorrentRow::Downloading; break;
        case lt::torrent_status::finished: r.state = TorrentRow::Finished; break;
        case lt::torrent_status::seeding: r.state = TorrentRow::Seeding; break;
        default: r.state = TorrentRow::Checking; break;
      }
      r.pieces.assign(std::size_t(s.pieces.size()), false);
      for (int p = 0; p < s.pieces.size(); ++p)
        if (s.pieces.get_bit(lt::piece_index_t(p))) r.pieces[std::size_t(p)] = true;
    }
  } else if (auto *add = lt::alert_cast<lt::add_torrent_alert>(a)) {
    if (add->error) {
      emit message(add->error == lt::errors::duplicate_torrent
                       ? tr("Already in the list: %1").arg(nameOf(add->params))
                       : tr("Not added: %1").arg(QString::fromStdString(add->error.message())));
    } else if (rowOf(add->handle) < 0) {
      TorrentRow r;
      r.handle = add->handle;
      r.id = hashOf(add->handle);
      r.name = nameOf(add->params);
      r.savePath = QFile::decodeName(add->params.save_path.c_str());
      m_rows << r;
      emit listChanged();
    }
  } else if (auto *rem = lt::alert_cast<lt::torrent_removed_alert>(a)) {
    const QString id = hashOf(rem->info_hashes);
    for (int i = 0; i < m_rows.size(); ++i) {
      if (m_rows[i].id != id) continue;
      m_rows.removeAt(i);
      m_peers.remove(id);
      QFile::remove(resumeFile(id));
      emit listChanged();
      break;
    }
  } else if (auto *save = lt::alert_cast<lt::save_resume_data_alert>(a)) {
    // One asked for before a torrent was removed can answer after: it
    // would put the removed torrent back in the list next time.
    const QString id = hashOf(save->params.info_hashes);
    if (torrent(id)) writeResume(id, lt::write_resume_data_buf(save->params));
  } else if (auto *meta = lt::alert_cast<lt::metadata_received_alert>(a)) {
    if (meta->handle.is_valid()) meta->handle.save_resume_data(lt::torrent_handle::save_info_dict);
  } else if (auto *fin = lt::alert_cast<lt::torrent_finished_alert>(a)) {
    if (fin->handle.is_valid()) fin->handle.save_resume_data(lt::torrent_handle::save_info_dict);
    const int i = rowOf(fin->handle);
    if (i >= 0) emit message(tr("Finished: %1").arg(m_rows[i].name));
  } else if (auto *ext = lt::alert_cast<lt::external_ip_alert>(a)) {
    m_externalIp = QString::fromStdString(lt::address(ext->external_address).to_string());
  } else if (auto *stats = lt::alert_cast<lt::session_stats_alert>(a)) {
    if (m_dhtMetric >= 0) m_dhtNodes = int(stats->counters()[m_dhtMetric]);
  } else if (auto *ferr = lt::alert_cast<lt::file_error_alert>(a)) {
    emit message(tr("File error: %1").arg(QString::fromStdString(ferr->message())));
  }
}

void Engine::refreshPeers() {
  for (const TorrentRow &r : m_rows) {
    QList<PeerRow> out;
    std::vector<lt::peer_info> infos;
    try {
      if (r.handle.is_valid()) r.handle.get_peer_info(infos);
    } catch (const std::exception &) {
    }
    out.reserve(qsizetype(infos.size()));
    for (const lt::peer_info &p : infos) {
      if (p.flags & (lt::peer_info::connecting | lt::peer_info::handshake)) continue;
      PeerRow pr;
      pr.torrentId = r.id;
      const auto ep = p.remote_endpoint();
      pr.ip = QString::fromStdString(ep.address().to_string());
      pr.port = ep.port();
      pr.client = QString::fromStdString(p.client);
      pr.flags = peerFlags(p);
      pr.progress = p.progress;
      pr.down = p.payload_down_speed;
      pr.up = p.payload_up_speed;
      pr.totalDown = p.total_download;
      pr.totalUp = p.total_upload;
      pr.geo = m_geo->lookup(pr.ip);
      out << pr;
    }
    m_peers.insert(r.id, out);
  }
}

bool Engine::shutdown() {
  if (m_stopped) return m_clean;
  m_stopped = true;
  m_timer.stop();
  m_ses->pause();

  // Ask every torrent for its resume data, and wait (five seconds at the
  // most) for each to answer: with the data, or that there is none to save.
  int waiting = 0;
  for (const TorrentRow &r : m_rows) {
    if (!r.handle.is_valid()) continue;
    r.handle.save_resume_data(lt::torrent_handle::save_info_dict | lt::torrent_handle::only_if_modified);
    ++waiting;
  }
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (waiting > 0 && std::chrono::steady_clock::now() < deadline) {
    m_ses->wait_for_alert(std::chrono::milliseconds(200));
    std::vector<lt::alert *> alerts;
    m_ses->pop_alerts(&alerts);
    for (lt::alert *a : alerts) {
      if (auto *save = lt::alert_cast<lt::save_resume_data_alert>(a)) {
        writeResume(hashOf(save->params.info_hashes), lt::write_resume_data_buf(save->params));
        --waiting;
      } else if (lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
        --waiting;
      }
    }
  }

  const std::vector<char> buf = lt::write_session_params_buf(m_ses->session_state());
  QSaveFile f(m_dataDir + QStringLiteral("/session.state"));
  if (f.open(QIODevice::WriteOnly)) {
    f.write(buf.data(), qint64(buf.size()));
    f.commit();
  }

  // Closing the session tells every tracker it's leaving and joins its
  // threads, which can take a minute when a tracker doesn't answer. So
  // it closes on a thread of its own, and is given three seconds.
  auto done = std::make_shared<std::promise<void>>();
  std::future<void> finished = done->get_future();
  auto proxy = std::make_shared<lt::session_proxy>(m_ses->abort());
  m_ses.reset();
  // Moved in: the thread's copy must be the only one, or the last one
  // to go (and so the wait) would be this function's.
  std::thread([proxy = std::move(proxy), done]() mutable {
    proxy.reset();
    done->set_value();
  }).detach();
  m_clean = finished.wait_for(std::chrono::seconds(3)) == std::future_status::ready;
  return m_clean;
}
