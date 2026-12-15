#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <yaml-cpp/yaml.h>

#include "day.h"
#include "pascha.h"
#include "template_backend.h"
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "byzantine_cal_config.h"
#include "backend.h"
#include "year_calendar.h"
#include "entry.h"

static int failures = 0;
#define CHECK(c)                                              \
  do {                                                        \
    if (!(c)) {                                               \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      ++failures;                                             \
    }                                                         \
  } while (0)

static bool day_ok(const std::string& s) { return bcal::parse_day(s).day.has_value(); }
using namespace std::chrono;

static bool is_pascha(int y, unsigned m, unsigned d) {
  return bcal::orthodox_pascha(y) == year{y} / month{m} / day{d};
}
template <class E, class F>
static bool throws(F f) {
  try { f(); } catch (const E&) { return true; }
  return false;
}
// A directory of its own that is removed, and the working directory restored, also if a check throws.
struct Sandbox {
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
      ("bcal-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::path cwd = std::filesystem::current_path();
  Sandbox() { std::filesystem::create_directories(dir); }
  ~Sandbox() {
    std::error_code ec;
    std::filesystem::current_path(cwd, ec);
    std::filesystem::remove_all(dir, ec);
  }
  std::filesystem::path write(const char* name, const std::string& text) const {
    std::filesystem::create_directories((dir / name).parent_path());
    std::ofstream(dir / name) << text;
    return dir / name;
  }
};
static bcal::Entry load_one(const std::filesystem::path& file) { return bcal::load_entry_file(file).at(0); }
// A non-empty `body` is the text of the file `file` of the entry, which a template reads with read_file_content().
static bcal::Entry make_entry(const char* name, const char* type, std::vector<bcal::EntryDay> days, const char* body = "") {
  static Sandbox bodies;
  static int count = 0;
  bcal::Entry e;
  e.name = name;
  e.type = type;
  if (*body) e.file = bodies.write(("body" + std::to_string(++count) + ".md").c_str(), std::string("---\nname: x\n---\n\n") + body + "\n\n");
  e.days = std::move(days);
  return e;
}
static bcal::Day D(const char* s) { return *bcal::parse_day(s).day; }
// A language from the language files of the sources.
static bcal::Language lang(const char* name = "en_US") {
  static const bcal::ByzantineCalConfig config(BCAL_TEST_CONFIG);
  return bcal::Language(config.find_language_file(name),
                        [&](const std::string& l) { return config.find_language_file(l); });
}
// For language files without a fallback.
static const bcal::LanguageFileFinder no_fallback = [](const std::string& l) -> std::filesystem::path {
  throw bcal::ConfigFileError("no language file for " + l);
};

int main() {
  for (auto s : {"25.12", "6.1", "06.01", "29.02", "31.12", "p", "p+39", "p-7d",
                 "p-7w", "p-7w<wed", "p+1w>sun", "P+3"})
    CHECK(day_ok(s));
  for (auto s : {"", "0612", "12/25", "32.01", "31.04", "30.02", "00.05", "1.13",
                 "1.2.3", "a.b", "p+", "p+3x", "p-7w<xyz", "p-7w<", " 1.1", "p+99999", "e+39"})
    CHECK(!day_ok(s));

  for (auto s : {"03.10!", "3.10!", "29.02!"}) CHECK(day_ok(s) && D(s).no_offset);
  CHECK(!D("03.10").no_offset);
  for (auto s : {"p!", "p!+3", "p!-7w<wed"}) CHECK(day_ok(s) && !D(s).no_offset);   // ! has no effect
  for (auto s : {"p!x", "p+3!", "p!!", "03.10+!", "03.10+1x", "03.10!x", "03.10!!", "!03.10", "!"}) CHECK(!day_ok(s));
  for (auto s : {"03.10>wed", "03.10!<wed", "3.10!>sun"}) CHECK(day_ok(s));
  CHECK(D("03.10+1w>sun").offset_days == 7 && D("03.10+1w>sun").next_weekday == 6 && D("03.10!-2d").offset_days == -2 && D("03.10!-2d").no_offset);
  CHECK(D("03.10!>wed").no_offset && D("03.10!>wed").next_weekday == 2 && D("03.10<mon").prev_weekday == 0 && !D("03.10<mon").no_offset);
  for (auto s : {"P+1W", "03.10+1W>SUN", "03.10+0"}) CHECK(day_ok(s));
  CHECK(!day_ok("p+00001") && !day_ok("p+12345") && bcal::parse_day("p+3!").error.find("p!+3") != std::string::npos);
  for (auto s : {"03.10>", "03.10!>xyz", "03.10>wed!", "03.10<wed>fri"}) CHECK(!day_ok(s));
  // --- a date or a range of dates
  {
    auto r = bcal::parse_day_range("01.12..07.12");
    CHECK(r.range && r.range->start.month == 12 && r.range->start.day == 1 && r.range->end && r.range->end->day == 7);
    r = bcal::parse_day_range("06.12");
    CHECK(r.range && r.range->start.day == 6 && !r.range->end);
    r = bcal::parse_day_range("p-7..p");
    CHECK(r.range && r.range->start.offset_days == -7 && r.range->end && r.range->end->offset_days == 0);
    CHECK(bcal::parse_day_range("03.10!..07.10").range->start.no_offset);
    CHECK(bcal::parse_day_range("15.12..05.01").range);   // crosses New Year
    auto error = [](const char* text) { return bcal::parse_day_range(text).error; };
    CHECK(error("p..p-7") == "range \"p..p-7\" ends before it starts");
    CHECK(error("01.12..02.12..03.12") == "range \"01.12..02.12..03.12\" has more than one \"..\"");
    CHECK(error("x").rfind("invalid date: ", 0) == 0 && error("01.12..x").rfind("invalid date: ", 0) == 0 && error("x..01.12").rfind("invalid date: ", 0) == 0);
    CHECK(error("").rfind("invalid date: ", 0) == 0 && !bcal::parse_day_range("06.12").range->end);
  }

  auto d = bcal::parse_day("p-7w<wed");
  CHECK(d.day && d.day->offset_days == -49 && d.day->prev_weekday == 2);

  // --- Orthodox Pascha (Gregorian dates)
  const int pascha[][3] = {{2000, 4, 30}, {2012, 4, 15}, {2019, 4, 28}, {2023, 4, 16}, {2024, 5, 5},
                           {2025, 4, 20}, {2026, 4, 12}, {2027, 5, 2},  {2028, 4, 16}};
  for (const auto& p : pascha) CHECK(is_pascha(p[0], p[1], p[2]));
  CHECK(throws<std::out_of_range>([] { bcal::orthodox_pascha(0); }));
  CHECK(throws<std::out_of_range>([] { bcal::orthodox_pascha(10000); }));

  // --- YearCalendar: size, iteration, queries
  {
    bcal::YearCalendar c(2028);                // leap year
    CHECK(c.size() == 366 && c.year() == 2028 && c.offset_days() == 0 && bcal::YearCalendar(2027).size() == 365);
    CHECK(c.pascha() == year{2028} / April / 16 && bcal::YearCalendar(2026, 13).offset_days() == 13);
    CHECK(c.begin()->date == year{2028} / January / 1);
    CHECK((c.end() - 1)->date == year{2028} / December / 31);
    CHECK(c.at(2, 29).date == year{2028} / February / 29);
    CHECK(c.at(year{2028} / March / 1).weekday() == Wednesday && c.at(3, 1).entries.empty());
    // invalid values are rejected, not truncated (257 would wrap to 1)
    const unsigned bad[][2] = {{1, 257}, {257, 1}, {0, 0}, {13, 1}, {4, 31}};
    for (const auto& b : bad) CHECK(throws<std::out_of_range>([&] { c.at(b[0], b[1]); }));
    CHECK(throws<std::out_of_range>([&] { c.at(year{2029} / January / 1); }));
    CHECK(throws<std::out_of_range>([] { bcal::YearCalendar(2027).at(2, 29); }));
    // limit_to: only the days of a range, in Gregorian dates, and the entries on none of them are skipped
    {
      auto in_range = [](const char* range, int offset, std::initializer_list<const char*> dates) {
        bcal::YearCalendar l(2026, offset);   // with 13: 25.12 is on 7 January, 06.12 on 19 December, "p" is 12 April
        l.limit_to(*bcal::parse_day_range(range).range);
        std::string out;
        for (const char* d : dates) out += l.add_entry(make_entry(d, "", {{D(d), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}})) ? "+" : "-";
        return out + std::to_string(l.entries().size());
      };
      CHECK(in_range("05.01..10.01", 13, {"25.12", "06.12", "p"}) == "+--1");        // 7 January only: the range is not shifted
      CHECK(in_range("19.12", 13, {"25.12", "06.12"}) == "-+1");                     // one date
      CHECK(in_range("p-7..p", 13, {"p-3", "p", "p+1", "25.12"}) == "++--2");        // Pascha relative
      CHECK(in_range("20.12..05.01", 0, {"06.01", "19.12", "20.12", "31.12", "05.01", "01.01"}) == "--++++4");   // both parts in the year
      CHECK(in_range("p..p", 0, {"p", "p+1"}) == "+-1");
      CHECK(in_range("05.01..10.01", 13, {"30.12", "28.12"}) == "-+1");               // the end is not shifted: 30.12 is on 12 January
      CHECK(in_range("p..30.04", 0, {"p", "p+18", "p+19"}) == "++-2");                // Pascha start, fixed end
      bcal::YearCalendar twice(2026);
      twice.limit_to(*bcal::parse_day_range("01.01").range);
      twice.limit_to(*bcal::parse_day_range("02.01").range);                         // the second range replaces the first
      CHECK(!twice.add_entry(make_entry("a", "", {{D("01.01"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}})) &&
            twice.add_entry(make_entry("b", "", {{D("02.01"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}})));
    }
    // '!': the date is not shifted by the offset (each end of a range for itself)
    bcal::YearCalendar o(2026, 13);
    o.add_entry(make_entry("Fixed", "", {{D("03.10!"), "", std::nullopt, bcal::all_weekdays(), {}},
                                         {D("03.10"), "", std::nullopt, bcal::all_weekdays(), {}},
                                         {D("01.02!"), "", D("03.02"), bcal::all_weekdays(), {}},
                                         {D("31.12!"), "", D("02.01!"), bcal::all_weekdays(), {}}}));
    CHECK(o.at(10, 3).entries.size() == 1 && o.at(10, 16).entries.size() == 1);                       // 03.10! and 03.10
    CHECK(o.at(2, 1).entries.size() == 1 && o.at(2, 16).entries.size() == 1 && o.at(2, 17).entries.empty());   // 01.02! .. 03.02 + 13
    CHECK(o.at(12, 30).entries.empty() && o.at(12, 31).entries.size() == 1 && o.at(1, 1).entries.size() == 1 && o.at(1, 2).entries.size() == 1 && o.at(1, 3).entries.empty());   // across New Year
    {   // a shift to a weekday after the offset: 3 Oct 2026 is a Saturday, 16 Oct a Friday
      bcal::YearCalendar sh(2026, 13);
      sh.add_entry(make_entry("Shift", "", {{D("03.10!>wed"), "", std::nullopt, bcal::all_weekdays(), {}},
                                            {D("03.10>wed"), "", std::nullopt, bcal::all_weekdays(), {}},
                                            {D("03.10!<wed"), "", std::nullopt, bcal::all_weekdays(), {}}}));
      CHECK(sh.at(10, 7).entries.size() == 1 && sh.at(10, 21).entries.size() == 1 && sh.at(9, 30).entries.size() == 1);
      CHECK(sh.at(10, 3).entries.empty() && sh.at(10, 16).entries.empty());
      bcal::YearCalendar of(2026, 13);   // an offset of days, then the shift: 3 Oct + 7 days is a Saturday, the next Sunday is 11 Oct
      of.add_entry(make_entry("Off", "", {{D("03.10!+1w>sun"), "", std::nullopt, bcal::all_weekdays(), {}}}));
      CHECK(of.at(10, 11).entries.size() == 1 && of.at(10, 10).entries.empty());
      bcal::YearCalendar far(2026, 0);   // 1 Jan 2024 + 770 days: a date from two years back
      far.add_entry(make_entry("Far", "", {{D("01.01+110w"), "", std::nullopt, bcal::all_weekdays(), {}}}));
      CHECK(far.at(2, 9).entries.size() == 1);
      // ranges, a shift into the next year, and 29.02 in a year without it
      bcal::YearCalendar rg(2026, 0);
      rg.add_entry(make_entry("R", "", {{D("03.10>wed"), "", D("09.10"), bcal::all_weekdays(), {}},
                                        {D("30.12>mon"), "", std::nullopt, bcal::all_weekdays(), {}},
                                        {D("29.02>mon"), "", std::nullopt, bcal::all_weekdays(), {}}}));
      CHECK(rg.at(10, 6).entries.empty() && rg.at(10, 7).entries.size() == 1 && rg.at(10, 9).entries.size() == 1 && rg.at(10, 10).entries.empty());
      CHECK(rg.at(1, 5).entries.size() == 1 && rg.at(1, 4).entries.empty());   // 30.12.2025 is a Tuesday: the next Monday is 5.1.
    }
    bcal::YearCalendar w(2026, 13);                                    // with apply_to, with Pascha, and 29.02!
    w.add_entry(make_entry("Mon", "", {{D("01.10!"), "", D("14.10!"), {0}, {}}, {D("01.01!"), "", D("p"), {6}, {}}}));
    CHECK(w.at(10, 5).entries.size() == 1 && w.at(10, 12).entries.size() == 1 && w.at(10, 6).entries.empty() && w.at(10, 19).entries.empty());
    CHECK(w.at(1, 4).entries.size() == 1 && w.at(1, 1).entries.empty() && w.at(4, 12).entries.size() == 1);   // Sundays from 1 January to Pascha
    bcal::YearCalendar leap(2028, 13);
    leap.add_entry(make_entry("Leap", "", {{D("29.02!"), "", std::nullopt, bcal::all_weekdays(), {}}}));
    CHECK(leap.at(2, 29).entries.size() == 1 && leap.at(3, 13).entries.empty());
    for (int bad_year : {0, 10000}) CHECK(throws<std::invalid_argument>([&] { bcal::YearCalendar{bad_year}; }));
    for (int ok : {1, 2012, 2100, 9999}) CHECK(!throws<std::invalid_argument>([&] { bcal::YearCalendar{ok}; }));
  }

  // --- the files backend: the files of the entries of the calendar, once each
  {
    auto in_file = [](const char* file, const char* name, const char* type) {
      auto entry = make_entry(name, type, {{D("01.01"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}});
      entry.file = file;
      return entry;
    };
    bcal::YearCalendar c(2026);
    c.add_entry(in_file("/x/a.md", "A", "saint"));
    c.add_entry(in_file("/x/b.yaml", "B", "event"));
    c.add_entry(in_file("/x/../x/b.yaml", "C", ""));    // the second entry of a file
    c.add_entry(in_file("rel/it's here.md", "D", "saint"));
    auto off = make_entry("E", "saint", {{D("29.02"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}});   // on no day of 2026
    off.file = "/x/e.md";
    c.add_entry(off);
    const auto j = bcal::find_backend("files").model(c, lang());
    CHECK(j["year"] == 2026 && j["ui"]["fasting"] == "Fasting" && j["files"].size() == 4 && j["files"][3]["name"] == "e.md");
    CHECK(j["files"][3]["entries"][0]["_days"].empty() && j["files"][0]["entries"][0]["_days"][0]["date"] == "2026-01-01");   // E is on no day
    CHECK(j["files"][0]["path"] == "/x/a.md" && j["files"][0]["directory"] == "/x" && j["files"][0]["name"] == "a.md");
    CHECK(j["files"][0]["stem"] == "a" && j["files"][0]["extension"] == ".md" && j["files"][0]["entries"].size() == 1);
    CHECK(j["files"][1]["entry_name"] == "B" && j["files"][1]["title"] == "" && j["files"][1]["name"] == "b.yaml");   // of its first entry
    CHECK(j["files"][1]["path"] == "/x/b.yaml" && j["files"][1]["entries"].size() == 2 && j["files"][1]["entries"][1]["name"] == "C");
    CHECK(j["files"][1]["entries"][0]["type"] == "event" && j["files"][1]["entries"][0]["fields"].is_object());
    const std::string relative = j["files"][2]["path"];
    CHECK(relative.front() == '/' && relative.size() > 17 && relative.compare(relative.size() - 17, 17, "/rel/it's here.md") == 0 && j["files"][2]["stem"] == "it's here");
    CHECK(j["files"][0]["relative"] == std::filesystem::path("/x/a.md").lexically_relative(std::filesystem::current_path()).string());   // no project directory: the current one
    const auto in_x = bcal::find_backend("files").model(c, lang(), "/x/");   // the files are in /x, the project too
    CHECK(in_x["files"][0]["relative"] == "a.md" && in_x["files"][0]["relative_directory"] == "." && in_x["files"][1]["relative"] == "b.yaml");
    const auto in_y = bcal::find_backend("files").model(c, lang(), "/y");    // the project is elsewhere
    CHECK(in_y["files"][0]["relative"] == "../x/a.md" && in_y["files"][0]["relative_directory"] == "../x");
    const auto in_sub = bcal::find_backend("files").model(c, lang(), "/");
    CHECK(in_sub["files"][1]["relative"] == "x/b.yaml" && in_sub["files"][1]["relative_directory"] == "x");
    // the file of an entry is known to the templates of the other backends
    const auto ev = bcal::find_backend("events").model(c, lang(), "/y");
    const auto& on_new_year = ev["days"][0]["entries"];                  // A, B, C and D are on 1 January
    CHECK(on_new_year.size() == 4 && on_new_year[0]["_file"]["path"] == "/x/a.md" && on_new_year[0]["_file"]["relative"] == "../x/a.md");
    CHECK(on_new_year[1]["_file"]["name"] == "b.yaml" && on_new_year[2]["_file"]["path"] == "/x/b.yaml" && on_new_year[0]["_file"]["stem"] == "a");
    CHECK(bcal::find_backend("calendar").model(c, lang(), "/x")["days"][0]["entries"][0]["_file"]["relative_directory"] == ".");
    CHECK(make_entry("N", "", {{D("01.01"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}}).file.empty());   // not from a file
    CHECK(bcal::generate(bcal::find_backend("files"), "{% for f in files %}{{ escape_sh(f.name) }};{% endfor %}", c, lang()) == "'a.md';'b.yaml';'it'\\''s here.md';'e.md';");
    {
      auto e = make_entry("T", "", {{D("06.12"), "Feast", std::nullopt, bcal::all_weekdays(), {{"note", "x"}}}, {D("29.02"), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}});
      bcal::YearCalendar t(2026);
      t.add_entry(e);
      const auto entry = bcal::find_backend("files").model(t, lang())["files"][0]["entries"][0];
      CHECK(entry["title"] == "Feast" && entry["_days"].size() == 1);
      CHECK(entry["_days"][0]["date"] == "2026-12-06" && entry["_days"][0]["title"] == "Feast" && entry["_days"][0]["data"]["note"] == "x");
    }
    // sort_by_date: by the first day of an entry in the year, the files without a day last
    bcal::YearCalendar by_date(2026);
    auto dated = [&](const char* file, const char* date) {
      auto e = make_entry(file, "", {{D(date), "", std::nullopt, bcal::all_weekdays(), nlohmann::json::object()}});
      e.file = std::string("/x/") + file;
      by_date.add_entry(e);
    };
    dated("late.md", "20.12"); dated("none.md", "29.02"); dated("early.md", "05.01"); dated("both.md", "20.12");
    dated("late.md", "06.01");   // the second entry of a file with an earlier day
    auto names = [&](bool sort) {
      std::string out;
      const auto model = bcal::find_backend("files").model(by_date, lang(), "/x", sort);
      for (const auto& f : model["files"]) out += f["name"].get<std::string>() + ";";
      return out;
    };
    CHECK(names(false) == "late.md;none.md;early.md;both.md;");
    CHECK(names(true) == "early.md;late.md;both.md;none.md;");
  }

  // --- templates
  {
    auto render = [](const char* t, const nlohmann::json& model = {{"year", 2026}}) { return bcal::render_template(model, t); };
    CHECK(render("{{ year }}") == "2026");
    CHECK(render("## {{ year }}") == "## 2026");                      // not an inja line statement
    CHECK(render("{% for d in days %}\n{{ d }};\n{% endfor %}\n", {{"days", {1, 2}}}) == "1;\n2;\n");
    CHECK(render("%% for d in days\n{{ d }};\n%% endfor\n", {{"days", {1, 2}}}) == "1;\n2;\n");
    CHECK(bcal::escape_markdown("a|b `c` *d* _e_ [f](g) <h> #i +j -k l. m! ~n &o \\p") ==
          "a\\|b \\`c\\` \\*d\\* \\_e\\_ \\[f\\]\\(g\\) \\<h\\> \\#i \\+j \\-k l\\. m\\! \\~n \\&o \\\\p");
    CHECK(bcal::escape_markdown("plain text 123") == "plain text 123");
    CHECK(bcal::escape_markdown("a\nb\r\nc") == "a<br>b<br>c" && bcal::escape_markdown("") == "");
    CHECK(render("{{ escape_markdown(\"a|b_c\") }}") == "a\\|b\\_c");
    CHECK(throws<bcal::TemplateError>([&] { render("{{ escape_markdown(1) }}"); }));   // the escape functions need text
    CHECK(render("{{ dump(\"a|b\") }}|{{ dump([\"a\", 1]) }}|{{ dump({\"k\": 2}) }}|{{ dump(1.5) }}") == "a|b|[\"a\",1]|{\"k\":2}|1.5");
    CHECK(throws<bcal::TemplateError>([&] { render("{% if %}"); }));
    CHECK(throws<bcal::TemplateError>([&] { render("{{ no_such_value }}"); }));
    // any failure caused by a template, e.g. a list that cannot be allocated
    CHECK(throws<bcal::TemplateError>([&] { render("{{ range(99999999999999) }}"); }));
    CHECK(throws<bcal::TemplateError>([&] { render("{{ 1 / 0 }}"); }));
    CHECK(throws<bcal::TemplateError>([&] { render("{{ escape_markdown() }}"); }));
    CHECK(throws<bcal::TemplateError>([&] { render("{{ upper(1) }}"); }));
    CHECK(render("{{ floor(7 / 2) }} {{ floor(-0.5) }} {{ floor(4) }} {{ floor(5 / 2) * 2 }}") == "3 -1 4 4");
    CHECK(throws<bcal::TemplateError>([&] { render("{{ floor(\"x\") }}"); }));
    CHECK(throws<bcal::TemplateError>([&] { render("{{ floor(1e19) }}"); }) && render("{{ floor(9007199254740993) }}") == "9007199254740993");
    CHECK(render("x\n  {% if true %}\ny\n  {% endif %}\nz") == "x\ny\nz");   // spaces before a block are removed
    CHECK(render("%% for i in [7, 8]\n{{ loop.index }}-{{ loop.index1 }}\n%% endfor") == "0-1\n1-2\n");   // loop.index is 0-based
    CHECK(bcal::escape_sh("a b") == "'a b'" && bcal::escape_sh("it's") == "'it'\\''s'" && bcal::escape_sh("") == "''");
    CHECK(render("{{ escape_sh(\"a b\") }}") == "'a b'");
    {
      Sandbox sb;
      const auto md = sb.write("a.md", "---\nname: A\n---\n\n\n  indented *body*\n---\nmore\n");
      const auto plain = sb.write("b.md", "no header\n");
      const auto crlf = sb.write("d.md", "---\r\nname: D\r\n---\r\n\r\nx\r\ny\r\n\r\n");
      const auto only = sb.write("e.md", "---\nname: E\n---\n");
      const auto bom = sb.write("f.md", "\xEF\xBB\xBF---\nname: F\n---\nz\n");
      const auto yaml = sb.write("c.yaml", "---\nname: C\n---\nname: D\n");
      {   // read_file_content(path, shift) moves the # headings, but not in a code block, and keeps the line ends
        const auto text = bcal::shift_headings("# A\n## B\n#C\n####### x\n```\n# code\n```\nsome # text\n   ### D\r\n#", 1);
        CHECK(text == "## A\n### B\n#C\n####### x\n```\n# code\n```\nsome # text\n   #### D\r\n##");
        CHECK(bcal::shift_headings("# A\n###### B\n", 2) == "### A\n###### B\n" && bcal::shift_headings("## A\n# B", -3) == "# A\n# B");
        CHECK(bcal::shift_headings("", 1).empty() && bcal::shift_headings("\n\n", 1) == "\n\n" && bcal::shift_headings("# x", 0) == "# x");
        CHECK(bcal::shift_headings("````\n```\n# in\n```js\n# in\n````\n# out\n~~~\n# in\n~~~\n#\tTab\n#!sh\n# A #\n", 1) ==
              "````\n```\n# in\n```js\n# in\n````\n## out\n~~~\n# in\n~~~\n##\tTab\n#!sh\n## A #\n");
        CHECK(bcal::shift_headings("    # code\n# x", 1) == "    # code\n## x");
        CHECK(throws<bcal::TemplateError>([&] { render("{{ read_file_content(f, \"x\") }}", {{"f", sb.dir.string()}}); }));
        const auto md2 = sb.write("h.md", "---\nname: H\n---\n\n# Title\ntext\n");
        CHECK(render("{{ read_file_content(f, 1) }}", {{"f", md2.string()}}) == "## Title\ntext");
      }
      const auto body = [&](const std::filesystem::path& f) { return render("{{ read_file_content(f) }}", {{"f", f.string()}}); };
      CHECK(body(md) == "  indented *body*\n---\nmore" && body(plain) == "no header\n" && body(crlf) == "x\r\ny" && body(only) == "" && body(bom) == "z" && body(yaml) == "---\nname: C\n---\nname: D\n");
      CHECK(throws<bcal::TemplateFileError>([&] { body(sb.dir / "none.md"); }));
      const auto open = sb.write("g.md", "---\nname: G\n");
      CHECK(throws<bcal::TemplateError>([&] { body(open); }));   // the header is not closed
    }
    // fold(text, octets) in a template
    CHECK(render("{{ fold(\"abcdefgh\", 5) }}") == "abcde\n fgh" && render("{{ fold(\"SUMMARY:\" + escape_ics(x), 8) }}", {{"x", "a,b"}}) == "SUMMARY:\n a\\,b");
    CHECK(throws<bcal::TemplateError>([&] { render("{{ fold(\"abc\", 1) }}"); }) && throws<bcal::TemplateError>([&] { render("{{ fold(\"abc\") }}"); }));
    // templates are read from files
    const std::string list = std::string(BCAL_TEST_TPL_DIR) + "/list.txt.inja";
    CHECK(bcal::read_template(list) == "{{ year }};{{ pascha }}\n");
    CHECK(throws<bcal::TemplateFileError>([&] { bcal::read_template(std::string(BCAL_TEST_TPL_DIR) + "/nope.inja"); }));
    CHECK(throws<bcal::TemplateFileError>([&] { bcal::read_template(BCAL_TEST_TPL_DIR); }));   // a directory
    // {% include %} is found through the finder, not in the current directory
    {
      Sandbox sb;
      sb.write("one/nav.inc", "[nav one]");
      sb.write("two/nav.inc", "[nav two]");
      sb.write("two/foot.inc", "[foot {% include \"nav.inc\" %}]");   // an include of an include
      sb.write("two/sub/deep.inc", "[deep]");
      sb.write("loop.inc", "{% include \"loop.inc\" %}");
      const bcal::TemplateFinder find = [&](const std::string& name) -> std::filesystem::path {
        for (const char* d : {"one", "two"})
          if (std::filesystem::is_regular_file(sb.dir / d / name)) return sb.dir / d / name;
        throw bcal::ConfigFileError("cannot find the template " + name);
      };
      auto inc = [&](const char* text) { return bcal::render_template({{"year", 2026}}, text, find); };
      CHECK(inc("{% include \"nav.inc\" %}|{{ year }}") == "[nav one]|2026");                     // the first directory wins
      CHECK(inc("{% include \"foot.inc\" %}") == "[foot [nav one]]" && inc("{% include \"sub/deep.inc\" %}") == "[deep]");
      CHECK(throws<bcal::ConfigFileError>([&] { inc("{% include \"nope.inc\" %}"); }));          // not found: like a missing template
      CHECK(throws<bcal::TemplateError>([&] { inc("{% include \"../one/nav.inc\" %}"); }));      // no ..: the file exists
      sb.write("one/broken.inc", "line\n{% if %}");
      try { inc("{% include \"broken.inc\" %}"); CHECK(false); } catch (const bcal::TemplateError& e) { CHECK(std::string(e.what()).rfind("in include \"broken.inc\": ", 0) == 0); }   // names the file
      CHECK(throws<bcal::TemplateError>([&] { inc(("{% include \"" + (sb.dir / "one/nav.inc").string() + "\" %}").c_str()); }));   // no absolute name
      CHECK(throws<bcal::TemplateError>([&] { sb.write("one/a.inc", "{% include \"b.inc\" %}"); sb.write("one/b.inc", "{% include \"a.inc\" %}"); inc("{% include \"a.inc\" %}"); }));   // a cycle
      std::filesystem::current_path(sb.dir / "one");                                               // without a finder: the current directory
      CHECK(bcal::render_template({{"year", 2026}}, "{% include \"nav.inc\" %}") == "[nav one]");
    }
  }

  {
    CHECK(bcal::escape_html("a<b>&\"c\" 'd'\r\ne") == "a&lt;b&gt;&amp;&quot;c&quot; &#39;d&#39;<br>e" && bcal::escape_html("") == "");
    CHECK(bcal::escape_ics("a,b;c\\d\r\ne") == "a\\,b\\;c\\\\d\\ne" && bcal::escape_ics("") == "");
    CHECK(bcal::fold_lines("a\nb\n", 75) == "a\nb\n" && bcal::fold_lines("", 75).empty() && bcal::fold_lines("a", 75) == "a");
    CHECK(bcal::fold_lines(std::string(80, 'x') + "\n", 75) == std::string(75, 'x') + "\n " + std::string(5, 'x') + "\n");
    CHECK(bcal::fold_lines(std::string(75, 'x') + "\n", 75) == std::string(75, 'x') + "\n");   // fits
    CHECK(bcal::fold_lines(std::string(76, 'x'), 75) == std::string(75, 'x') + "\n x");
    CHECK(bcal::fold_lines(std::string(75 + 74 + 74, 'x') + "\n", 75) ==
          std::string(75, 'x') + "\n " + std::string(74, 'x') + "\n " + std::string(74, 'x') + "\n");
    CHECK(bcal::fold_lines("a\r\nb\r\n", 75) == "a\r\nb\r\n" && bcal::fold_lines(std::string(8, 'x'), 5) == "xxxxx\n xxx");
    CHECK(bcal::fold_lines("xxxxxxxx\r\nyy\r\n", 5) == "xxxxx\r\n xxx\r\nyy\r\n");                    // the line ends stay
    CHECK(bcal::fold_lines("abcdefghij\rklm\r", 4) == "abcd\r efg\r hij\rklm\r" && bcal::fold_lines("ab\r\r\n", 75) == "ab\r\r\n");
    CHECK(bcal::fold_lines("abc\xE2\x82\xAC" "d", 5) == "abc\n \xE2\x82\xAC" "d");               // not inside the euro sign
    CHECK(bcal::fold_lines(std::string(100, '\x80') + "\n", 75).size() > 100);   // invalid UTF-8 ends
    // 74 octets, then a 2-octet character that would end at octet 76: it moves to the next line
    CHECK(bcal::fold_lines(std::string(74, 'x') + "\xC3\xA4\n", 75) == std::string(74, 'x') + "\n \xC3\xA4\n");
    // line modes
    const std::string mixed = "a\r\nb\rc\nd\n\n";
    CHECK(bcal::apply_line_mode(mixed, "preserve") == mixed);
    CHECK(bcal::apply_line_mode(mixed, "lf") == "a\nb\nc\nd\n\n" && bcal::apply_line_mode(mixed, "crlf") == "a\r\nb\r\nc\r\nd\r\n\r\n");
    CHECK(bcal::apply_line_mode("no end", "crlf") == "no end" && bcal::apply_line_mode("", "lf").empty());
    CHECK(throws<std::invalid_argument>([&] { bcal::apply_line_mode("a", "cr"); }));
    CHECK(bcal::apply_line_mode("a\r\r\nb", "lf") == "a\n\nb");   // \r and \r\n are two line ends
    CHECK(throws<std::invalid_argument>([&] { bcal::apply_line_mode("a", "dos"); }));
  }

  // --- backends
  {
    const std::string tpl = BCAL_TPL_DIR;
    auto text_of = [&](const char* backend, const char* template_file, const bcal::YearCalendar& c, const bcal::Language& l = lang()) {
      return bcal::generate(bcal::find_backend(backend), bcal::read_template(tpl + "/" + template_file), c, l);
    };
    const bcal::Weekdays weekdays{0, 1, 2, 3, 4};
    bcal::YearCalendar c(2026, 13);
    c.add_entry(make_entry("Rules", "fasting", {{D("p-48"), "", D("p-1"), weekdays, {{"fasting", "no_meat"}}},
                                                {D("25.12"), "Nativity <b>&", std::nullopt, bcal::all_weekdays(), {{"fasting", "no_fish"}}}}));
    c.add_entry(make_entry("Later", "", {{D("25.12"), "", std::nullopt, bcal::all_weekdays(), {{"fasting", "no_oil"}}},
                                         {D("p+1"), "", std::nullopt, bcal::all_weekdays(), {{"fasting", {"a", "b"}}}}}));
    const auto j = bcal::find_backend("calendar").model(c, lang());
    CHECK(j["year"] == 2026 && j["offset_days"] == 13 && j["pascha"] == "2026-04-12" && j["ui"]["fasting"] == "Fasting");
    CHECK(j["months"][0]["name"] == "January" && j["months"][0]["number"] == 1 && j["months"][0]["days"].size() == 1);
    const auto& nativity = j["months"][0]["days"][0];                  // 25.12.2025 + 13
    CHECK(nativity["date"] == "2026-01-07" && nativity["date_basic"] == "20260107" && nativity["weekday"] == 3);
    CHECK(nativity["weekday_name"] == "Wednesday" && nativity["day"] == 7 && nativity["month"] == 1);
    CHECK(nativity["data"]["fasting"] == "no_oil" && nativity["entries"].size() == 2);   // the last item with a rule wins
    {
      // A key with `!` is not replaced by a later item; two fixed items are an error.
      auto fixed = [&](const char* name, int line, const char* value, bool bang) {
        bcal::EntryDay d{D("25.12"), "", std::nullopt, bcal::all_weekdays(), {{"k", value}}};
        if (bang) d.fixed["k"] = line;
        return make_entry(name, "", {d});
      };
      bcal::YearCalendar f(2026, 13);
      f.add_entry(fixed("A", 3, "a", true));
      f.add_entry(fixed("B", 0, "b", false));
      CHECK(bcal::find_backend("calendar").model(f, lang())["months"][0]["days"][0]["data"]["k"] == "a");
      f.add_entry(fixed("C", 7, "c", true));
      CHECK(throws<bcal::ConfigError>([&] { bcal::find_backend("calendar").model(f, lang()); }));
    }
    CHECK(j["months"][1]["days"].size() == 5 && j["months"][1]["days"][0]["date"] == "2026-02-23");   // Mon-Fri of Lent
    CHECK(j["months"][1]["days"][0]["data"]["fasting"] == "no_meat" && j["months"][1]["days"][0]["entries"][0]["name"] == "Rules");
    {   // with a range, the months of the range only, and their grids as before
      bcal::YearCalendar part(2026, 0);
      part.limit_to(*bcal::parse_day_range("25.02..03.03").range);
      const auto m = bcal::find_backend("calendar").model(part, lang())["months"];
      CHECK(m.size() == 2 && m[0]["number"] == 2 && m[1]["number"] == 3 && m[0]["weeks"].size() == 5);
      bcal::YearCalendar year_end(2026, 0);
      year_end.limit_to(*bcal::parse_day_range("20.12..10.01").range);
      const auto ym = bcal::find_backend("calendar").model(year_end, lang())["months"];
      CHECK(ym.size() == 2 && ym[0]["number"] == 1 && ym[1]["number"] == 12 && ym[1]["weeks"].size() == 5);
      bcal::YearCalendar outside(2026, 0);
      outside.limit_to(*bcal::parse_day_range("29.02").range);   // no 29 February in 2026
      CHECK(bcal::find_backend("calendar").model(outside, lang())["months"].empty());
      bcal::YearCalendar none(2026, 0);
      CHECK(bcal::find_backend("calendar").model(none, lang())["months"].size() == 12);
    }
    CHECK(j["days"].size() == 7 * 5 + 2 && j["months"].size() == 12);   // 7 weeks of Lent, 7 Jan and 13 April; all months
    CHECK(j["months"][3]["days"].back()["data"]["fasting"] == nlohmann::json::array({"a", "b"}));   // as it is
    const auto& cal = j;
    const auto& feb = cal["months"][1];                                // February 2026 starts on a Sunday
    CHECK(feb["days"].size() == 5 && feb["days"][0]["date"] == "2026-02-23" && feb["days"][0]["data"]["fasting"] == "no_meat");
    CHECK(cal["months"][4]["days"].empty() && cal["months"][4]["weeks"].size() == 5);   // May: a grid, but no rule
    CHECK(cal["days"][0]["date"] == "2026-01-07" && cal["days"][0]["data"]["fasting"] == "no_oil");
    CHECK(cal["months"][11]["weeks"].back()[3]["date"] == "2026-12-31");
    bcal::YearCalendar other(2026, 0);                                 // an entry without a rule is on a day as well
    other.add_entry(make_entry("Saint", "saint", {{D("06.12"), "", std::nullopt, bcal::all_weekdays(), {{"link", "https://x"}}}}));
    const auto saints = bcal::find_backend("calendar").model(other, lang());
    CHECK(saints["days"].size() == 1 && saints["days"][0]["date"] == "2026-12-06" && saints["days"][0]["data"]["link"] == "https://x");
    CHECK(!saints["days"][0]["data"].contains("fasting") && saints["months"][11]["days"].size() == 1 && saints["months"][0]["days"].empty());
    CHECK(text_of("calendar", "fasting.md.inja", other).find("## ") == std::string::npos);   // no rule: no month, no row
    bcal::YearCalendar mixed(2026, 0);                                 // a rule day and a day without one in a month
    mixed.add_entry(make_entry("R", "", {{D("01.01"), "", std::nullopt, bcal::all_weekdays(), {{"fasting", "x"}}}}));
    mixed.add_entry(make_entry("S", "saint", {{D("02.01"), ""}}));
    for (const char* t : {"fasting.html.inja", "fasting.md.inja", "fasting.ics.inja"}) {
      const auto out = text_of("calendar", t, mixed);
      CHECK((out.find("2026-01-01") != std::string::npos || out.find("20260101") != std::string::npos) && out.find("2026-01-02") == std::string::npos && out.find("20260102") == std::string::npos);
    }
    CHECK(feb["weeks"][4][0] == feb["days"][0]);   // a cell is the day of `days`
    CHECK(feb["name"] == "February" && feb["weeks"].size() == 5 && feb["weeks"][0][5].is_null() && feb["weeks"][0][6]["day"] == 1);
    CHECK(feb["weeks"][0][6]["entries"].empty() && feb["weeks"][4][0]["date"] == "2026-02-23" && feb["weeks"][4][0]["weekday"] == 1);
    CHECK(feb["weeks"][4][0]["entries"].size() == 1 && feb["weeks"][4][0]["entries"][0]["data"]["fasting"] == "no_meat");
    CHECK(feb["weeks"][4][0]["data"]["fasting"] == "no_meat" && feb["weeks"][4][0]["data"].size() == 1 && feb["weeks"][0][6]["data"].is_object() && feb["weeks"][0][6]["data"].empty());
    CHECK(cal["months"][0]["weeks"][1][2]["date"] == "2026-01-07" && cal["months"][0]["weeks"][1][2]["data"]["fasting"] == "no_oil");   // the last of two rules
    CHECK(feb["weeks"][4][5]["day"] == 28 && feb["weeks"][4][6].is_null());
    auto grid = [&](int year, unsigned month) {                         // the weeks of a month without entries
      bcal::YearCalendar y(year, 0);
      return bcal::find_backend("calendar").model(y, lang())["months"][month - 1]["weeks"];
    };
    const auto monday = grid(2027, 2);                                 // 28 days from a Monday: 4 full weeks
    CHECK(monday.size() == 4 && monday[0][0]["date"] == "2027-02-01" && monday[3][6]["day"] == 28);
    const auto leap = grid(2028, 2);                                   // 29 days from a Tuesday
    CHECK(leap.size() == 5 && leap[0][0].is_null() && leap[0][1]["day"] == 1 && leap[4][1]["day"] == 29 && leap[4][2].is_null());
    const auto december = grid(2025, 12);                              // from a Monday to a Wednesday
    CHECK(december.size() == 5 && december[0][0]["day"] == 1 && december[4][2]["day"] == 31 && december[4][3].is_null());
    const auto html = text_of("calendar", "fasting.html.inja", c);
    CHECK(html.find("<!DOCTYPE html>\n<html>\n") == 0 && html.find("<h1>2026</h1>\n<p>Pascha: 2026-04-12</p>\n<h2>January</h2>\n") != std::string::npos);
    CHECK(html.find("<tr><td>2026-01-07</td><td>Wednesday</td><td>no_oil</td><td>Later</td></tr>\n") != std::string::npos);
    CHECK(html.find("<h2>May") == std::string::npos && html.find("<b>") == std::string::npos);
    CHECK(html.compare(html.size() - 8, 8, "</html>\n") == 0);

    bcal::YearCalendar e(2026, 13);
    e.add_entry(make_entry("Nicholas", "saint", {{D("25.12"), "Feast, day"}, {D("26.12"), ""}}, "Bishop of *Myra*.\nMore."));
    e.add_entry(make_entry("Rules", "fasting", {{D("25.12"), "", std::nullopt, bcal::all_weekdays(), {{"fasting", "no_fish"}}}}));
    const auto ej = bcal::find_backend("events").model(e, lang());
    CHECK(ej["days"].size() == 2 && ej["months"].size() == 1 && ej["months"][0]["days"].size() == 2);
    const auto& first = ej["days"][0]["entries"];
    CHECK(first.size() == 2 && first[0]["name"] == "Nicholas" && first[0]["type"] == "saint" && first[0]["title"] == "Feast, day");
    CHECK(first[1]["name"] == "Rules" && first[1]["type"] == "fasting" && first[0]["fields"].is_object());   // nothing is left out
    CHECK(ej["days"][1]["entries"][0]["title"] == "");
    CHECK(!first[0].contains("description") && first[0]["data"].is_object() && first[0]["_file"]["extension"] == ".md");
    const auto md = text_of("events", "events.md.inja", e);
    CHECK(md.find("# 2026\n\nPascha: 2026-04-12\n\n## January\n\n### 2026-01-07, Wednesday\n\n#### Nicholas: Feast, day\n\n"
                  "Bishop of *Myra*.\nMore.\n") == 0);                // the description is Markdown: not escaped
    CHECK(md.find("### 2026-01-08, Thursday\n\n#### Nicholas\n") != std::string::npos);
    // the iCalendar template makes LF lines, the line mode of an output makes them CRLF
    const auto ics = bcal::apply_line_mode(text_of("events", "events.ics.inja", e), "crlf");
    CHECK(ics.find("BEGIN:VCALENDAR\r\nVERSION:2.0\r\n") == 0 && ics.rfind("END:VCALENDAR\r\n") == ics.size() - 15);
    CHECK(ics.find("BEGIN:VEVENT\r\nUID:20260107-1@byzantine-cal\r\nDTSTAMP:20260107T000000Z\r\nDTSTART;VALUE=DATE:20260107\r\n"
                   "SUMMARY:Nicholas: Feast\\, day\r\nDESCRIPTION:Bishop of *Myra*.\\nMore.\r\nEND:VEVENT\r\n") != std::string::npos);
    CHECK(ics.find("SUMMARY:Nicholas\r\nDESCRIPTION") != std::string::npos && ics.find("SUMMARY:Rules\r\n") != std::string::npos);
    // the other templates
    const auto fmd = text_of("calendar", "fasting.md.inja", c);
    CHECK(fmd.find("| Date | Weekday | Fasting | Reason |\n") != std::string::npos && fmd.find("## January\n\n| Date") != std::string::npos);
    CHECK(fmd.find("| 2026-01-07 | Wednesday | no\\_oil | Later |\n") != std::string::npos);   // escaped
    const auto fics = bcal::apply_line_mode(text_of("calendar", "fasting.ics.inja", c), "crlf");
    CHECK(fics.find("DTSTART;VALUE=DATE:20260107\r\nSUMMARY:no_oil\r\nDESCRIPTION:Later\r\nEND:VEVENT\r\n") != std::string::npos);
    CHECK(fics.find("UID:20260107-fasting@byzantine-cal\r\n") != std::string::npos && fics.find("SUMMARY:[\"a\"\\,\"b\"]\r\n") != std::string::npos);
    bcal::YearCalendar h(2026, 13);
    h.add_entry(make_entry("A<b>&", "event", {{D("25.12"), "x \"y\""}}, "Line 1\nLine <2>"));
    const auto ehtml = text_of("events", "events.html.inja", h);
    CHECK(ehtml.find("<!DOCTYPE html>\n<html>\n") == 0 && ehtml.find("<h3>2026-01-07, Wednesday</h3>\n<h4>A&lt;b&gt;&amp;: x &quot;y&quot;</h4>\n"
                                                                    "<p>Line 1<br>Line &lt;2&gt;</p>\n") != std::string::npos);
    CHECK(ehtml.compare(ehtml.size() - 8, 8, "</html>\n") == 0);
    {   // `body` of the template is set again for every .md entry, and not read for the others
      bcal::YearCalendar seq(2026);
      Sandbox sb;
      auto yaml = make_entry("Y", "", {{D("01.01"), ""}});
      yaml.file = sb.write("y.yaml", "name: Y\ndays: [\"01.01\"]\n");
      seq.add_entry(make_entry("First", "", {{D("01.01"), ""}}, "text one"));
      seq.add_entry(make_entry("Empty", "", {{D("01.01"), ""}}));
      seq.add_entry(yaml);
      const auto out = text_of("events", "events.md.inja", seq);
      CHECK(out.find("text one") != std::string::npos && out.find("text one", out.find("text one") + 1) == std::string::npos);
    }
    h.add_entry(make_entry("No description", "event", {{D("26.12"), ""}}));
    const auto nodesc = text_of("events", "events.html.inja", h);
    CHECK(nodesc.find("<h4>No description</h4>\n</body>") != std::string::npos && nodesc.find("<p></p>") == std::string::npos);   // no empty paragraph
    bcal::YearCalendar pipe(2026);
    pipe.add_entry(make_entry("P|Q", "", {{D("01.01"), "a|b", std::nullopt, bcal::all_weekdays(), {{"fasting", "x|y"}}}}));
    CHECK(text_of("calendar", "fasting.md.inja", pipe).find("| 2026-01-01 | Thursday | x\\|y | a\\|b |\n") != std::string::npos);
    const std::string long_rule(100, 'r');
    bcal::YearCalendar longer(2026);
    longer.add_entry(make_entry("L", "", {{D("01.01"), "", std::nullopt, bcal::all_weekdays(), {{"fasting", long_rule}}}}));
    CHECK(text_of("calendar", "fasting.ics.inja", longer).find("SUMMARY:" + std::string(67, 'r') + "\n " + std::string(33, 'r') + "\n") != std::string::npos);   // folded at 75
    // a backend serves any template, and the names are checked
    CHECK(throws<bcal::TemplateError>([&] { bcal::generate(bcal::find_backend("events"), "{{ months.0.weeks }}", c, lang()); }));   // data the backend does not have
    {
      CHECK(bcal::typed_scalar("7") == 7 && bcal::typed_scalar("1.5") == 1.5 && bcal::typed_scalar("true") == true && bcal::typed_scalar("007") == "007" && bcal::typed_scalar("x y") == "x y");
      const auto j = bcal::yaml_to_json(YAML::Load("{a: no, b: \"1\", c: 1.10, d: 7, e: true, f: ~, g: 0123}"), true);
      CHECK(j["a"] == "no" && j["b"] == "1" && j["c"] == 1.1 && j["d"] == 7 && j["e"] == true && j["f"].is_null());
      CHECK(j["g"] == "0123" && bcal::yaml_to_json(YAML::Load("{d: 7}"))["d"] == "7");
    }
    CHECK(throws<bcal::ConfigError>([&] { bcal::find_backend("nope"); }));
    // output paths are inside the output directory
    const auto path_of = [](const char* file) { return bcal::output_path(std::string(file), "events.md.inja", 2026, "de_DE"); };
    CHECK(bcal::output_path(std::nullopt, "plain.md", 1, "x") == "plain.md" && bcal::output_path(std::nullopt, ".inja", 1, "x") == ".inja");
    CHECK(path_of("a/./b-$year.$lang") == "a/b-2026.de_DE" && bcal::output_path(std::nullopt, "events.md.inja", 1, "x") == "events.md");
    for (const char* bad : {"/abs.md", "../x.md", "a/../b.md", "a/..", "", "dir/", "."})
      CHECK(throws<bcal::ConfigError>([&] { path_of(bad); }));
    // names of output files
    CHECK(bcal::expand_name("a-$year.$lang.ics", 2026, "de_DE") == "a-2026.de_DE.ics" && bcal::expand_name("$$year", 1, "x") == "$year");
    CHECK(bcal::expand_name("plain", 1, "x") == "plain" && bcal::expand_name("", 1, "x").empty());
    for (const char* bad : {"$x", "a$", "$yea"}) CHECK(throws<bcal::ConfigError>([&] { bcal::expand_name(bad, 1, "x"); }));
    CHECK(bcal::expand_name("$years", 2026, "x") == "2026s");
  }

  // --- configuration
  {
    namespace fs = std::filesystem;
    Sandbox sandbox;
    const fs::path& dir = sandbox.dir;
    fs::create_directories(dir / "a" / "tpl" / "dirname");
    fs::create_directories(dir / "b");
    auto write = [&](const char* name, const std::string& text) {
      fs::create_directories((dir / name).parent_path());
      std::ofstream(dir / name) << text;
      return dir / name;
    };
    write("a/tpl/one.inja", "1");
    write("b/one.inja", "other");
    write("b/two.inja", "2");

    // template_dir: absolute names stay, relative ones are relative to the config file
    const auto file = write("a/bcal.yaml", "template_dir:\n  - tpl\n  - ../b\n  - /abs/dir\n");
    const bcal::ByzantineCalConfig c(file);
    CHECK(c.file() == file);
    CHECK((c.template_dirs() == std::vector<fs::path>{dir / "a" / "tpl", dir / "b", "/abs/dir"}));
    CHECK(c.find_template("one.inja") == dir / "a" / "tpl" / "one.inja");   // the file, not the directory
    CHECK(c.find_template("two.inja") == dir / "b" / "two.inja");
    CHECK(throws<bcal::ConfigFileError>([&] { c.find_template("none.inja"); }));
    CHECK(throws<bcal::ConfigFileError>([&] { c.find_template("dirname"); }));   // a directory is no template
    // the path can be read as it is
    write("a/tpl/year.inja", "year {{ year }}");
    CHECK(bcal::render_template({{"year", 2026}}, bcal::read_template(c.find_template("year.inja"))) == "year 2026");
    try {
      c.find_template("none.inja");
    } catch (const bcal::ConfigFileError& e) {
      const std::string what = e.what();
      CHECK(what.find("cannot find the template none.inja in the template_dir of ") == 0);
      CHECK(what.find((dir / "b").string()) != std::string::npos);        // the directories it looked in
    }
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::ByzantineCalConfig(write("empty.yaml", "")).find_template("x"); }));
    CHECK(bcal::ByzantineCalConfig(write("empty.yaml", "")).template_dirs().empty());
    CHECK(bcal::ByzantineCalConfig(write("none.yaml", "template_dir: []\n")).template_dirs().empty());

    // 0 = fine, 1 = invalid content, 2 = file cannot be read
    auto kind = [&](const char* text) {
      try { bcal::ByzantineCalConfig(write("x.yaml", text)); }
      catch (const bcal::ConfigFileError&) { return 2; }
      catch (const bcal::ConfigError&) { return 1; }
      return 0;
    };
    CHECK(kind("template_dir: [a]\n") == 0);
    for (const char* bad : {"- a\n", "template_dir: tpl\n", "template_dir:\n", "template_dir: [[a]]\n",
                            "template_dir: ['']\n", "template_dirs: [a]\n", "template_dir: [a]\nx: 1\n",
                            "template_dir: [a\n", "template_dir: [a]\ntemplate_dir: [b]\n",
                            "template_dir: [a]\n---\ntemplate_dir: [b]\n", "lang_dir: lang\n", "lang_dir: [[a]]\n",
                            "lang_dir: [a]\nlang_dir: [b]\n", "language: [de]\n", "language:\n", "language: de_DE\nlanguage: en\n"})
      CHECK(kind(bad) == 1);
    for (const char* bad : {"entries: e\n", "entries: [[a]]\n", "entries: ['']\n", "outputs: x\n", "outputs: [x]\n",
                            "outputs: [{backend: a}]\n", "outputs: [{template: a}]\n", "outputs: [{backend: a, template: b, x: c}]\n",
                            "outputs: [{backend: a, template: ''}]\n", "outputs: [{backend: a, template: [b]}]\n",
                            "outputs: [{backend: a, template: b, line_mode: dos}]\n",
                            "outputs: [{backend: a, template: b, fold: 75}]\n", "outputs: [{backend: a, format: b}]\n",
                            "entries: [a]\nentries: [b]\n"})
      CHECK(kind(bad) == 1);
    {
      const bcal::ByzantineCalConfig p(write("p/proj.yaml",
          "entries: [entries, /abs/saints.yaml, ../shared]\noutputs:\n  - {backend: calendar, template: fasting.html.inja}\n"
          "  - {backend: events, template: events.ics.inja, file: 'events-$year.ics', line_mode: crlf}\n"));
      CHECK(p.entry_paths() == std::vector<std::filesystem::path>({dir / "p/entries", "/abs/saints.yaml", dir / "shared"}));
      CHECK(p.outputs().size() == 2 && p.outputs()[0].backend == "calendar" && p.outputs()[0].template_file == "fasting.html.inja" && !p.outputs()[0].file);
      CHECK(p.outputs()[0].line_mode == "preserve" && p.outputs()[1].line_mode == "crlf");
      CHECK(p.outputs()[1].backend == "events" && p.outputs()[1].file == "events-$year.ics");
      CHECK(bcal::ByzantineCalConfig(write("none2.yaml", "language: x\n")).entry_paths().empty());
    }
    auto message = [&](const std::function<void()>& f) {
      try { f(); } catch (const bcal::ConfigError& e) { return std::string(e.what()); }
      return std::string();
    };
    CHECK(message([&] { bcal::ByzantineCalConfig(write("p2.yaml", "language: x\nentries: e\n")); }).find("p2.yaml:2: entries must be") != std::string::npos);
    CHECK(bcal::ByzantineCalConfig(write("e1.yaml", "entries: []\noutputs: []\n")).outputs().empty());
    for (const char* bad : {"outputs: [{backend: ~, template: a}]\n", "outputs: [{backend: a, template: b, file: ''}]\n"})
      CHECK(kind(bad) == 1);
    for (const char* bad : {"outputs: [{backend: a, template: b, filter: x}]\n", "outputs: [{backend: a, template: b, filter: [x]}]\n",
                            "outputs: [{backend: a, template: b, filter: {type: []}}]\n", "outputs: [{backend: a, template: b, filter: {type: {x: y}}}]\n",
                            "outputs: [{backend: a, template: b, filter: {type: [[x]]}}]\n", "outputs: [{backend: a, template: b, filter: {'': x}}]\n"})
      CHECK(kind(bad) == 1);
    {
      const bcal::ByzantineCalConfig f(write("f.yaml", "outputs:\n  - {backend: a, template: b}\n"
          "  - {backend: a, template: b, filter: {type: saint, kind: [x, y], empty: ''}}\n"));
      CHECK(f.outputs()[0].filter.empty() && f.outputs()[1].filter.size() == 3);
      CHECK(f.outputs()[1].filter.at("type") == std::vector<std::string>({"saint"}) && f.outputs()[1].filter.at("kind") == std::vector<std::string>({"x", "y"}));
      CHECK(f.outputs()[1].filter.at("empty") == std::vector<std::string>({""}));
    }
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::ByzantineCalConfig(dir / "nope.yaml"); }));
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::ByzantineCalConfig{dir}; }));   // a directory
    try {
      bcal::ByzantineCalConfig(write("x.yaml", "template_dir: [a]\ntemplate_dirs: [b]\n"));
    } catch (const bcal::ConfigError& e) {
      const std::string what = e.what();
      CHECK(what.find("x.yaml:2: unknown option \"template_dirs\"") != std::string::npos);
    }

    // lang_dir and language: <language>.yaml in the first lang_dir that has it, any name
    fs::create_directories(dir / "a" / "lang");
    fs::create_directories(dir / "b" / "lang");
    write("a/lang/de_DE.yaml", "");
    write("b/lang/de_DE.yaml", "");
    write("b/lang/foo.bar.yaml", "");
    const bcal::ByzantineCalConfig lc(write("a/l.yaml", "lang_dir: [lang, ../b/lang]\nlanguage: de_AT\n"));
    CHECK(lc.language() == "de_AT" && !c.language());
    CHECK(lc.find_language_file("de_DE") == dir / "a/lang/de_DE.yaml");
    CHECK(lc.find_language_file("foo.bar") == dir / "b/lang/foo.bar.yaml");   // no check of the name
    CHECK(throws<bcal::ConfigFileError>([&] { lc.find_language_file("de"); }));   // only <name>.yaml
    CHECK(throws<bcal::ConfigFileError>([&] { c.find_language_file("de_DE"); }));        // no lang_dir
    CHECK(bcal::ByzantineCalConfig(write("o.yaml", "language: any thing!\n")).language() == "any thing!");

  }

  // --- entries of files and directories
  {
    Sandbox sb;
    sb.write("e/b.md", "---\nname: B\nlang: de_DE\ndays: [\"02.01\"]\n---\n");
    sb.write("e/a.yaml", "name: A\ndays: [\"01.01\"]\n---\nname: A2\nlang: en_US\ndays: [\"01.01\"]\n");
    sb.write("f.yaml", "name: F\ndays: [\"03.01\"]\n");
    sb.write("g.md", "---\nname: G\ndays: [\"04.01\"]\n---\n");
    auto names = [&](std::vector<std::filesystem::path> paths, const bcal::Languages& l = {}) {
      std::string out;
      for (const auto& e : bcal::load_entry_paths(paths, l)) out += e.name + ";";
      return out;
    };
    CHECK(names({sb.dir / "f.yaml", sb.dir / "e", sb.dir / "g.md"}) == "F;A;A2;B;G;");   // in the order of the list
    CHECK(names({sb.dir / "g.md", sb.dir / "f.yaml"}) == "G;F;" && names({}).empty());
    CHECK(names({sb.dir / "e", sb.dir / "f.yaml"}, {"de_DE"}) == "A;B;F;" && names({sb.dir / "e"}, {"fr_FR"}) == "A;");
    CHECK(throws<bcal::ConfigFileError>([&] { names({sb.dir / "nope.yaml"}); }));
    sb.write("h.yml", "name: H\ndays: [\"05.01\"]\n");
    CHECK(throws<std::invalid_argument>([&] { names({sb.dir / "h.yml"}); }));   // not .md or .yaml
  }

  // --- the fields of an entry and filters
  {
    Sandbox sb;
    const auto a = load_one(sb.write("a.md", "---\nname: A\ntype: saint\nrank: great\ntags: [x, y]\nmore: {k: v}\ndays: [\"01.01\"]\n---\n"));
    CHECK(a.fields == nlohmann::json::parse(R"({"name":"A","type":"saint","rank":"great","tags":["x","y"],"more":{"k":"v"}})"));
    auto m = [&](const bcal::EntryFilter& f) { return bcal::matches(a, f); };
    CHECK(m({}) && m({{"type", {"saint"}}}) && m({{"type", {"event", "saint"}}}) && m({{"rank", {"great"}}, {"type", {"saint"}}}));
    CHECK(!m({{"type", {"event"}}}) && !m({{"nope", {"x"}}}) && !m({{"rank", {"great"}}, {"type", {"event"}}}));
    CHECK(m({{"tags", {"y"}}}) && !m({{"tags", {"z"}}}) && !m({{"more", {"v"}}}) && !m({{"name", {"a"}}}));   // a list: one item; a map: never; case matters
    const auto no_type = load_one(sb.write("n.md", "---\nname: N\ndays: [\"01.01\"]\n---\n"));
    CHECK(bcal::matches(no_type, {}) && !bcal::matches(no_type, {{"type", {"saint"}}}));
    const bool bad = [&] {
      try { load_one(sb.write("b.md", "---\nname: B\nx: {? {a: 1} : 2}\ndays: [\"01.01\"]\n---\n")); } catch (const std::invalid_argument& e) {
        return std::string(e.what()).find("b.md:3: the field \"x\" has a name that is not text") != std::string::npos;
      }
      return false;
    }();
    CHECK(bad);
  }

  // --- languages
  {
    Sandbox sb;
    const auto en = lang("en_US"), de = lang("de_DE"), at = lang("de_AT");
    CHECK(en.month(1) == "January" && en.month(12) == "December" && en.weekday(7) == "Sunday" && en.ui()["pascha"] == "Pascha");
    CHECK(de.month(3) == "März" && de.weekday(3) == "Mittwoch" && de.ui()["date"] == "Datum" && de.month(1) == "Januar");
    CHECK(at.month(1) == "Jänner" && at.month(2) == "Februar" && at.weekday(1) == "Montag" && at.ui()["weekday"] == "Wochentag");
    CHECK(throws<std::out_of_range>([&] { en.month(0); }) && throws<std::out_of_range>([&] { en.weekday(8); }));

    // fallbacks: de_CH -> de_DE -> en_US; the fallback is read first, so the keys of a file
    // replace those of its fallback (ui entry by entry)
    const std::string all = "months: [a, b, c, d, e, f, g, h, i, j, k, l]\nweekdays: [a, b, c, d, e, f, g]\n";
    sb.write("fb/cfg.yaml", "lang_dir: [.]\n");
    sb.write("fb/en_US.yaml", all + "ui: {date: EN, weekday: EN, data: EN, pascha: EN}\n");
    sb.write("fb/de_DE.yaml", "fallback: en_US\nmonths: [J, f, m, a, m, j, j, a, s, o, n, d]\nui: {date: DE, weekday: DE}\n");
    sb.write("fb/de_CH.yaml", "fallback: de_DE\nui: {date: CH}\n");
    const bcal::ByzantineCalConfig fb(sb.dir / "fb/cfg.yaml");
    const bcal::LanguageFileFinder find = [&](const std::string& l) { return fb.find_language_file(l); };
    auto log_of = [](auto f) {   // what is logged while f runs
      std::ostringstream log;
      const auto old = spdlog::default_logger();
      spdlog::set_default_logger(std::make_shared<spdlog::logger>("t", std::make_shared<spdlog::sinks::ostream_sink_mt>(log)));
      f();
      spdlog::set_default_logger(old);
      return log.str();
    };
    CHECK(log_of([&] {
      const bcal::Language ch(find("de_CH"), find);
      CHECK(ch.ui()["date"] == "CH" && ch.ui()["weekday"] == "DE" && ch.ui()["data"] == "EN");
      CHECK(ch.month(1) == "J" && ch.weekday(1) == "a");   // months from de_DE, weekdays from en_US
    }).empty());

    // every file is read only once: a circular fallback is ignored with a warning
    sb.write("fb/aa.yaml", "fallback: bb\nui: {date: A}\n");
    sb.write("fb/bb.yaml", "fallback: aa\n" + all + "ui: {date: B, weekday: B}\n");
    sb.write("fb/ss.yaml", "fallback: ss\n" + all);   // its own fallback
    const auto warnings = [](const std::string& log) {
      std::size_t n = 0;
      for (auto at = log.find("already read"); at != std::string::npos; at = log.find("already read", at + 1)) ++n;
      return n;
    };
    CHECK(warnings(log_of([&] {
      const bcal::Language a(find("aa"), find);
      CHECK(a.ui()["date"] == "A" && a.ui()["weekday"] == "B" && a.month(2) == "b");
    })) == 1);
    CHECK(warnings(log_of([&] { bcal::Language(find("ss"), find); })) == 1);

    // errors of fallbacks
    auto fails = [&](const std::string& text, int expected) {   // 1 = invalid, 2 = a file is missing
      try { bcal::Language(sb.write("fb/x.yaml", text), find); }
      catch (const bcal::ConfigFileError&) { return expected == 2; }
      catch (const bcal::ConfigError&) { return expected == 1; }
      return false;
    };
    CHECK(fails("fallback: zz_ZZ\n", 2));                  // no file
    CHECK(fails("fallback: [de]\n", 1) && fails("fallback:\n", 1));
    CHECK(fails("fallback: yy\n", 2));
    sb.write("fb/yy.yaml", "ui: {date: Y}\n");
    CHECK(fails("fallback: yy\n", 1));                      // no months in the end
    sb.write("fb/yy.yaml", "months: [a]\n");
    CHECK(fails("fallback: yy\n" + all, 1));                // the fallback file is invalid

    const std::string twelve = "[a, b, c, d, e, f, g, h, i, j, k, l]", seven = "[a, b, c, d, e, f, g]";
    auto kind = [&](const std::string& text) {   // 0 = fine, 1 = invalid, 2 = cannot be read
      try { bcal::Language(sb.write("x.yaml", text), no_fallback); }
      catch (const bcal::ConfigFileError&) { return 2; }
      catch (const bcal::ConfigError&) { return 1; }
      return 0;
    };
    CHECK(kind("months: " + twelve + "\nweekdays: " + seven + "\n") == 0);
    CHECK(kind("months: " + twelve + "\nweekdays: " + seven + "\nui: {a: b}\n") == 0);
    for (const std::string& bad : std::vector<std::string>{
             "months: [a, b]\nweekdays: " + seven + "\n",                              // 2 months
             "months: [a, b, c, d, e, f, g, h, i, j, k, [l]]\nweekdays: " + seven + "\n",
             "months: [a, b, c, d, e, f, g, h, i, j, k, '']\nweekdays: " + seven + "\n",
             "months: [a, b, c, d, e, f, g, h, i, j, k, ' ']\nweekdays: " + seven + "\n",   // blank name
             "months: " + twelve + "\nweekdays: " + seven + "\nui: [a]\n",
             "months: " + twelve + "\nweekdays: " + seven + "\ncolours: []\n",
             "- a\n", "months: [a\n", "",                                                // not a map, syntax, nothing
             "months: " + twelve + "\n",                                                  // no weekdays
             "weekdays: " + seven + "\n",                                                 // no months
             "months: " + twelve + "\nweekdays: " + seven + "\n---\nui: {}\n"})        // two documents
      CHECK(kind(bad) == 1);
    try {
      bcal::Language(sb.write("y.yaml", "months: [a, b]\n"), no_fallback);
    } catch (const bcal::ConfigError& e) {
      CHECK(std::string(e.what()).find("y.yaml:1: months must be a list of 12 names") != std::string::npos);
    }
    // the Markdown template escapes the texts of a language
    bcal::YearCalendar yc(2026, 13);
    yc.add_entry(make_entry("x", "event", {{D("25.12"), ""}}));
    const bcal::Language odd(sb.write("xx.yaml",
        "months: ['Jan|x', b, c, d, e, f, g, h, i, j, k, l]\nweekdays: [a, b, 'W|3', d, e, f, g]\nui: {pascha: '# P'}\n"), no_fallback);
    const auto& events = bcal::find_backend("events");
    const auto md = bcal::generate(events, bcal::read_template(std::string(BCAL_TPL_DIR) + "/events.md.inja"), yc, odd);
    CHECK(md.find("## Jan\\|x") != std::string::npos && md.find("\\# P: 2026-04-12") != std::string::npos);
    CHECK(md.find("### 2026-01-07, W\\|3") != std::string::npos);
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::Language(sb.dir / "nope.yaml", no_fallback); }));
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::Language(sb.dir, no_fallback); }));   // a directory
  }

  {
    Sandbox sb;
    const auto file = sb.write("n.md",
        "---\nname: Nicholas\ndays:\n  - \"06.12\": feast day\n    \"p+7\": translation\n  - \"09.05\"\n---\n\n"
        "Bishop of *Myra*.\n\nMore.\n\n");
    const auto s = load_one(file);
    CHECK(s.name == "Nicholas" && s.file == file);
    CHECK(s.days.size() == 3 && s.days[0].title == "feast day" && s.days[0].day.month == 12);
    CHECK(s.days[1].title == "translation" && s.days[1].day.kind == bcal::Day::Kind::Pascha);
    CHECK(s.days[2].title.empty() && s.days[2].day.day == 9);
    auto bad = [&](const char* name, const std::string& text, const char* msg) {
      try { load_one(sb.write(name, text)); } catch (const std::invalid_argument& e) {
        return std::string(e.what()).find(msg) != std::string::npos;
      }
      return false;
    };
    CHECK(bad("b1.md", "no header\n", "b1.md:1: the file must start"));
    CHECK(bad("b2.md", "---\nname: A\n", "b2.md:1: the header is not closed"));
    CHECK(bad("b3.md", "---\nname: [\n---\n", "YAML syntax error"));
    CHECK(bad("b4.md", "---\ndays: [\"01.01\"]\n---\n", "name must be non-empty"));
    CHECK(bad("b5.md", "---\nname: A\n---\n", "days is missing"));
    CHECK(bad("b6.md", "---\nname: A\ndays: []\n---\n", "b6.md:3: days must be a list"));
    CHECK(bad("b7.md", "---\nname: A\ndays:\n  - \"31.04\"\n---\n", "b7.md:4: invalid date"));
    CHECK(bad("b8.md", "---\nname: A\ndays:\n  - \"01.01\": \"\"\n---\n", "b8.md:4: the title"));
    CHECK(bad("b9.md", "---\nname: A\ndays:\n  - [1]\n---\n", "b9.md:4: a day must be"));
    CHECK(load_one(sb.write("t.md", "---\nname: A\ntype: event\ndays: [\"01.01\"]\n---\n")).type == "event");
    CHECK(bad("b16.md", "---\nname: A\ntype: \"\"\ndays: [\"01.01\"]\n---\n", "b16.md:3: type must be"));
    {
      const auto r = load_one(sb.write("r.md", "---\nname: R\ndays:\n  - \"20.05..25.05\": span\n    \"p..p+7\": week\n  - \"30.12..02.01\"\n  - \"09.05\"\n---\n"));
      CHECK(r.days.size() == 4 && r.days[0].end && r.days[0].end->day == 25 && r.days[0].title == "span");
      CHECK(r.days[1].day.kind == bcal::Day::Kind::Pascha && r.days[1].end->offset_days == 7 && r.days[2].end->month == 1 && !r.days[3].end);
    }
    CHECK(bad("r6.yaml", "name: A\ndays: [\"01.01\"]\n---\nname: B\ndays:\n  - \"01.01..99.01\"\n", "r6.yaml:6: invalid date"));
    CHECK(bad("r7.md", "---\nname: A\ndays: [\" 01.01 .. 02.01\"]\n---\n", "r7.md:3: invalid date"));
    {
      const auto a = load_one(sb.write("a.md",
          "---\nname: Lent\ntype: fasting\ndays:\n"
          "  - \"25.12\": {title: Nativity, fasting: no_fish, note: [a, b], extra: {k: v}}\n"
          "  - \"p-48..p-1\": {apply_to: mon..fri, fasting: no_meat}\n"
          "  - \"p-48..p-1\":\n      apply_to: sat,sun\n      fasting: no_dairy\n"
          "  - \"06.12\": Feast\n  - \"01.01\"\n---\n"));
      CHECK(a.days.size() == 5 && a.days[0].title == "Nativity" && a.days[0].apply_to == bcal::all_weekdays());
      CHECK(a.days[0].data == nlohmann::json::parse(R"({"fasting":"no_fish","note":["a","b"],"extra":{"k":"v"}})"));
      CHECK(a.days[1].apply_to == bcal::Weekdays({0, 1, 2, 3, 4}) && a.days[1].data["fasting"] == "no_meat" && a.days[1].title.empty());
      CHECK(a.days[2].apply_to == bcal::Weekdays({5, 6}) && a.days[2].data["fasting"] == "no_dairy");
      CHECK(a.days[3].title == "Feast" && a.days[3].data.empty() && a.days[4].data.empty());
      CHECK(load_one(sb.write("a2.md", "---\nname: A\ndays:\n  - \"01.01\": {apply_to: \"sat,sun\"}\n---\n")).days[0].apply_to == bcal::Weekdays({5, 6}));
    }
    CHECK(load_one(sb.write("n.md", "---\nname: A\ndays:\n  - \"01.01\": {n: 1, b: yes, l: [x, ~], m: {k: 2.50}}\n---\n")).days[0].data ==
          nlohmann::json::parse(R"({"n":"1","b":"yes","l":["x",null],"m":{"k":"2.50"}})"));
    const auto ne = load_one(sb.write("ne.md", "---\nname: N\ndays: [\"03.10!\", {\"05.10!..07.10\": T}]\n---\n"));
    CHECK(ne.days[0].day.no_offset && ne.days[1].day.no_offset && ne.days[1].end && !ne.days[1].end->no_offset);   // in an entry
    {   // a key with ! is fixed and is the same key as without it
      const auto fx = load_one(sb.write("fx.md", "---\nname: F\ndays: [{\"05.01\": {foo!: a, bar: b}}]\n---\n"));
      CHECK(fx.days[0].data == nlohmann::json({{"foo", "a"}, {"bar", "b"}}) && fx.days[0].fixed.size() == 1 && fx.days[0].fixed.at("foo") == 3);
      const auto fl = sb.write("fl.md", "---\nname: F\ndays: [{\"05.01\": {foo!: a, foo.de_DE!: b, bar.de_DE!: c}}]\n---\n");
      CHECK(bcal::load_entry_file(fl, {"de_DE"}).at(0).days[0].data == nlohmann::json({{"foo", "b"}, {"bar", "c"}}));
      CHECK(bcal::load_entry_file(fl).at(0).days[0].data["foo"] == "a");
      const auto fb = sb.write("fb.md", "---\nname: N\nname.de_DE: Nikolaus\nname.en_US: Nicholas\ntype: saint\ntype.en_US: english\n"
                                        "days: [{\"05.01\": {title: T, title.de_DE: Titel, note.en_US: x}}]\n---\n");
      const auto at = bcal::load_entry_file(fb, {"de_AT", "de_DE", "en_US"}).at(0);   // the nearest language that has the text
      CHECK(at.name == "Nikolaus" && at.type == "english" && at.days[0].title == "Titel" && at.days[0].data["note"] == "x");
      const auto bang = sb.write("bang.yaml", "name: A\ndays: [{\"05.01\": {k.de_DE!: far, k.de_AT: near}}]\n");
      CHECK(bcal::load_entry_file(bang, {"de_AT", "de_DE"}).at(0).days[0].data["k"] == "near" && bcal::load_entry_file(bang, {"de_AT", "de_DE"}).at(0).days[0].fixed.empty());
      CHECK(bcal::load_entry_file(bang, {"de_DE"}).at(0).days[0].fixed.count("k") == 1);   // fixed in the farther language only
      const auto chain = sb.write("chain.md", "---\nname: N\nlang: de_DE\ndays: [\"01.01\"]\n---\n");
      CHECK(bcal::load_entry_paths({chain}, {"de_AT", "de_DE"}).empty() && bcal::load_entry_paths({chain}, {"de_DE", "en_US"}).size() == 1);   // lang: is the run's own
      CHECK(bcal::load_entry_file(fb, {"de_AT"}).at(0).name == "N" && bcal::load_entry_file(fb, {"de_AT", "fr_FR"}).at(0).name == "N");
      CHECK(bcal::load_entry_file(fb, {"en_US", "de_DE"}).at(0).name == "Nicholas" && !bcal::load_entry_file(fb, {"de_AT", "de_DE"}).at(0).fields.contains("name.de_DE"));
      CHECK(throws<std::invalid_argument>([&] { load_one(sb.write("fy.md", "---\nname: F\ndays: [{\"05.01\": {foo!: a, foo: b}}]\n---\n")); }));
    }
    {   // <field>.<language> in the header and in the annotations of a day
      const auto file = sb.write("tr.md",
          "---\nname: Nicholas\nname.de_DE: Nikolaus\nname.en_US: Nicholas (en)\ntype: saint\nrank: great\nrank.de_DE: hoch\nonly.de_DE: nur\nv.bar: 1\n"
          "days:\n  - \"06.12\": {title: Feast day, title.de_DE: Gedenktag, fasting: no_oil, fasting.de_DE: no_wine, note.en_US: x, rule.de_DE: y}\n"
          "  - \"07.12\": Plain\n---\n");
      const auto de = bcal::load_entry_file(file, {"de_DE"}).at(0);
      CHECK(de.name == "Nikolaus" && de.fields["name"] == "Nikolaus" && de.fields["rank"] == "hoch" && de.fields["only"] == "nur" && de.type == "saint");
      CHECK(de.fields.size() == 6 && !de.fields.contains("name.de_DE") && de.fields["name.en_US"] == "Nicholas (en)" && de.fields["v.bar"] == "1");   // other keys stay
      CHECK(de.days[0].title == "Gedenktag" && de.days[0].data == nlohmann::json({{"fasting", "no_wine"}, {"note.en_US", "x"}, {"rule", "y"}}) && de.days[1].title == "Plain");
      CHECK(bcal::matches(de, {{"rank", {"hoch"}}}) && !bcal::matches(de, {{"rank", {"great"}}}));   // the filter compares the resolved value
      const auto en = bcal::load_entry_file(file, {"en_US"}).at(0);
      CHECK(en.name == "Nicholas (en)" && en.fields["rank"] == "great" && en.fields["rank.de_DE"] == "hoch" && !en.fields.contains("only") && en.days[0].title == "Feast day");
      CHECK(en.days[0].data == nlohmann::json({{"fasting", "no_oil"}, {"fasting.de_DE", "no_wine"}, {"note", "x"}, {"rule.de_DE", "y"}, {"title.de_DE", "Gedenktag"}}));
      const auto none = bcal::load_entry_file(file).at(0);   // no language: nothing is replaced
      CHECK(none.name == "Nicholas" && none.fields["rank"] == "great" && none.fields["name.de_DE"] == "Nikolaus" && none.days[0].title == "Feast day");
      CHECK(bcal::load_entry_file(file, {"fr_FR"}).at(0).name == "Nicholas");
      CHECK(bcal::load_entry_file(sb.write("tr2.yaml", "name: A\nname.de: B\ndays: [\"01.01\"]\n"), {"de"}).at(0).name == "B");   // any language name
      // only the exact key is a translation: the last dot, the whole language
      const auto keys = bcal::load_entry_file(sb.write("tr4.yaml", "name: A\nx: 1\nx.de_DE: 2\nx.DE_DE: 3\nx.de_DEX: 4\nx.de_D: 5\na.b.de_DE: 6\n.de_DE: 7\nlang.de_DE: fr_FR\ndays.de_DE: [\"02.02\"]\ndays: [\"01.01\"]\n"), {"de_DE"}).at(0);
      CHECK(keys.fields["x"] == "2" && keys.fields["x.DE_DE"] == "3" && keys.fields["x.de_DEX"] == "4" && keys.fields["x.de_D"] == "5" && keys.fields["a.b"] == "6" && keys.fields[".de_DE"] == "7");
      CHECK(keys.lang.empty() && keys.days.size() == 1 && keys.days[0].day.day == 1);   // days, lang and apply_to are the same in every language
      const auto ap = bcal::load_entry_file(sb.write("tr5.yaml", "name: A\ndays:\n  - \"01.01\": {apply_to: mon, apply_to.de_DE: sat}\n"), {"de_DE"}).at(0);
      CHECK(ap.days[0].apply_to == bcal::Weekdays({0}) && ap.days[0].data["apply_to.de_DE"] == "sat");   // no translation of apply_to
      const auto empty = sb.write("tr3.md", "---\nname: A\nname.de_DE: \"\"\ndays: [\"01.01\"]\n---\n");   // checked when it is the one used
      CHECK(throws<std::invalid_argument>([&] { bcal::load_entry_file(empty, {"de_DE"}); }) && bcal::load_entry_file(empty, {"en_US"}).at(0).name == "A");
      try { bcal::load_entry_file(empty, {"de_DE"}); } catch (const std::invalid_argument& e) { CHECK(std::string(e.what()).find("tr3.md:3: name must be non-empty text") != std::string::npos); }   // the line of the translation
    }
    CHECK(bad("a9.md", "---\nname: A\ndays:\n  - \"01.01\": {m: {? {x: 1} : 2}}\n---\n", "a9.md:4: the annotation \"m\" has a name that is not text"));
    CHECK(bad("a10.md", "---\nname: A\ndays:\n  - \"01.01\": {apply_to: [sat, sun]}\n---\n", "a10.md:4: apply_to must be text"));
    CHECK(bad("a12.md", "---\nname: A\ndays:\n  - \"01.01\": {apply_to: \"\"}\n---\n", "a12.md:4: apply_to:"));
    CHECK(bad("a11.yaml", "name: A\ndays: [\"01.01\"]\n---\nname: B\ndays:\n  - \"01.01\": {apply_to: funday}\n", "a11.yaml:6: apply_to:"));
    CHECK(bad("a3.md", "---\nname: A\ndays:\n  - \"01.01..05.01\": {apply_to: funday}\n---\n", "a3.md:4: apply_to:"));
    CHECK(bad("a4.md", "---\nname: A\ndays:\n  - \"01.01\": {apply_to: [[x]]}\n---\n", "a4.md:4: apply_to must be text"));
    CHECK(bad("a5.md", "---\nname: A\ndays:\n  - \"01.01..05.01\": {apply_to: sat,sun, fasting: no_dairy}\n---\n",
              "a5.md:4: the annotation \"sun\" has no value (a list of weekdays needs quotes"));
    CHECK(bad("a6.md", "---\nname: A\ndays:\n  - \"01.01\": {title: \"\"}\n---\n", "a6.md:4: the title"));
    CHECK(bad("a7.md", "---\nname: A\ndays:\n  - \"01.01\": {note:}\n---\n", "a7.md:4: the annotation \"note\" has no value"));
    CHECK(bad("a8.md", "---\nname: A\ndays:\n  - \"01.01\": [x]\n---\n", "a8.md:4: the title"));
    CHECK(bad("r1.md", "---\nname: A\ndays: [\"01.01..02.01..03.01\"]\n---\n", "r1.md:3: range \"01.01..02.01..03.01\" has more"));
    CHECK(bad("r2.md", "---\nname: A\ndays: [\"01.01..31.04\"]\n---\n", "r2.md:3: invalid date"));
    CHECK(bad("r3.md", "---\nname: A\ndays: [\"p+7..p\"]\n---\n", "r3.md:3: range \"p+7..p\" ends before it starts"));
    CHECK(bad("r4.md", "---\nname: A\ndays: [\"..02.01\"]\n---\n", "r4.md:3: invalid date"));
    CHECK(!bad("r5.md", "---\nname: A\ndays: [\"p+7<mon..p\"]\n---\n", "ends before"));   // a weekday shift is not checked
    CHECK(bad("b14.md", "---\nname: A\nlang:\ndays: [\"01.01\"]\n---\n", "b14.md:3: lang must be"));
    CHECK(load_one(sb.write("l.md", "---\nname: A\nlang: de_DE\ndays: [\"01.01\"]\n---\n")).lang == "de_DE");
    CHECK(load_one(sb.write("nl.md", "---\nname: A\ndays: [\"01.01\"]\n---\n")).lang.empty());
    CHECK(bad("b15.md", "---\nname: A\ndays: [\"01.01\"]\nlang: [de]\n---\n", "b15.md:4: lang must be"));
    CHECK(bad("b10.md", "---\n- a\n---\n", "must be a map"));
    CHECK(bad("b11.md", "---\nname: A\ndays:\n  - \"01.01\":\n---\n", "b11.md:4: the title"));
    CHECK(bad("b12.md", "---\nname:\ndays: [\"01.01\"]\n---\n", "b12.md:2: name must be"));
    CHECK(bad("b13.md", "---\r\nname: A\r\ndays: [\"31.04\"]\r\n---\r\n", "b13.md:3: invalid date"));
    CHECK(load_one(sb.write("bom.md", "\xEF\xBB\xBF---\nname: A\ndays: [05.10]\n---\nx\n---\ny\n")).name == "A");   // a byte order mark
    {
      const auto many = bcal::load_entry_file(sb.write("m.yaml",
          "name: A\ntype: event\ndays: [\"01.01\"]\n---\nname: B\nlang: de_DE\ndays:\n  - \"p+1\": x\n"));
      CHECK(many.size() == 2 && many[0].name == "A" && many[0].type == "event" && many[1].name == "B");
      CHECK(many[1].lang == "de_DE" && many[1].days[0].title == "x");
      CHECK(bcal::load_entry_file(sb.write("none.yaml", "")).empty());
      CHECK(bcal::load_entry_file(sb.write("trail.yaml", "name: A\ndays: [\"01.01\"]\n---\n")).size() == 1);
      CHECK(bcal::load_entry_file(sb.write("gap.yaml", "name: A\ndays: [\"01.01\"]\n---\n---\n# nothing\n---\nname: B\ndays: [\"02.01\"]\n")).size() == 2);
      const auto crlf = bcal::load_entry_file(sb.write("crlf.yaml", "\xEF\xBB\xBFname: A\r\ndays: [\"01.01\"]\r\n---\r\nname: B\r\ndays: [\"02.01\"]\r\n"));
      CHECK(crlf.size() == 2 && crlf[0].name == "A" && crlf[1].name == "B");
    }
    CHECK(bad("y1.yaml", "name: A\ndays: [\"01.01\"]\n---\nname: B\ndays: [\"31.04\"]\n", "y1.yaml:5: invalid date"));
    CHECK(bad("y2.yaml", "name: A\ndays: [\"01.01\"]\n---\n- x\n", "y2.yaml:4: an entry must be a map"));
    CHECK(bad("y3.yaml", "name: [\n", "y3.yaml:"));
    CHECK(bad("y4.yaml", "name: A\n", "y4.yaml:1: days is missing"));
    CHECK(throws<bcal::ConfigFileError>([&] { load_one(sb.dir / "nope.md"); }));
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::load_entry_file(sb.dir / "nope.yaml"); }));
    CHECK(throws<bcal::ConfigFileError>([&] { load_one(sb.dir); }));
  }

  {
    Sandbox sb;
    sb.write("entries/b.md", "---\nname: B\ndays: [\"02.01\"]\n---\n");
    sb.write("entries/a.md", "---\nname: A\ndays: [\"01.01\"]\n---\n");
    sb.write("entries/notes.txt", "ignored");
    sb.write("entries/events.yaml", "name: Y1\ndays: [\"06.01\"]\n---\nname: Y2\ndays: [\"07.01\"]\n");
    sb.write("entries/Z.md", "---\nname: Z\ndays: [\"03.01\"]\n---\n");
    sb.write("entries/dir.md/x", "");
    std::filesystem::create_symlink("loop.md", sb.dir / "entries/loop.md");
    const auto entries = bcal::load_entries(sb.dir / "entries");
    CHECK(entries.size() == 5 && entries[0].name == "Z" && entries[1].name == "A" && entries[2].name == "B" && entries[3].name == "Y1" && entries[4].name == "Y2");
    CHECK(bcal::load_entries(sb.dir).empty());   // no entry file
    CHECK(throws<bcal::ConfigFileError>([&] { bcal::load_entries(sb.dir / "nope"); }));
    sb.write("entries/de.md", "---\nname: D\nlang: de_DE\ndays: [\"04.01\"]\n---\n");
    sb.write("entries/en.md", "---\nname: E\nlang: en_US\ndays: [\"05.01\"]\n---\n");
    auto names = [&](const bcal::Languages& l) {
      std::string out;
      for (const auto& s : bcal::load_entries(sb.dir / "entries", l)) out += s.name + s.lang + ";";
      return out;
    };
    CHECK(names({}) == "Z;A;B;Dde_DE;Een_US;Y1;Y2;");
    CHECK(names({"de_DE"}) == "Z;A;B;Dde_DE;Y1;Y2;" && names({"en_US"}) == "Z;A;B;Een_US;Y1;Y2;" && names({"de_AT"}) == "Z;A;B;Y1;Y2;");
    sb.write("entries/mixed.yaml", "name: M1\nlang: de_DE\ndays: [\"08.01\"]\n---\nname: M2\nlang: en_US\ndays: [\"09.01\"]\n");
    sb.write("entries/other.yml", "name: ignored\ndays: [\"31.04\"]\n");
    CHECK(names({"de_DE"}).find("M1de_DE;") != std::string::npos && names({"de_DE"}).find("M2") == std::string::npos);
    std::filesystem::remove(sb.dir / "entries/mixed.yaml");
    sb.write("entries/bad.md", "---\nname: X\nlang: fr_FR\ndays: []\n---\n");
    CHECK(throws<std::invalid_argument>([&] { bcal::load_entries(sb.dir / "entries", {"de_DE"}); }));   // invalid although ignored
    std::filesystem::remove(sb.dir / "entries/bad.md");
    std::filesystem::remove(sb.dir / "entries/loop.md");
    sb.write("entries/c.md", "broken");
    CHECK(throws<std::invalid_argument>([&] { bcal::load_entries(sb.dir / "entries"); }));
  }

  {
    auto entry = [](const char* name, std::vector<bcal::EntryDay> days) {
      bcal::Entry s;
      s.name = name;
      s.days = std::move(days);
      return s;
    };
    bcal::YearCalendar c(2026, 13);
    const bcal::Entry& n = *c.add_entry(entry("Nicholas", {{D("25.12"), "feast"}, {D("p+7"), "relics"}, {D("30.02"), "never"}}));
    c.add_entry(entry("Ann", {{D("25.12"), ""}, {D("01.01"), ""}}));
    CHECK(n.name == "Nicholas" && n.days.size() == 3);
    CHECK(c.at(1, 7).entries.size() == 2 && c.at(1, 7).entries[0].entry == &n);      // 25.12 + 13 days, in the order added
    CHECK(c.at(1, 7).entries[1].entry->name == "Ann" && c.at(1, 14).entries[0].entry->name == "Ann");  // 01.01 + 13
    CHECK(c.at(4, 19).entries.size() == 1 && c.at(4, 19).entries[0].entry == &n);        // Pascha 12.04 + 7
    CHECK(c.at(1, 8).entries.empty());
    int total = 0;
    for (const auto& d : c) total += static_cast<int>(d.entries.size());
    CHECK(total == 4);                                                                               // 30.02 never exists
    // the entries survive a move, the days still point to them
    bcal::YearCalendar moved(std::move(c));
    CHECK(moved.at(1, 7).entries[0].entry->name == "Nicholas" && moved.at(1, 7).entries[0].entry->days.size() == 3);
    bcal::YearCalendar twice(2026);
    twice.add_entry(entry("Twice", {{D("01.03"), "a"}, {D("01.03"), "b"}}));
    CHECK(twice.at(3, 1).entries.size() == 2 && twice.at(3, 1).entries[1].day->title == "b");   // every item
    bcal::YearCalendar leap(2028);                       // 29.02 exists
    leap.add_entry(entry("Leap", {{D("29.02"), ""}, {D("p+3<fri"), ""}}));
    CHECK(leap.at(2, 29).entries.size() == 1 && leap.at(2, 29).entries[0].entry->name == "Leap");
    bcal::YearCalendar leap13(2028, 13);
    leap13.add_entry(entry("Leap", {{D("29.02"), ""}}));
    CHECK(leap13.at(3, 13).entries.size() == 1 && leap13.at(2, 29).entries.empty());
    bcal::YearCalendar plain(2027);
    plain.add_entry(entry("Leap", {{D("29.02"), ""}}));
    plain.add_entry(entry("None", {}));
    int none = 0;
    for (const auto& d : plain) none += static_cast<int>(d.entries.size());
    CHECK(none == 0);
    // move assignment keeps the pointers valid
    bcal::YearCalendar target(2026), source(2027);
    source.add_entry(entry("Moved", {{D("01.01"), ""}}));
    target = std::move(source);
    CHECK(target.year() == 2027 && target.at(1, 1).entries[0].entry->name == "Moved");
    // ranges: on every day, the ends included, shifted, over New Year, once per day
    bcal::YearCalendar r(2026, 13);
    r.add_entry(entry("Span", {{D("25.12"), "", D("27.12")}, {D("29.12"), "", D("02.01")}, {D("p"), "", D("p+1")}}));
    CHECK(r.at(1, 7).entries.size() == 1 && r.at(1, 9).entries.size() == 1 && r.at(1, 10).entries.empty());   // 25.-27.12 + 13
    CHECK(r.at(1, 11).entries.size() == 1 && r.at(1, 15).entries.size() == 1 && r.at(1, 16).entries.empty());  // 29.12.-02.01 + 13
    CHECK(r.at(4, 12).entries.size() == 1 && r.at(4, 13).entries.size() == 1 && r.at(4, 14).entries.empty());
    bcal::YearCalendar shifted(2026);
    shifted.add_entry(entry("Shift", {{D("p<mon"), "", D("p+1>wed")}}));
    CHECK(shifted.at(4, 6).entries.size() == 1 && shifted.at(4, 15).entries.size() == 1 && shifted.at(4, 5).entries.empty());   // Mon 6.4. .. Wed 15.4.
    CHECK(shifted.at(4, 16).entries.empty());
    bcal::YearCalendar mixed(2026);
    mixed.add_entry(entry("Mix", {{D("01.01"), "", D("p")}}));
    CHECK(mixed.at(1, 1).entries.size() == 1 && mixed.at(4, 12).entries.size() == 1 && mixed.at(4, 13).entries.empty());
    bcal::YearCalendar nonexistent(2026);
    nonexistent.add_entry(entry("Never", {{D("29.02"), "", D("05.03")}}));
    CHECK(nonexistent.at(3, 1).entries.empty() && nonexistent.at(3, 5).entries.empty());   // 29.02.2026 does not exist
    bcal::YearCalendar old(2026, 13);   // apply_to is the weekday of the shifted date: 25.12.+13 = Wed 7.1., 26.12. = Thu
    old.add_entry(entry("Old", {{D("25.12"), "", D("27.12"), {2}}, {D("25.12"), "", std::nullopt, {3}}}));
    CHECK(old.at(1, 7).entries.size() == 1 && old.at(1, 8).entries.size() == 0 && old.at(1, 9).entries.size() == 0);
    CHECK(old.at(1, 7).entries[0].day->apply_to == bcal::Weekdays({2}));
    bcal::YearCalendar lent(2026);
    lent.add_entry(entry("Lent", {{D("p-7"), "", D("p-1"), {0, 1, 2, 3, 4}}, {D("p-7"), "", D("p-1"), {5, 6}}}));
    CHECK(lent.at(4, 5).entries.size() == 1 && lent.at(4, 5).entries[0].day->apply_to == bcal::Weekdays({5, 6}));   // Sunday
    CHECK(lent.at(4, 6).entries.size() == 1 && lent.at(4, 6).entries[0].day->apply_to == bcal::Weekdays({0, 1, 2, 3, 4}));
    CHECK(lent.at(4, 10).entries.size() == 1 && lent.at(4, 11).entries.size() == 1 && lent.at(4, 12).entries.empty());
    r.add_entry(entry("Overlap", {{D("25.12"), "", D("26.12")}, {D("26.12"), "", D("27.12")}}));
    CHECK(r.at(1, 8).entries.size() == 3 && r.at(1, 8).entries[2].entry->name == "Overlap");   // every item of an entry
    // a day of the previous year's date shifted into this year
    bcal::YearCalendar y(2027, 13);
    y.add_entry(entry("Dec", {{D("25.12"), ""}}));
    y.add_entry(entry("Prev", {{D("31.12"), ""}}));
    CHECK(y.at(1, 7).entries.size() == 1 && y.at(1, 13).entries.size() == 1);
    CHECK(y.at(12, 25).entries.empty() && y.at(12, 31).entries.empty());   // 25.12 and 31.12 of 2027 are in 2028
  }

  std::printf(failures ? "%d failure(s)\n" : "all tests passed\n", failures);
  return failures ? 1 : 0;
}
