#include <libpico.h>

#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <Windows.h>
#include <CommCtrl.h>
#include <shellapi.h>

#pragma warning(push)
#pragma warning(disable: 4200)
#pragma warning(disable: 4996)
#include "sajson.h"
#include "semver.hpp"
#pragma warning(pop)

struct updater_request_data_t
{
    bool force;
    libpico_config_t* config;
    libpico_mainwnd_t* wnd;
};

// Fetches a translation. Returns an empty string if it is unavailable.
static std::wstring get_i18n(const char* key)
{
    size_t len = 0;
    libpico_i18n(key, nullptr, &len); // ask for the required length

    std::wstring buf(len + 1, L'\0');
    size_t cap = buf.size();

    if (libpico_i18n(key, &buf[0], &cap) != libpico_ok)
    {
        return std::wstring();
    }

    buf.resize(cap);
    return buf;
}

// Translations come from community contributed files, so they are never used
// as printf format strings. Only the first "%s" token is replaced.
static std::wstring replace_token(std::wstring text, std::wstring const& token, std::wstring const& value)
{
    size_t pos = text.find(token);

    if (pos != std::wstring::npos)
    {
        text.replace(pos, token.size(), value);
    }

    return text;
}

// The update url comes from a remote server (and from a user editable setting).
// It is handed to ShellExecute, so only allow plain https links to our own sites.
static bool is_allowed_release_url(std::string const& url)
{
    static const char* allowed[] =
    {
        "https://github.com/picotorrent/",
        "https://picotorrent.org/"
    };

    if (url.size() > 250
        || url.find_first_of(" \t\r\n\"<>^|") != std::string::npos)
    {
        return false;
    }

    for (const char* prefix : allowed)
    {
        if (url.rfind(prefix, 0) == 0) { return true; }
    }

    return false;
}

void show_available_update(libpico_mainwnd_t* wnd, libpico_config_t* config, const char* version, const char* url)
{
    HWND hWnd = nullptr;
    libpico_mainwnd_native_handle(wnd, reinterpret_cast<void**>(&hWnd));

    wchar_t versionw[100] = { 0 };
    libpico_string_towide(version, versionw, 100);

    std::wstring content = get_i18n("new_version_available");
    std::wstring main_format = replace_token(get_i18n("picotorrent_v_available"), L"%s", versionw);
    std::wstring verification = get_i18n("ignore_update");
    std::wstring show = get_i18n("show_on_github");

    const TASKDIALOG_BUTTON pButtons[] =
    {
        { 1000, show.c_str() },
    };

    TASKDIALOGCONFIG tdf = { sizeof(TASKDIALOGCONFIG) };
    tdf.cButtons = ARRAYSIZE(pButtons);
    tdf.dwCommonButtons = TDCBF_CLOSE_BUTTON;
    tdf.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW | TDF_USE_COMMAND_LINKS;
    tdf.hwndParent = hWnd;
    tdf.pButtons = pButtons;
    tdf.pszMainIcon = TD_INFORMATION_ICON;
    tdf.pszMainInstruction = main_format.c_str();
    tdf.pszVerificationText = verification.c_str();
    tdf.pszWindowTitle = TEXT("PicoTorrent");

    int pnButton = -1;
    int pnRadioButton = -1;
    BOOL pfVerificationFlagChecked = FALSE;

    TaskDialogIndirect(&tdf, &pnButton, &pnRadioButton, &pfVerificationFlagChecked);

    if (pnButton == 1000)
    {
        wchar_t urlw[256] = { 0 };
        libpico_string_towide(url, urlw, 256);

        SHELLEXECUTEINFO sei;
        ZeroMemory(&sei, sizeof(SHELLEXECUTEINFO));

        sei.cbSize = sizeof(SHELLEXECUTEINFO);
        sei.lpFile = urlw;
        sei.lpVerb = TEXT("open");
        sei.nShow = SW_SHOWNORMAL;
        sei.fMask = SEE_MASK_FLAG_NO_UI;

        ::ShellExecuteEx(&sei);
    }

    if (pfVerificationFlagChecked)
    {
        libpico_config_string_set(
            config,
            "update_checks.ignored_version",
            version,
            (size_t)-1);
    }
}

void show_no_update(libpico_mainwnd_t* wnd)
{
    HWND hWnd = nullptr;
    libpico_mainwnd_native_handle(wnd, reinterpret_cast<void**>(&hWnd));

    std::wstring main = get_i18n("no_update_available");

    TASKDIALOGCONFIG tdf = { sizeof(TASKDIALOGCONFIG) };
    tdf.dwCommonButtons = TDCBF_OK_BUTTON;
    tdf.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
    tdf.hwndParent = hWnd;
    tdf.pszMainIcon = TD_INFORMATION_ICON;
    tdf.pszMainInstruction = main.c_str();
    tdf.pszWindowTitle = L"PicoTorrent";

    TaskDialogIndirect(&tdf, nullptr, nullptr, nullptr);
}

// Returns the string value for key, or false if missing / not a string.
static bool get_string(sajson::value const& obj, const char* key, std::string& out)
{
    size_t idx = obj.find_object_key(sajson::string(key, strlen(key)));

    if (idx == obj.get_length())
    {
        return false;
    }

    sajson::value v = obj.get_object_value(idx);

    if (v.get_type() != sajson::TYPE_STRING)
    {
        return false;
    }

    out = v.as_string();
    return true;
}

libpico_result_t parse_response(
    libpico_http_response_t* response,
    libpico_http_status_t status,
    libpico_param_t* user)
{
    // make_request allocated this for exactly one request; always free it
    std::unique_ptr<updater_request_data_t> data(reinterpret_cast<updater_request_data_t*>(user));

    if (status != libpico_http_ok)
    {
        return libpico_ok;
    }

    size_t len = 0;
    libpico_http_response_body_len(response, &len);

    if (len == 0 || len > 1024 * 1024)
    {
        return libpico_ok;
    }

    std::string body(len, '\0');
    libpico_http_response_body(response, body.data(), body.size());

    const sajson::document& doc = sajson::parse(
        sajson::dynamic_allocation(),
        sajson::mutable_string_view(body.size(), body.data()));

    if (!doc.is_valid())
    {
        return libpico_ok;
    }

    const sajson::value& root = doc.get_root();

    if (root.get_type() != sajson::TYPE_OBJECT)
    {
        return libpico_ok;
    }

    std::string version;
    if (!get_string(root, "version", version))
    {
        return libpico_ok;
    }

    char ignoredVersion[100] = { 0 };
    size_t ignoredVersionLen = sizeof(ignoredVersion);

    libpico_config_string_get(
        data->config,
        "update_checks.ignored_version",
        ignoredVersion,
        &ignoredVersionLen);

    // ignoredVersion is always NUL terminated by libpico_config_string_get
    if (version == std::string(ignoredVersion) && !data->force)
    {
        return libpico_ok;
    }

    try
    {
        semver::version parsedVersion(version);
        semver::version currentVersion(libpico_version());

        if (parsedVersion > currentVersion)
        {
            std::string url;

            if (!get_string(root, "url", url) || !is_allowed_release_url(url))
            {
                return libpico_ok; // refuse to open anything we do not trust
            }

            show_available_update(
                data->wnd,
                data->config,
                version.c_str(),
                url.c_str());
        }
        else if (data->force)
        {
            show_no_update(data->wnd);
        }
    }
    catch (std::exception const&)
    {
        // unparsable version string from the server - ignore
    }

    return libpico_ok;
}

void make_request(libpico_config_t* config, libpico_mainwnd_t* wnd, bool force)
{
    char url[2048] = { 0 };
    size_t url_len = sizeof(url);

    if (libpico_config_string_get(config, "update_checks.url", url, &url_len) != libpico_ok
        || url[0] == '\0')
    {
        return;
    }

    updater_request_data_t* data = new updater_request_data_t();
    data->config = config;
    data->force = force;
    data->wnd = wnd;

    // ownership of data passes to parse_response
    libpico_http_get(url, parse_response, reinterpret_cast<libpico_param_t*>(data));
}

libpico_result_t check(libpico_menuitem_t* item, libpico_param_t* param)
{
    updater_request_data_t* data = reinterpret_cast<updater_request_data_t*>(param);
    make_request(data->config, data->wnd, data->force);
    return libpico_ok;
}

libpico_result_t on_events(
    libpico_event_t event,
    libpico_param_t* param,
    libpico_param_t* user)
{
    libpico_plugin_t* plugin = reinterpret_cast<libpico_plugin_t*>(user);

    switch (event)
    {
    case libpico_event_mainwnd_created:
    {
        libpico_config_t* config = nullptr;
        libpico_config_get(plugin, &config);

        bool enabled = false;
        if (libpico_config_bool_get(config, "update_checks.enabled", &enabled) != libpico_ok)
        {
            enabled = false;
        }

        if (enabled)
        {
            make_request(
                config,
                reinterpret_cast<libpico_mainwnd_t*>(param),
                false);
        }

        // Insert item in about menu to force a check for update
        libpico_menu_t* help;
        libpico_menu_get(reinterpret_cast<libpico_mainwnd_t*>(param), libpico_menu_help, &help);

        std::wstring check_for_update = get_i18n("amp_check_for_update");

        updater_request_data_t* data = new updater_request_data_t();
        data->config = config;
        data->force = true;
        data->wnd = reinterpret_cast<libpico_mainwnd_t*>(param);

        libpico_menu_insert_item(
            help,
            0,
            check_for_update.c_str(),
            check_for_update.size(),
            check,
            reinterpret_cast<libpico_param_t*>(data),
            nullptr);

        libpico_menu_insert_separator(
            help,
            1);

        break;
    }
    }

    return libpico_ok;
}

libpico_result_t init_updater(int version, libpico_plugin_t* plugin)
{
    if (version != LIBPICO_API_VERSION)
    {
        return libpico_version_mismatch;
    }

    return libpico_register_hook(plugin, on_events, reinterpret_cast<libpico_param_t*>(plugin));
}

LIBPICO_DEFINE_PLUGIN(
    "updater",
    "1.0",
    init_updater);
