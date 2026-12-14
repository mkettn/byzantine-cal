#include "day.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <regex>
#include <sstream>
#include <string_view>
#include <vector>

#include <spdlog/spdlog.h>

namespace bcal {

namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return s;
}

DayResult fail(std::string msg) { return {std::nullopt, std::move(msg)}; }

int days_in_month(int month) {
  static constexpr std::array<int, 12> d = {31, 29, 31, 30, 31, 30,
                                            31, 31, 30, 31, 30, 31};
  return d[static_cast<size_t>(month - 1)];  // Feb: 29 (valid in leap years)
}

// The syntax of a date, once:  (DD.MM | p) [!] [(+|-)N[d|w]] [(<|>)weekday]
// 1 day, 2 month, 3 p, 4 !, 5 sign, 6 number, 7 unit, 8 < or >, 9 weekday
const std::regex& date_syntax() {
  static const std::regex syntax(R"(^(?:(\d{1,2})\.(\d{1,2})|(p))(!)?(?:([+-])(\d{1,4})([dw])?)?(?:([<>])([a-z]+))?$)",
                                 std::regex::icase);
  return syntax;
}

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string part;
  while (std::getline(ss, part, sep)) out.push_back(part);
  if (!s.empty() && s.back() == sep) out.emplace_back();
  return out;
}

std::string trim(const std::string& s) {
  auto b = s.find_first_not_of(" \t");
  if (b == std::string::npos) return {};
  return s.substr(b, s.find_last_not_of(" \t") - b + 1);
}

}  // namespace

std::optional<int> parse_weekday(const std::string& name) {
  static constexpr std::array<std::string_view, 7> names = {
      "mon", "tue", "wed", "thu", "fri", "sat", "sun"};
  auto n = lower(name);
  for (size_t i = 0; i < names.size(); ++i)
    if (n == names[i]) return static_cast<int>(i);
  return std::nullopt;
}

DayResult parse_day(const std::string& text) {
  std::smatch m;
  if (!std::regex_match(text, m, date_syntax()))
    return fail("\"" + text + "\" is not a date: use DD.MM or p, then an optional !, an offset such as +3 or -7w "
                "and a shift such as <wed or >sun" +
                (text.find('!') != std::string::npos ? " (the ! comes right after the date: p!+3)" : ""));
  Day r;
  r.kind = m[3].matched ? Day::Kind::Pascha : Day::Kind::Solar;
  r.no_offset = m[4].matched && r.kind == Day::Kind::Solar;
  if (m[4].matched && !r.no_offset)
    spdlog::info("the ! in \"{}\" has no effect: Pascha dates are not shifted by the offset", text);
  if (r.kind == Day::Kind::Solar) {
    r.day = std::stoi(m[1]);
    r.month = std::stoi(m[2]);
    if (r.month < 1 || r.month > 12) return fail("month must be 1-12 in \"" + text + "\"");
    if (r.day < 1 || r.day > days_in_month(r.month))
      return fail("day " + std::to_string(r.day) + " does not exist in month " + std::to_string(r.month) + " (\"" +
                  text + "\")");
  }
  if (m[5].matched) r.offset_days = (m[5] == "-" ? -1 : 1) * std::stoi(m[6]) * (lower(m[7]) == "w" ? 7 : 1);
  if (m[8].matched) {
    const auto weekday = parse_weekday(m[9]);
    if (!weekday) return fail("unknown weekday \"" + m[9].str() + "\" in \"" + text + "\" (use mon..sun)");
    (m[8] == "<" ? r.prev_weekday : r.next_weekday) = weekday;
  }
  return {r, {}};
}

DayRangeResult parse_day_range(const std::string& text) {
  auto parse = [](const std::string& date) -> std::pair<std::optional<Day>, std::string> {
    const auto parsed = parse_day(date);
    return {parsed.day, "invalid date: " + parsed.error};
  };
  const auto pos = text.find("..");
  if (pos == std::string::npos) {
    auto [day, error] = parse(text);
    if (!day) return {std::nullopt, error};
    return {DayRange{*day, std::nullopt}, {}};
  }
  if (text.find("..", pos + 2) != std::string::npos)
    return {std::nullopt, "range \"" + text + "\" has more than one \"..\""};
  auto [start, start_error] = parse(text.substr(0, pos));
  if (!start) return {std::nullopt, start_error};
  auto [end, end_error] = parse(text.substr(pos + 2));
  if (!end) return {std::nullopt, end_error};
  if (ends_before_start(*start, *end)) return {std::nullopt, "range \"" + text + "\" ends before it starts"};
  return {DayRange{*start, *end}, {}};
}

Weekdays parse_weekday_key(const std::string& key, std::string& err) {
  Weekdays days;
  auto one = [](const std::string& n) {  // lowercase names only
    return n == lower(n) ? parse_weekday(n) : std::nullopt;
  };
  const auto pos = key.find("..");
  if (pos != std::string::npos) {
    auto a = one(key.substr(0, pos)), b = one(key.substr(pos + 2));
    if (!a || !b || key.find(',') != std::string::npos) {
      err = "invalid weekday range \"" + key +
            "\" (write e.g. mon..fri, lowercase, no spaces or commas)";
      return {};
    }
    for (int d = *a;; d = (d + 1) % 7) {  // may wrap, e.g. sat..mon
      days.insert(d);
      if (d == *b) break;
    }
    return days;
  }
  for (const auto& item : split(key, ',')) {
    auto d = one(trim(item));
    if (!d) {
      err = "unknown weekday \"" + trim(item) + "\" in \"" + key +
            "\" (use lowercase mon tue wed thu fri sat sun)";
      return {};
    }
    days.insert(*d);
  }
  if (days.empty()) err = "empty weekday key";
  return days;
}

bool ends_before_start(const Day& start, const Day& end) {
  return start.kind == Day::Kind::Pascha && end.kind == Day::Kind::Pascha &&
         !start.prev_weekday && !start.next_weekday && !end.prev_weekday && !end.next_weekday &&
         end.offset_days < start.offset_days;
}

}  // namespace bcal
