#pragma once

// The main page's URL carries the password of the client's own API,
// `https://riot:<password>@127.0.0.1:<port>/`, which no title the core shows
// and no line it logs may hold.
//
// Deliberately free of any CEF dependency so it can be unit-tested without a
// CEF checkout, like `browser/path_guard.h`.

#include <string>
#include <string_view>

namespace userinfo
{
    /// `text` with the user and password left out of each URL in it: whatever
    /// stands before the last `@` between `://` and the end of the host.
    inline std::string strip(std::string_view text)
    {
        std::string out;
        out.reserve(text.size());

        size_t scheme;
        while ((scheme = text.find("://")) != std::string_view::npos)
        {
            out.append(text.substr(0, scheme + 3));
            text.remove_prefix(scheme + 3);

            size_t end = text.find_first_of("/?#\"' \t\r\n\v\f");
            if (end == std::string_view::npos)
                end = text.size();

            std::string_view authority = text.substr(0, end);
            size_t at = authority.rfind('@');
            out.append(at == std::string_view::npos ? authority : authority.substr(at + 1));
            text.remove_prefix(end);
        }

        out.append(text);
        return out;
    }
}
