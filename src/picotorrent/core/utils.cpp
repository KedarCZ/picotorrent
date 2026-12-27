#include "utils.hpp"

#include <wx/wxprec.h>
#ifndef WX_PRECOMP
#include <wx/wx.h>
#endif

#include <sstream>

#include <Windows.h>
#include <ShlObj.h>
#include <shlwapi.h>

namespace fs = std::filesystem;

using pt::Utils;

void Utils::openAndSelect(fs::path path)
{
    // Prefer the shell API: no command line quoting issues, and it handles
    // paths with spaces, commas and non-ASCII characters.
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(path.c_str());

    if (pidl != nullptr)
    {
        SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
        ILFree(pidl);
        return;
    }

    std::wstringstream ss;
    ss << L"explorer.exe /select,\"" << path.native() << L"\"";
    wxExecute(ss.str());
}

std::wstring Utils::toHumanFileSize(int64_t bytes)
{
    TCHAR buf[1024];
    StrFormatByteSize64(bytes, buf, 1024);
    return buf;
}

std::string Utils::toStdString(std::wstring const& input)
{
    if (input.empty()) { return std::string(); }

    int size = WideCharToMultiByte(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), NULL, 0, NULL, NULL);
    if (size <= 0) { return std::string(); }

    std::string result(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), &result[0], size, NULL, NULL);
    return result;
}

std::wstring Utils::toStdWString(std::string const& input)
{
    if (input.empty()) { return std::wstring(); }

    // Pass the real length (not -1) so the result has no embedded terminating NUL
    int size = MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), NULL, 0);
    if (size <= 0) { return std::wstring(); }

    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), &result[0], size);
    return result;
}
