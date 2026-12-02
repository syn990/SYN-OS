// SYN-TORRENT: magnet links and torrents, with every peer on a map.
//
//   syn-torrent [--save-path DIR] [MAGNET-LINK | FILE.torrent ...]
//
// One instance: a link opened while it runs (a magnet link clicked in a
// browser) goes to the window that's already there.
#include "Engine.h"
#include "GeoIp.h"
#include "MainWindow.h"
#include "Syn.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTimer>

#include <unistd.h>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("syn-torrent"));
  QApplication::setOrganizationName(QStringLiteral("syn-os"));
  QApplication::setApplicationVersion(QStringLiteral(SYN_TORRENT_VERSION));
  QApplication::setDesktopFileName(QStringLiteral("syn-torrent"));

  QCommandLineParser args;
  args.setApplicationDescription(QStringLiteral("SYN-TORRENT: magnet links and torrents, with every peer on a map."));
  args.addHelpOption();
  args.addVersionOption();
  args.addPositionalArgument(QStringLiteral("links"), QStringLiteral("Magnet links or .torrent files to add."),
                             QStringLiteral("[links...]"));
  args.addOption({QStringLiteral("save-path"), QStringLiteral("Save what's added here to DIR, and from now on."),
                  QStringLiteral("DIR")});
#ifdef SYN_TORRENT_TEST
  args.addOption({QStringLiteral("shot"), QStringLiteral("Save a picture of the window to FILE and leave."),
                  QStringLiteral("FILE")});
  args.addOption({QStringLiteral("shot-after"), QStringLiteral("Seconds to run before --shot (default 5)."),
                  QStringLiteral("SECONDS")});
  args.addOption({QStringLiteral("shot-size"), QStringLiteral("The window's size for --shot (default 1280x800)."),
                  QStringLiteral("WxH")});
  args.addOption({QStringLiteral("theme"), QStringLiteral("Draw in the SYN theme NAME instead of the active one."),
                  QStringLiteral("NAME")});
#endif
  args.process(app);

  // A path is made absolute here: the instance it may be handed to has
  // its own working directory.
  QStringList links;
  for (const QString &a : args.positionalArguments())
    links << (a.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive) || !QFileInfo::exists(a)
                  ? a
                  : QFileInfo(a).absoluteFilePath());

  const QString dataDir =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/syn-torrent");
  QDir().mkpath(dataDir);
  // Named by the data dir as well as the user, so a second one started
  // on purpose with another XDG_DATA_HOME is its own.
  const QString serverName = QStringLiteral("syn-torrent-%1-%2").arg(getuid()).arg(qHash(dataDir), 0, 16);
  {
    QLocalSocket other;
    other.connectToServer(serverName);
    if (other.waitForConnected(300)) {
      other.write(links.join(QLatin1Char('\n')).toUtf8() + '\n');
      other.waitForBytesWritten(1000);
      other.disconnectFromServer();
      return 0;
    }
  }

  app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
#ifdef SYN_TORRENT_TEST
  // A picture is taken without touching what the real window remembers
  // (its size, the save folder): the settings go to the data dir.
  if (args.isSet(QStringLiteral("shot")))
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dataDir + QStringLiteral("/shot-settings"));
  if (args.isSet(QStringLiteral("theme"))) {
    QPalette pal;
    if (Syn::useTheme(args.value(QStringLiteral("theme")), &pal)) QApplication::setPalette(pal);
    else qWarning("syn-torrent: no theme named %s", qPrintable(args.value(QStringLiteral("theme"))));
  }
#endif
  GeoIp geo(dataDir);
  Engine engine(dataDir, &geo);
  MainWindow window(&engine, &geo, dataDir);
  if (args.isSet(QStringLiteral("save-path")))
    window.setSavePath(QFileInfo(args.value(QStringLiteral("save-path"))).absoluteFilePath());

  QLocalServer::removeServer(serverName);
  QLocalServer server;
  server.listen(serverName);
  QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
    while (QLocalSocket *c = server.nextPendingConnection()) {
      QObject::connect(c, &QLocalSocket::disconnected, &window, [c, &window] {
        const auto lines = QString::fromUtf8(c->readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &l : lines) window.addLink(l, true);
        window.show();
        window.raise();
        window.activateWindow();
        c->deleteLater();
      });
    }
  });

  window.show();
#ifdef SYN_TORRENT_TEST
  const bool shot = args.isSet(QStringLiteral("shot"));
#else
  const bool shot = false;
#endif
  // From the command line a link is the user's own, already chosen: with
  // one window it's asked about (where to save), under --shot it isn't.
  for (const QString &l : links) window.addLink(l, !shot);
#ifdef SYN_TORRENT_TEST
  if (shot) {
    const QStringList wh = args.value(QStringLiteral("shot-size")).split(QLatin1Char('x'));
    if (wh.size() == 2) window.resize(wh[0].toInt(), wh[1].toInt());
    const int secs = args.isSet(QStringLiteral("shot-after")) ? args.value(QStringLiteral("shot-after")).toInt() : 5;
    QTimer::singleShot(secs * 1000, &window, [&] {
      window.grab().save(args.value(QStringLiteral("shot")));
      window.close();
    });
  }
#endif

  const int rc = app.exec();
  // Everything is saved by the time shutdown() returns. If the session
  // is still saying goodbye to trackers, leave anyway: a process that
  // lingers unseen would take the next launch's link and show nothing.
  if (!engine.shutdown()) {
    QSettings().sync();
    _exit(rc);
  }
  return rc;
}
