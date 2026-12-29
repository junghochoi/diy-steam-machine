#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QProcess>
#include <QDesktopServices>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QSocketNotifier>
#include <QTimer>
#include <QElapsedTimer>
#include <QSet>
#include <QImage>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QTemporaryFile>
#include <QSettings>
#include <QUuid>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <cmath>

static volatile sig_atomic_t stopping = 0;
static QString readText(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); }
static QString field(const QString &s, const QString &k) {
    const auto m = QRegularExpression("\"" + QRegularExpression::escape(k) + "\"\\s*\"([^\"]*)\"").match(s);
    return m.hasMatch() ? m.captured(1) : QString();
}
static bool isTool(const QString &name) {
    return name.startsWith("Proton", Qt::CaseInsensitive) || name.startsWith("Steam Linux Runtime", Qt::CaseInsensitive)
        || name.contains("Steamworks Common Redistributables", Qt::CaseInsensitive);
}
static QString art(const QString &steam, const QString &id) {
    QDirIterator it(steam + "/appcache/librarycache/" + id, {"library_hero.jpg", "library_header.jpg", "header.jpg", "library_600x900.jpg"}, QDir::Files, QDirIterator::Subdirectories);
    QString fallback;
    while (it.hasNext()) { const QString p = it.next(); if (p.endsWith("library_hero.jpg")) return QUrl::fromLocalFile(p).toString(); fallback=p; }
    return fallback.isEmpty() ? QString() : QUrl::fromLocalFile(fallback).toString();
}
static bool desktopEntryExists(const QString &id) {
    if(!QRegularExpression("^[A-Za-z0-9_.-]+\\.desktop$").match(id).hasMatch()) return false;
    return !QStandardPaths::locate(QStandardPaths::ApplicationsLocation, id).isEmpty();
}
class Home : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.local.CouchHome")
    Q_PROPERTY(QVariantList tiles READ tiles NOTIFY tilesChanged)
    Q_PROPERTY(QString controllerStatus READ controllerStatus NOTIFY statusChanged)
public:
    explicit Home(bool demo, QObject *parent=nullptr) : QObject(parent), demo(demo) {
        if(!demo) {
            auto bus=QDBusConnection::sessionBus();
            activationReady=bus.registerObject("/Home", this, QDBusConnection::ExportScriptableSlots);
        }
        elapsed.start(); refresh();
        connect(&timer, &QTimer::timeout, this, &Home::tick); timer.start(25);
    }
    ~Home() { clearActivation(); disconnectController(); }
    QVariantList tiles() const { return items; }
    QString controllerStatus() const { return fd >= 0 ? "Pro Controller connected" : "Keyboard & mouse ready"; }
    void setWindow(QQuickWindow *w) { window=w; }
    Q_INVOKABLE void refresh() {
        items.clear();
        const QString config=QDir::homePath()+"/.config/couch-home/apps.json";
        const auto doc=QJsonDocument::fromJson(readText(config).toUtf8());
        for (const auto &v : doc.array()) {
            auto o=v.toObject();
            if (o["title"].isString() && (o["url"].isString() || o["desktop"].isString())) {
                if (o.contains("desktop") && o.contains("url") &&
                    !desktopEntryExists(o["desktop"].toString())) o.remove("desktop");
                items.append(o.toVariantMap());
            }
        }
        if (items.isEmpty()) items.append(QVariantMap{{"title","YouTube"},{"subtitle","Watch something good"},{"url","https://www.youtube.com/"},{"color","#e05b52"},{"symbol","▶"},{"kind","app"}});
        QString steam=QDir::homePath()+"/.local/share/Steam";
        QSet<QString> libraries{steam};
        auto paths=QRegularExpression("\"path\"\\s*\"([^\"]+)\"").globalMatch(readText(steam+"/steamapps/libraryfolders.vdf"));
        while(paths.hasNext()) libraries.insert(paths.next().captured(1).replace("\\\\", "\\"));
        QSet<QString> seen;
        QVariantList games;
        for(const auto &library : libraries) {
            QDir dir(library+"/steamapps");
            for(const auto &file : dir.entryList({"appmanifest_*.acf"}, QDir::Files)) {
                const QString s=readText(dir.filePath(file)), id=field(s,"appid"), name=field(s,"name");
                if(id.isEmpty() || name.isEmpty() || isTool(name) || seen.contains(id)) continue;
                if(!(field(s,"StateFlags").toUInt() & 4)) continue;
                if(!QRegularExpression("^[0-9]+$").match(id).hasMatch()) continue;
                seen.insert(id);
                games.append(QVariantMap{{"title",name},{"subtitle","Installed · Steam"},{"url","steam://rungameid/"+id},{"color","#6b7b8e"},{"symbol","✦"},{"image",art(steam,id)},{"kind","game"}});
            }
        }
        std::sort(games.begin(),games.end(),[](const QVariant&a,const QVariant&b){return a.toMap()["title"].toString()<b.toMap()["title"].toString();});
        items.append(games);
        emit tilesChanged();
    }
    Q_INVOKABLE void launch(int index) {
        if(index < 0 || index >= items.size() || !activationToken.isEmpty()) return;
        const auto item=items[index].toMap();
        QString program; QStringList arguments;
        const QString desktop=item["desktop"].toString();
        if(!desktop.isEmpty()) {
            if(!desktopEntryExists(desktop)) { emit error("Installed app not found: " + item["title"].toString()); return; }
            program="gtk-launch"; arguments={desktop};
        } else {
            const QUrl url(item["url"].toString());
            if(!QStringList{"https","http","steam"}.contains(url.scheme())) { emit error("Unsupported app link."); return; }
            program="xdg-open"; arguments={url.toString()};
        }
        if(demo) { emit error("Preview: " + item["title"].toString()); return; }
        activateOrLaunch(item, program, arguments);
    }
    Q_INVOKABLE void desktopMode() {
        setConsoleMode(false);
        closeHome();
        if(!demo) QProcess::startDetached("qdbus6", {"org.kde.KWin", "/KWin", "org.kde.KWin.showDesktop", "true"});
    }
    Q_INVOKABLE void closeHome() {
        visible=false; pending=false;
        if(window) window->hide();
        if(grabbed) { draining=true; drainUntil=elapsed.elapsed()+3000; }
    }
    Q_INVOKABLE void showHome() {
        if(visible) { desktopMode(); return; }
        setConsoleMode(true);
        refresh(); visible=true;
        emit showRequested();
        // Menu opened with mouse/keyboard can acquire controller once neutral.
        pending=true; pendingUntil=elapsed.elapsed()+3000;
    }
    void showOnly() { if(!visible) showHome(); else emit showRequested(); }
    Q_INVOKABLE void lostFocus() { if(visible) closeHome(); }
    void stop() { setConsoleMode(false); closeHome(); release(); }
    bool testData() const {
        for(const auto &i:items) {
            auto m=i.toMap();
            if(isTool(m["title"].toString())) return false;
            if(m.contains("desktop")) { if(!desktopEntryExists(m["desktop"].toString())) return false; }
            else if(!QUrl(m["url"].toString()).isValid()) return false;
        }
        return !desktopEntryExists("../../bad.desktop") && !desktopEntryExists("bad;command.desktop")
            && items.size() >= 4 && isTool("Proton Experimental") && isTool("Steam Linux Runtime 4.0")
            && !isTool("Balatro") && field("\"appid\" \"216150\"", "appid") == "216150";
    }

public slots:
    Q_SCRIPTABLE void ActivationResult(QString token, QString outcome) {
        if(token != activationToken || token.isEmpty()) return;
        const int result=outcome=="1" ? 1 : outcome=="0" ? 0 : -1;
        // Defer cleanup until the KWin callback has returned.
        QTimer::singleShot(0, this, [this, token, result] {
            if(token != activationToken) return;
            const QString program=activationProgram;
            const QStringList arguments=activationArguments;
            clearActivation();
            if(result < 0) {
                showOnly(); emit error("Could not check open windows. Please try again.");
            } else if(result == 0 && !QProcess::startDetached(program, arguments)) {
                showOnly(); emit error("Could not open the selected app.");
            }
        });
    }

signals:
    void tilesChanged();
    void statusChanged();
    void showRequested();
    void navigate(int dx,int dy);
    void confirm();
    void error(QString message);
private:
    bool activationReady=false;
    QString activationToken, activationPlugin, activationProgram;
    QStringList activationArguments;
    QTemporaryFile *activationFile=nullptr;
    void clearActivation() {
        if(!activationPlugin.isEmpty()) {
            QDBusInterface scripting("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting");
            scripting.asyncCall("unloadScript", activationPlugin);
        }
        activationToken.clear(); activationPlugin.clear();
        delete activationFile; activationFile=nullptr;
    }
    void activateOrLaunch(const QVariantMap &item, const QString &program, const QStringList &arguments) {
        if(!activationReady) { emit error("Cannot connect to the desktop window service."); return; }
        QString desktop=item.value("desktop").toString();
        const QUrl url(item.value("url").toString());
        QString kind="desktop", gameId;
        if(desktop.isEmpty() && url.scheme()=="steam") {
            if(url.host()=="rungameid") { kind="game"; gameId=url.path().mid(1); }
            else { kind="steam"; desktop="steam.desktop"; }
        } else if(desktop.isEmpty()) {
            kind="browser";
            QProcess query;
            query.start("xdg-settings", {"get", "default-web-browser"});
            if(!query.waitForFinished(2000) || query.exitCode()!=0) {
                query.kill(); query.waitForFinished();
                emit error("Could not identify the default browser."); return;
            }
            desktop=QString::fromUtf8(query.readAllStandardOutput()).trimmed();
            if(!desktopEntryExists(desktop)) { emit error("Default browser desktop entry not found."); return; }
        }
        QString desktopId=desktop;
        if(desktopId.endsWith(".desktop")) desktopId.chop(8);
        const QString entry=QStandardPaths::locate(QStandardPaths::ApplicationsLocation, desktop);
        QSettings settings(entry, QSettings::IniFormat);
        QString wmClass=settings.value("Desktop Entry/StartupWMClass").toString();
        QJsonObject target{{"kind",kind},{"desktop",desktopId.toLower()},
                           {"wmClass",wmClass.toLower()},{"gameId",gameId}};
        activationToken=QUuid::createUuid().toString(QUuid::WithoutBraces);
        activationPlugin="couch-home-focus-"+activationToken;
        activationProgram=program; activationArguments=arguments;
        QJsonObject request{{"target",target},{"token",activationToken},
                            {"service",QDBusConnection::sessionBus().baseService()}};
        QByteArray script="var request = "+QJsonDocument(request).toJson(QJsonDocument::Compact)+";\n";
        script+=R"JS(
// Match application identity, never a window title or Chrome's shared process.
function matches(w, t) {
    if(w.normalWindow === false) return false;
    var cls=String(w.resourceClass || '').toLowerCase();
    var name=String(w.resourceName || '').toLowerCase();
    var desktop=String(w.desktopFileName || '').toLowerCase().replace(/\.desktop$/, '');
    if(t.kind === 'game') return cls === 'steam_app_' + t.gameId;
    if(t.kind === 'steam') return cls === 'steam' || desktop === 'steam';
    if(t.kind === 'browser' && (/^(crx_|chrome-)/.test(name) || /^(crx_|chrome-)/.test(cls) || /^chrome-/.test(desktop))) return false;
    if(t.desktop && desktop === t.desktop) return true;
    if(t.wmClass && (cls === t.wmClass || name === t.wmClass)) return true;
    if(t.desktop && (cls === t.desktop || name === t.desktop)) return true;
    var app=t.desktop.match(/^chrome-([a-z]+)-default$/);
    return !!(app && (cls === 'crx_' + app[1] || name === 'crx_' + app[1]));
}
var result=-1;
try {
    var windows=workspace.stackingOrder || workspace.windowList();
    var found=null;
    for(var i=windows.length-1; i>=0; --i) {
        if(matches(windows[i], request.target)) { found=windows[i]; break; }
    }
    if(found) {
        if(found.activities && found.activities.length && found.activities.indexOf(workspace.currentActivity)<0)
            workspace.currentActivity=found.activities[0];
        if(found.desktops && found.desktops.length) workspace.currentDesktop=found.desktops[0];
        workspace.showingDesktop=false;
        found.minimized=false;
        workspace.activeWindow=found;
        result=1;
    } else result=0;
} catch(e) { print('Couch Home activation failed: ' + e); }
callDBus(request.service, '/Home', 'org.local.CouchHome', 'ActivationResult', request.token, String(result));
)JS";
        activationFile=new QTemporaryFile(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/couch-focus-XXXXXX.js");
        if(!activationFile->open() || activationFile->write(script)!=script.size() || !activationFile->flush()) {
            clearActivation(); emit error("Could not prepare window activation."); return;
        }
        QDBusInterface scripting("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting");
        QDBusReply<int> loaded=scripting.call("loadScript", activationFile->fileName(), activationPlugin);
        if(!loaded.isValid() || loaded.value()<0) {
            clearActivation(); emit error("Could not check KDE windows."); return;
        }
        setConsoleMode(item.value("console",true).toBool());
        closeHome();
        QDBusInterface runner("org.kde.KWin", "/Scripting/Script"+QString::number(loaded.value()), "org.kde.kwin.Script");
        runner.asyncCall("run");
        const QString token=activationToken;
        QTimer::singleShot(4000, this, [this, token] {
            if(activationToken==token) {
                clearActivation(); showOnly();
                emit error("Window check timed out. Please try again.");
            }
        });
    }
    void setConsoleMode(bool enabled) {
        if(demo) return;
        const QString path=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/couch-home-console";
        if(enabled) { QFile f(path); if(f.open(QIODevice::WriteOnly)) f.write("1"); }
        else QFile::remove(path);
    }
    QVariantList items; bool demo=false, visible=false, pending=false, grabbed=false, draining=false;
    int fd=-1; QSocketNotifier *notifier=nullptr; QQuickWindow *window=nullptr;
    QTimer timer; QElapsedTimer elapsed; qint64 lastScan=-2000, pendingUntil=0, drainUntil=0, repeatAt=0;
    QSet<int> pressed; QMap<int,input_absinfo> axes; QPoint direction;
    double axis(int code) const { auto it=axes.find(code); if(it==axes.end() || it->maximum==it->minimum) return 0; return (2.0*it->value-it->maximum-it->minimum)/(it->maximum-it->minimum); }
    bool neutral() const { if(!pressed.isEmpty()) return false; for(auto it=axes.begin();it!=axes.end();++it) if(std::abs(axis(it.key()))>.30) return false; return true; }
    void release() { if(fd>=0 && grabbed) ioctl(fd,EVIOCGRAB,0); grabbed=false; draining=false; direction={}; }
    void disconnectController() {
        release(); if(notifier) { notifier->setEnabled(false); notifier->deleteLater(); notifier=nullptr; }
        if(fd>=0) ::close(fd);
        fd=-1; pressed.clear(); axes.clear(); pending=false; emit statusChanged();
    }
    void scan() {
        for(const auto &name:QDir("/dev/input").entryList({"event*"},QDir::System|QDir::Files)) {
            int candidate=::open(("/dev/input/"+name).toLocal8Bit(),O_RDONLY|O_NONBLOCK|O_CLOEXEC);
            if(candidate<0) continue;
            input_id id{}; unsigned long bits[(KEY_MAX+8*sizeof(long))/(8*sizeof(long))]{};
            bool valid=ioctl(candidate,EVIOCGID,&id)>=0 && id.vendor==0x057e && id.product==0x2009
                && ioctl(candidate,EVIOCGBIT(EV_KEY,sizeof(bits)),bits)>=0
                && (bits[BTN_SOUTH/(8*sizeof(long))] & (1UL<<(BTN_SOUTH%(8*sizeof(long)))));
            if(!valid) { ::close(candidate); continue; }
            fd=candidate;
            unsigned long active[sizeof(bits)/sizeof(long)]{};
            ioctl(fd,EVIOCGKEY(sizeof(active)),active);
            for(int i=0;i<=KEY_MAX;++i) if(active[i/(8*sizeof(long))] & (1UL<<(i%(8*sizeof(long))))) pressed.insert(i);
            for(int code:{ABS_X,ABS_Y,ABS_RX,ABS_RY,ABS_HAT0X,ABS_HAT0Y}) { input_absinfo a{}; if(ioctl(fd,EVIOCGABS(code),&a)>=0 && a.maximum>a.minimum) axes[code]=a; }
            notifier=new QSocketNotifier(fd,QSocketNotifier::Read,this);
            connect(notifier,&QSocketNotifier::activated,this,[this]{readInput();});
            emit statusChanged();
            if(visible) { pending=true; pendingUntil=elapsed.elapsed()+3000; }
            qInfo("Pro Controller connected"); break;
        }
    }
    void readInput() {
        input_event e{};
        while(fd>=0) {
            const ssize_t size=::read(fd,&e,sizeof(e));
            if(size<0 && (errno==EAGAIN||errno==EWOULDBLOCK)) break;
            if(size!=sizeof(e)) { disconnectController(); break; }
            if(e.type==EV_SYN && e.code==SYN_DROPPED) { closeHome(); disconnectController(); break; }
            if(e.type==EV_KEY) {
                if(e.value==1) pressed.insert(e.code); else if(e.value==0) pressed.remove(e.code);
                if(!visible && e.code==BTN_MODE && e.value==0 && !draining) { pending=true; pendingUntil=elapsed.elapsed()+3000; }
                else if(visible && grabbed && !draining && e.value==1) {
                    if(e.code==BTN_SOUTH) emit confirm();
                    else if(e.code==BTN_EAST||e.code==BTN_MODE) desktopMode();
                }
            } else if(e.type==EV_ABS && axes.contains(e.code)) axes[e.code].value=e.value;
        }
    }
    void tick() {
        if(stopping) { stop(); QCoreApplication::exit(0); return; }
        if(demo) return;
        auto now=elapsed.elapsed();
        if(fd<0) { if(now-lastScan>=2000) {lastScan=now;scan();} return; }
        if(draining) { if(neutral()||now>drainUntil) release(); return; }
        if(pending) {
            if(now>pendingUntil) pending=false;
            else if(neutral()) {
                pending=false;
                if(ioctl(fd,EVIOCGRAB,1)==0) {
                    grabbed=true; direction={};
                    if(!visible) { setConsoleMode(true); refresh(); visible=true; emit showRequested(); }
                } else emit error("Controller is busy. Close the on-screen keyboard and try again.");
            }
        }
        if(!visible||!grabbed) return;
        double x=axis(ABS_X),y=axis(ABS_Y);
        if(std::abs(axis(ABS_HAT0X))>.5) x=axis(ABS_HAT0X);
        if(std::abs(axis(ABS_HAT0Y))>.5) y=axis(ABS_HAT0Y);
        if(pressed.contains(BTN_DPAD_LEFT)) x=-1;
        if(pressed.contains(BTN_DPAD_RIGHT)) x=1;
        if(pressed.contains(BTN_DPAD_UP)) y=-1;
        if(pressed.contains(BTN_DPAD_DOWN)) y=1;
        QPoint next;
        if(std::max(std::abs(x),std::abs(y))>.55) next=std::abs(x)>=std::abs(y)?QPoint(x>0?1:-1,0):QPoint(0,y>0?1:-1);
        if(next!=direction) {direction=next; if(!next.isNull()){emit navigate(next.x(),next.y());repeatAt=now+400;}}
        else if(!next.isNull()&&now>=repeatAt){emit navigate(next.x(),next.y());repeatAt=now+180;}
    }
};
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);
    app.setApplicationName("Couch Home"); app.setDesktopFileName("org.local.CouchHome");
    const auto args=app.arguments(); const bool demo=args.contains("--preview")||args.contains("--self-test");
    QLocalServer server;
    if(!demo) {
        QString socket=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/couch-home.sock";
        QLocalSocket client; client.connectToServer(socket);
        if(client.waitForConnected(250)) {client.write(args.contains("--toggle")?"toggle":"show");client.waitForBytesWritten(1000);return 0;}
        QLocalServer::removeServer(socket); server.setSocketOptions(QLocalServer::UserAccessOption);
        if(!server.listen(socket)) {qCritical()<<server.errorString();return 1;}
    }
    Home home(demo);
    QQmlApplicationEngine engine; engine.rootContext()->setContextProperty("previewMode", demo); engine.rootContext()->setContextProperty("home",&home);
    const QString base=QCoreApplication::applicationDirPath();
    engine.load(QUrl::fromLocalFile(base+"/Home.qml"));
    if(engine.rootObjects().isEmpty()) return 1;
    auto window=qobject_cast<QQuickWindow*>(engine.rootObjects().first()); if(!window)return 1;
    home.setWindow(window);
    QObject::connect(&app,&QCoreApplication::aboutToQuit,&home,&Home::stop);
    QObject::connect(&server,&QLocalServer::newConnection,&home,[&]{while(server.hasPendingConnections()){auto c=server.nextPendingConnection();QObject::connect(c,&QLocalSocket::readyRead,&home,[&,c]{auto msg=c->readAll();if(msg=="toggle")home.showHome();else home.showOnly();c->disconnectFromServer();});QObject::connect(c,&QLocalSocket::disconnected,c,&QObject::deleteLater);}});
    std::signal(SIGTERM,[](int){stopping=1;}); std::signal(SIGINT,[](int){stopping=1;});
    if(!args.contains("--daemon")) QTimer::singleShot(0,&home,&Home::showOnly);
    if(demo) {
        QTimer::singleShot(1200,&app,[&]{
            if(args.contains("--self-test")) {
                bool ok=home.testData();
                emit home.navigate(1,0); ok=ok && window->property("selected").toInt()==1;
                emit home.navigate(-1,0); ok=ok && window->property("selected").toInt()==0;
                emit home.navigate(0,1); ok=ok && window->property("selected").toInt()==3;
                qInfo()<<"Catalog and QML navigation checks:"<<(ok?"PASS":"FAIL");
                if(!ok){app.exit(2);return;}
            }
            window->setProperty("selected",0);
            QTimer::singleShot(220, &app, [&]{
            auto image=window->grabWindow();
            QString output=base+"/preview.png";
            if(!image.save(output)) {qCritical()<<"Screenshot failed";app.exit(3);return;}
            qInfo()<<"Saved"<<output; app.exit(0);
            });
        });
    }
    return app.exec();
}
#include "main.moc"
