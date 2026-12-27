#include "libpico_impl.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include <boost/log/trivial.hpp>
#include <wx/app.h>

#include "../bittorrent/torrenthandle.hpp"
#include "../bittorrent/torrentstatus.hpp"
#include "../buildinfo.hpp"
#include "../core/configuration.hpp"
#include "../core/environment.hpp"
#include "../core/utils.hpp"
#include "../http/httpclient.hpp"
#include "../ui/mainframe.hpp"
#include "../ui/translator.hpp"

using pt::API::IPlugin;

struct libpico_http_response_t
{
    std::string data;
};

class Plugin : public IPlugin
{
public:
    Plugin(HMODULE hModule, libpico_init_t init, pt::Core::Environment* env, pt::Core::Configuration* cfg)
        : m_env(env),
        m_cfg(cfg),
        m_hModule(hModule)
    {
        init(LIBPICO_API_VERSION,
            reinterpret_cast<libpico_plugin_t*>(this));
    }

    virtual ~Plugin()
    {
        EmitEvent(libpico_event_shutdown, nullptr);
    }

    pt::Core::Configuration* Configuration() { return m_cfg; }
    pt::Core::Environment* Environment() { return m_env; }

    void AddHook(libpico_hook_callback_t callback, libpico_param_t* param)
    {
        m_hooks.push_back({ callback, param });
    }

    void EmitEvent(libpico_event_t event, void* param)
    {
        for (auto const& cb : m_hooks)
        {
            cb.callback(event, reinterpret_cast<libpico_param_t*>(param), cb.param);
        }
    }

private:
    struct Hook
    {
        libpico_hook_callback_t callback;
        libpico_param_t* param;
    };

    pt::Core::Environment* m_env;
    pt::Core::Configuration* m_cfg;
    HMODULE m_hModule;
    std::vector<Hook> m_hooks;
};

IPlugin::~IPlugin()
{
}

IPlugin* IPlugin::Load(fs::path const& p, pt::Core::Environment* env, pt::Core::Configuration* cfg)
{
    // Only search the system directories and the plugin's own directory for its
    // dependencies - never the current working directory.
    HMODULE hModule = LoadLibraryExW(
        p.c_str(),
        NULL,
        LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);

    if (hModule == NULL)
    {
        BOOST_LOG_TRIVIAL(error) << "Failed to load plugin " << pt::Utils::toStdString(p.wstring())
            << " (error " << GetLastError() << ")";
        return nullptr;
    }

    libpico_init_t init = reinterpret_cast<libpico_init_t>(
        GetProcAddress(
            hModule,
            LIBPICO_TOSTRING(LIBPICO_INIT)));

    if (init == nullptr)
    {
        BOOST_LOG_TRIVIAL(error) << "Plugin " << pt::Utils::toStdString(p.wstring()) << " has no init export";
        FreeLibrary(hModule);
        return nullptr;
    }

    return new Plugin(hModule, init, env, cfg);
}

libpico_result_t libpico_config_get(libpico_plugin_t* plugin, libpico_config_t** config)
{
    auto p = reinterpret_cast<Plugin*>(plugin);
    *config = reinterpret_cast<libpico_config_t*>(p->Configuration());
    return libpico_ok;
}

libpico_result_t libpico_config_bool_get(libpico_config_t* cfg, const char* key, bool* result)
{
    auto config = reinterpret_cast<pt::Core::Configuration*>(cfg);
    // never throw across the plugin ABI boundary
    auto value = config->Get<bool>(key);
    if (!value.has_value()) { return libpico_err; }

    *result = value.value();
    return libpico_ok;
}

libpico_result_t libpico_config_string_get(libpico_config_t* cfg, const char* key, char* result, size_t* len)
{
    auto config = reinterpret_cast<pt::Core::Configuration*>(cfg);
    auto res = config->Get<std::string>(key).value_or("");

    // Copy at most *len - 1 bytes and always NUL-terminate. On return *len is the
    // full length of the value (without terminator), so callers can detect truncation.
    if (result != nullptr && *len > 0)
    {
        size_t n = (std::min)(res.size(), *len - 1);
        memcpy(result, res.data(), n);
        result[n] = '\0';
    }

    bool truncated = (result == nullptr || *len == 0 || res.size() > *len - 1);
    *len = res.size();
    return truncated ? libpico_insufficient_buffer : libpico_ok;
}

libpico_result_t libpico_config_string_set(libpico_config_t* config, const char* key, const char* value, size_t len)
{
    std::string val = len == (size_t)-1
        ? std::string(value)
        : std::string(value, len);

    reinterpret_cast<pt::Core::Configuration*>(config)->Set(key, val);

    return libpico_ok;
}

libpico_result_t libpico_http_get(const char* url, libpico_http_callback_t callback, libpico_param_t* user)
{
    auto client = std::make_shared<pt::Http::HttpClient>();
    client->Get(wxString::FromUTF8(url), [client, callback, user](int statusCode, std::string const& data)
        {
            libpico_http_response_t response;
            response.data = data;
            callback(&response, (libpico_http_status_t)statusCode, user);

            // This lambda is owned by the client's own event handler. Hand a reference
            // to the app so the client is destroyed later, outside of that handler.
            wxTheApp->CallAfter([client]() {});
        });

    return libpico_ok;
}

libpico_result_t libpico_http_response_body(libpico_http_response_t* response, char* body, size_t len)
{
    if (body == nullptr) { return libpico_err; }

    size_t n = (std::min)(len, response->data.size());
    memcpy(body, response->data.data(), n);

    if (n < len) { body[n] = '\0'; }

    return libpico_ok;
}

libpico_result_t libpico_http_response_body_len(libpico_http_response_t* response, size_t* len)
{
    *len = response->data.size();
    return libpico_ok;
}

libpico_result_t libpico_i18n(const char* key, wchar_t* target, size_t* len)
{
    if (len == nullptr)
    {
        return libpico_err;
    }

    wxString translation = pt::UI::Translator::GetInstance().Translate(key);
    size_t capacity = (target == nullptr) ? 0 : *len;
    size_t needed = translation.size();

    // report the required length (without terminator) to the caller
    *len = needed;

    if (target == nullptr || needed + 1 > capacity)
    {
        if (target != nullptr && capacity > 0) { target[0] = L'\0'; }
        return libpico_insufficient_buffer;
    }

    wmemcpy(target, translation.wc_str(), needed);
    target[needed] = L'\0';

    return libpico_ok;
}

libpico_result_t libpico_mainwnd_native_handle(libpico_mainwnd_t* wnd, void** handle)
{
    *handle = reinterpret_cast<pt::UI::MainFrame*>(wnd)->GetHWND();
    return libpico_ok;
}

libpico_result_t libpico_menu_get(libpico_mainwnd_t* wnd, libpico_menu_id_t id, libpico_menu_t** menu)
{
    auto mf = reinterpret_cast<pt::UI::MainFrame*>(wnd);
    auto menuBar = mf->GetMenuBar();

    switch (id)
    {
    case libpico_menu_help:
        *menu = reinterpret_cast<libpico_menu_t*>(menuBar->GetMenu(2));
        return libpico_ok;
    }

    return libpico_err;
}

libpico_result_t libpico_menu_insert_item(libpico_menu_t* menu, uint32_t pos, const wchar_t* label, size_t len, libpico_menuitem_callback_t cb, libpico_param_t* user, libpico_menuitem_t** item)
{
    auto m = reinterpret_cast<wxMenu*>(menu);
    auto itm = m->Insert(pos, 9999, wxString(label, len));
    m->Bind(
        wxEVT_MENU,
        [menu, item, cb, user](wxCommandEvent&)
        {
            cb(nullptr, user);
        },
        9999);

    if (item != nullptr)
    {
        *item = reinterpret_cast<libpico_menuitem_t*>(itm);
    }

    return libpico_ok;
}

libpico_result_t libpico_menu_insert_separator(libpico_menu_t* menu, uint32_t pos)
{
    auto m = reinterpret_cast<wxMenu*>(menu);
    m->InsertSeparator(pos);
    return libpico_ok;
}

libpico_result_t libpico_register_hook(libpico_plugin_t* plugin, libpico_hook_callback_t cb, libpico_param_t* user)
{
    reinterpret_cast<Plugin*>(plugin)->AddHook(cb, user);
    return libpico_ok;
}

libpico_result_t libpico_string_towide(const char* input, wchar_t* output, size_t len)
{
    if (input == nullptr || output == nullptr || len == 0) { return libpico_err; }

    auto out = pt::Utils::toStdWString(input);
    size_t n = (std::min)(out.size(), len - 1);
    wmemcpy(output, out.c_str(), n);
    output[n] = L'\0'; // always terminated, even when truncated

    return out.size() > len - 1 ? libpico_insufficient_buffer : libpico_ok;
}

libpico_result_t libpico_torrent_stats_get(libpico_torrent_t* torrent, libpico_torrent_stats_t* stats)
{
    auto t = reinterpret_cast<pt::BitTorrent::TorrentHandle*>(torrent);
    auto s = t->Status();

    stats->download_payload_rate = s.downloadPayloadRate;
    stats->upload_payload_rate = s.uploadPayloadRate;

    return libpico_ok;
}

const char* libpico_version()
{
    return pt::BuildInfo::version();
}
