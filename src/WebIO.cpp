#ifdef __EMSCRIPTEN__
#include "WebIO.h"
#include "Formats.h"

#include <emscripten.h>

#include <mutex>

static std::vector<webio::ReadyFile> g_ready;
static int g_loading = 0;

extern "C" {
EMSCRIPTEN_KEEPALIVE void rf_file_ready(const char* path, int kind) { g_ready.push_back({path, kind}); }
EMSCRIPTEN_KEEPALIVE void rf_loading(int delta) { g_loading += delta; }
}

// clang-format off
EM_JS(void, rf_js_install, (), {
    Module.rfLoadFiles = function(files, kind) {
        files = Array.from(files);
        if (!files.length) return;
        var dir = kind == 1 ? '/projects' : kind == 2 ? '/models' : '/media';
        try { FS.mkdirTree(dir); } catch (e) {}
        Module._rf_loading(files.length);
        if (Module.rfBusy) Module.rfBusy(true, 'Loading ' + files.length + (files.length > 1 ? ' files' : ' file') + '...');
        Promise.all(files.map(function(f) {
            return f.arrayBuffer().then(function(buf) {
                var path = dir + '/' + f.name.split('/').join('_').split(String.fromCharCode(92)).join('_');
                FS.writeFile(path, new Uint8Array(buf));
                if (kind == 2 && Module.rfStoreModel) Module.rfStoreModel(f.name, buf);
                return path;
            }).catch(function(e) {
                console.error(e);
                if (Module.rfNotice) Module.rfNotice('Could not read ' + f.name + ' - the file may be too large for the browser.');
                return null;
            });
        })).then(function(paths) {
            paths.forEach(function(path) { if (path) Module.ccall('rf_file_ready', null, ['string', 'number'], [path, kind]); });
        }).finally(function() {
            Module._rf_loading(-files.length);
            if (Module.rfBusy) Module.rfBusy(false);
        });
    };
    var canvas = Module.canvas || document.getElementById('canvas');
    var over = function(e) { e.preventDefault(); e.dataTransfer.dropEffect = 'copy'; document.body.classList.add('dragging'); };
    var leave = function(e) { document.body.classList.remove('dragging'); };
    window.addEventListener('dragover', over);
    window.addEventListener('dragleave', leave);
    window.addEventListener('drop', function(e) {
        e.preventDefault();
        document.body.classList.remove('dragging');
        var files = Array.from(e.dataTransfer.files || []);
        var isProj = function(f) { var n = f.name.toLowerCase(); return n.endsWith('.fbf') || n.endsWith('.zip') || n.endsWith('.rfp') || n.endsWith('.json'); };
        Module.rfLoadFiles(files.filter(function(f) { return !isProj(f); }), 0);
        Module.rfLoadFiles(files.filter(isProj), 1);
    });
    // keep editor shortcuts from triggering browser actions (save page, open file, bookmarks...)
    window.addEventListener('keydown', function(e) {
        if ((e.ctrlKey || e.metaKey) && 'sobeizydh'.indexOf(e.key.toLowerCase()) >= 0) e.preventDefault();
        if (e.key === ' ' && e.target === document.body) e.preventDefault();
    }, true);
    // browsers start audio suspended until the user interacts
    var unlock = function() {
        var ctx = Module.SDL2 && Module.SDL2.audioContext;
        if (ctx && ctx.state !== 'running') ctx.resume();
    };
    ['pointerdown', 'keydown', 'touchstart'].forEach(function(ev) { window.addEventListener(ev, unlock, true); });
    window.addEventListener('beforeunload', function(e) { if (Module.rfDirty) { e.preventDefault(); e.returnValue = 'unsaved'; } });
});

EM_JS(void, rf_js_pick, (int kind, const char* accept), {
    var input = document.createElement('input');
    input.type = 'file';
    if (kind == 1) input.accept = '.fbf,.zip,.rfp,.json';
    else if (kind == 2) input.accept = '.bin';
    else {
        input.multiple = true;
        input.accept = UTF8ToString(accept);
    }
    input.style.display = 'none';
    document.body.appendChild(input);
    input.onchange = function() { Module.rfLoadFiles(input.files, kind); input.remove(); };
    input.click();
});

EM_JS(void, rf_js_download, (const char* path, const char* name, const char* mime, int removeAfter), {
    var p = UTF8ToString(path);
    var data = FS.readFile(p);
    var blob = new Blob([data], { type: UTF8ToString(mime) });
    if (removeAfter) { try { FS.unlink(p); } catch (e) {} }
    Module.rfSave(UTF8ToString(name), blob);
});
EM_JS(void, rf_js_open_url, (const char* url), {
    var a = document.createElement('a');
    a.href = UTF8ToString(url);
    a.target = '_blank';
    a.rel = 'noopener';
    document.body.appendChild(a);
    a.click();
    setTimeout(function() { a.remove(); }, 1000);
});
// clang-format on

namespace webio {
void install() { rf_js_install(); }
void openPicker(int kind) { rf_js_pick(kind, mediaAcceptList().c_str()); }
std::vector<ReadyFile> takeReady() {
    std::vector<ReadyFile> out;
    out.swap(g_ready);
    return out;
}
void download(const std::string& memfsPath, const std::string& name, const char* mime, bool removeAfter) {
    rf_js_download(memfsPath.c_str(), name.c_str(), mime, removeAfter ? 1 : 0);
}
bool isLoading() { return g_loading > 0; }
void openUrl(const std::string& url) { rf_js_open_url(url.c_str()); }
}  // namespace webio
#endif
