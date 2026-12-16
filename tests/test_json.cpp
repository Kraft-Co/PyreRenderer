#include <string>

#include "asset/json.h"
#include "test.h"

using pyre::json::parse;
using pyre::json::Value;

TEST(json_values) {
    Value v;
    std::string e;
    CHECK(parse(R"({"a":[1,-2.5e2,true,null,"x\u00e9\ud83d\ude00\n"],"b":{}})", v, e));
    CHECK(v["a"].size() == 5);
    CHECK(v["a"][0].index() == 1);
    CHECK(v["a"][1].number() == -250.0);
    CHECK(v["a"][2].boolean());
    CHECK(v["a"][3].isNull());
    CHECK(v["a"][4].string() == "x\xC3\xA9\xF0\x9F\x98\x80\n");
    CHECK(v["b"].isObject());
    CHECK(v["missing"]["deeper"][7].number(9) == 9);
    CHECK(v["a"][1].index() == -1);
}

TEST(json_rejects_bad_input) {
    Value v;
    for (const char* bad : {"", "{", "[1,]", "{\"a\":}", "{a:1}", "01", "1.", "+1", "\"abc", "\"\\x\"",
                            "\"\\ud800\"", "nul", "[1] 2", "NaN", "1e999", "\"\x01\""}) {
        std::string e;
        CHECK(!parse(bad, v, e));
        CHECK(!e.empty());
    }
}

TEST(json_limits_nesting) {
    Value v;
    std::string e;
    CHECK(!parse(std::string(100000, '['), v, e));
}
