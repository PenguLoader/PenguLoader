#include "doctest.h"

#include "utils/userinfo.h"

using userinfo::strip;

// The DevTools title and the preload's error log both pass through this; the
// main page's URL is `https://riot:<password>@127.0.0.1:<port>/index.html`.

TEST_CASE("a URL shows no password")
{
    CHECK(strip("https://riot:s3cret@127.0.0.1:51234/index.html")
          == "https://127.0.0.1:51234/index.html");
    CHECK(strip("https://user@host/?q=@a#b@c") == "https://host/?q=@a#b@c");
    CHECK(strip("https://plugins/a@b.js") == "https://plugins/a@b.js");
    CHECK(strip("https://riot:pw@127.0.0.1:1") == "https://127.0.0.1:1");
    CHECK(strip("about:blank") == "about:blank");
    CHECK(strip("") == "");
}

TEST_CASE("each URL in a text shows none")
{
    CHECK(strip("TypeError: at https://riot:pw@127.0.0.1:1/a.js and 'wss://u:p@h' then https://riot:x@h")
          == "TypeError: at https://127.0.0.1:1/a.js and 'wss://h' then https://h");
    CHECK(strip("['wss://u:p@h','https://a:b@c']") == "['wss://h','https://c']");
    CHECK(strip("no URL @ all") == "no URL @ all");
}
