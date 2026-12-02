// SYN-TRACE: this machine's connections, and the route each one takes,
// on a map.
//
//   syn-trace
//
// It watches; it takes no host to look up. One instance: started again,
// it brings the window that's already there to the front.
#include "Engine.h"
#include "GeoIp.h"
#include "MainWindow.h"
#include "Syn.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTimer>

#include <unistd.h>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("syn-trace"));
  QApplication::setOrganizationName(QStringLiteral("syn-os"));
  QApplication::setApplicationVersion(QStringLiteral(SYN_TRACE_VERSION));
  QApplication::setDesktopFileName(QStringLiteral("syn-trace"));

  QCommandLineParser args;
  args.setApplicationDescription(
      QStringLiteral("SYN-TRACE: this machine's connections, and the route each one takes, on a map."));
  args.addHelpOption();
  args.addVersionOption();
#ifdef SYN_TRACE_TEST
  args.addOption({QStringLiteral("shot"), QStringLiteral("Save a picture of the window to FILE and leave."),
                  QStringLiteral("FILE")});
  args.addOption({QStringLiteral("shot-after"), QStringLiteral("Seconds to run before --shot (default 20)."),
                  QStringLiteral("SECONDS")});
  args.addOption({QStringLiteral("shot-size"), QStringLiteral("The window's size for --shot (default 1400x860)."),
                  QStringLiteral("WxH")});
  args.addOption({QStringLiteral("theme"), QStringLiteral("Draw in the SYN theme NAME instead of the active one."),
                  QStringLiteral("NAME")});
#endif
  args.process(app);

  const QString dataDir =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/syn-trace");
  QDir().mkpath(dataDir);
#ifdef SYN_TRACE_TEST
  const bool shot = args.isSet(QStringLiteral("shot"));
#else
  const bool shot = false;
#endif
  const QString serverName = QStringLiteral("syn-trace-%1-%2").arg(getuid()).arg(qHash(dataDir), 0, 16);
  if (!shot) {
    QLocalSocket other;
    other.connectToServer(serverName);
    if (other.waitForConnected(300)) {
      other.disconnectFromServer();
      return 0;
    }
  }

  app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
#ifdef SYN_TRACE_TEST
  // A picture is taken without touching what the real window remembers
  // (its size, the buttons): the settings go to the data dir.
  // And it is taken in silence.
  if (shot) {
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dataDir + QStringLiteral("/shot-settings"));
    QSettings().setValue(QStringLiteral("sound"), false);
  }
  if (args.isSet(QStringLiteral("theme"))) {
    QPalette pal;
    if (Syn::useTheme(args.value(QStringLiteral("theme")), &pal)) QApplication::setPalette(pal);
    else qWarning("syn-trace: no theme named %s", qPrintable(args.value(QStringLiteral("theme"))));
  }
#endif
  GeoIp geo(dataDir);
  Engine engine(&geo);
  MainWindow window(&engine, &geo);

  QLocalServer server;
  if (!shot) {
    QLocalServer::removeServer(serverName);
    server.listen(serverName);
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
      while (QLocalSocket *c = server.nextPendingConnection()) c->deleteLater();
      window.show();
      window.raise();
      window.activateWindow();
    });
  }

  window.show();
#ifdef SYN_TRACE_TEST
  if (shot) {
    const QStringList wh = args.value(QStringLiteral("shot-size")).split(QLatin1Char('x'));
    if (wh.size() == 2) window.resize(wh[0].toInt(), wh[1].toInt());
    const int secs = args.isSet(QStringLiteral("shot-after")) ? args.value(QStringLiteral("shot-after")).toInt() : 20;
    // Half way, the furthest host is selected, so the picture has a route.
    QTimer::singleShot(secs * 500, &window, [&] { window.selectFarthest(); });
    QTimer::singleShot(secs * 1000, &window, [&] {
      window.grab().save(args.value(QStringLiteral("shot")));
      window.close();
    });
  }
#endif

  const int rc = app.exec();
  engine.shutdown();
  return rc;
}
