// KWin 6: report every focus change, including switching to the desktop.
function reportFocus() {
    const w = workspace.activeWindow;
    callDBus('org.local.JoymoteFocus', '/Focus', 'org.local.JoymoteFocus',
             'Focus', String(w ? w.pid : 0), String(w ? w.resourceClass : ''));
}
workspace.windowActivated.connect(reportFocus);
reportFocus();

// BEGIN COUCH HOME ACTIVATION
// Home activation and media maximization policy, scoped to explicit console mode.
var couchMedia = [];
var couchPolicySerial = 0;
function isCouchMedia(w) {
    const ids = ['agimnkijcaahngcdmfeangaknmldooml', 'cinhimbnkkaeohfgghhklpknlkffjgod'];
    const names = [String(w.resourceClass).toLowerCase(), String(w.resourceName).toLowerCase()];
    return ids.some(function (id) {
        return names.some(function (name) { return name === 'crx_' + id || name === 'chrome-' + id + '-default'; });
    });
}
function trackCouchMedia(w) {
    if (isCouchMedia(w) && !couchMedia.some(function (entry) { return entry.window === w; })) {
        couchMedia.push({window: w});
    }
}
function syncCouchConsole() {
    const serial = ++couchPolicySerial;
    callDBus('org.local.JoymoteFocus', '/Focus', 'org.local.JoymoteFocus', 'ConsoleMode', function (enabled) {
        if (serial !== couchPolicySerial) return;
        couchMedia.forEach(function (entry) {
            const w = entry.window;
            if (enabled) {
                w.fullScreen = false;
                if (w.maximizable) w.setMaximize(true, true);
            }
        });
    });
}
function focusCouchHome(w) {
    const cls = String(w.resourceClass).toLowerCase();
    if (cls === 'org.local.couchhome' || cls === 'couch-home' || cls === 'couch home') {
        w.minimized = false;
        workspace.activeWindow = w;
    }
}
function watchCouchHome(w) {
    trackCouchMedia(w);
    function shown() { trackCouchMedia(w); focusCouchHome(w); syncCouchConsole(); }
    // KWin 6.8 replaced windowShown/windowHidden with hiddenChanged.
    // Probe optional signals so one version difference cannot kill the script.
    if (w.hiddenChanged && w.hiddenChanged.connect) {
        w.hiddenChanged.connect(function () { if (!w.hidden) shown(); });
    } else if (w.windowShown && w.windowShown.connect) {
        w.windowShown.connect(shown);
    }
    w.windowClassChanged.connect(function () { trackCouchMedia(w); syncCouchConsole(); });
    w.closed.connect(function () { couchMedia = couchMedia.filter(function (entry) { return entry.window !== w; }); });
}
workspace.windowAdded.connect(function (w) {
    watchCouchHome(w); focusCouchHome(w); syncCouchConsole();
});
workspace.windowActivated.connect(syncCouchConsole);
workspace.windowList().forEach(watchCouchHome);
syncCouchConsole();
// END COUCH HOME ACTIVATION
