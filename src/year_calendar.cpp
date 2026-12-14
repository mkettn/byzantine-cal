#include "year_calendar.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

#include <spdlog/spdlog.h>

#include "pascha.h"

namespace bcal {

namespace {

using namespace std::chrono;

// Weekday numbering of Day / weekday keys: 0 = mon .. 6 = sun.
int weekday_index(sys_days d) {
  return static_cast<int>((weekday{d}.c_encoding() + 6) % 7);
}

bool is_solar(const Day& d) { return d.kind == Day::Kind::Solar; }

}  // namespace

YearCalendar::YearCalendar(int year, int offset_days)
    : year_(year), offset_days_(offset_days) {
  if (year < kMinYear || year > kMaxYear)
    throw std::invalid_argument("year must be in 1..9999");

  pascha_ = orthodox_pascha(year);

  const sys_days first{std::chrono::year{year} / January / 1};
  const sys_days last{std::chrono::year{year} / December / 31};
  for (sys_days d = first; d <= last; d += days{1})
    days_.push_back({year_month_day{d}, {}});
}

std::optional<sys_days> YearCalendar::resolve(const Day& d,
                                              int solar_year) const {
  sys_days r;
  if (is_solar(d)) {
    year_month_day ymd{std::chrono::year{solar_year},
                       std::chrono::month(static_cast<unsigned>(d.month)),
                       std::chrono::day(static_cast<unsigned>(d.day))};
    if (!ymd.ok()) return std::nullopt;
    r = sys_days{ymd} + days{(d.no_offset ? 0 : offset_days_) + d.offset_days};
  } else {
    r = sys_days{pascha_} + days{d.offset_days};
  }
  if (d.next_weekday) {
    while (weekday_index(r) != *d.next_weekday) r += days{1};
  } else if (d.prev_weekday) {
    while (weekday_index(r) != *d.prev_weekday) r -= days{1};
  }
  return r;
}

void YearCalendar::apply(sys_days from, sys_days to, const Weekdays& weekdays,
                         const std::function<void(CalendarDay&)>& set) {
  const sys_days first{std::chrono::year{year_} / January / 1};
  const sys_days last{std::chrono::year{year_} / December / 31};
  // Only the part inside this year matters.
  for (sys_days d = std::max(from, first); d <= std::min(to, last);
       d += days{1})
    if (weekdays.count(weekday_index(d)))
      set(days_[static_cast<std::size_t>((d - first).count())]);
}

void YearCalendar::limit_to(const DayRange& range) {
  auto start = range.start;
  auto end = range.end.value_or(range.start);
  start.no_offset = end.no_offset = true;
  in_range_ = std::vector<bool>(days_.size(), false);
  place(start, end, all_weekdays(), [&](CalendarDay& day) { (*in_range_)[static_cast<std::size_t>(&day - days_.data())] = true; });
}

bool YearCalendar::in_range(const CalendarDay& day) const {
  return !in_range_ || (*in_range_)[static_cast<std::size_t>(&day - days_.data())];
}

const Entry* YearCalendar::add_entry(Entry entry) {
  const Entry& kept = entries_.emplace_back(std::move(entry));
  bool placed = false;
  for (const EntryDay& entry_day : kept.days) {
    const bool empty = place(entry_day.day, entry_day.end.value_or(entry_day.day), entry_day.apply_to, [&](CalendarDay& day) {
      if (in_range_ && !(*in_range_)[static_cast<std::size_t>(&day - days_.data())]) return;
      day.entries.push_back({&kept, &entry_day});
      placed = true;
    });
    if (empty) spdlog::warn("{}: \"{}\" has a range that ends before it starts, so it has no days", kept.file.string(), kept.name);
  }
  if (in_range_ && !placed) {
    entries_.pop_back();
    return nullptr;
  }
  return &kept;
}

bool YearCalendar::place(const Day& start, const Day& end, const Weekdays& weekdays,
                         const std::function<void(CalendarDay&)>& set) {
  if (!is_solar(start) || !is_solar(end)) {
    // Pascha relative (or mixed): relative to this year.
    auto s = resolve(start, year_);
    auto e = resolve(end, year_);
    if (!s || !e) return false;
    apply(*s, *e, weekdays, set);
    return *e < *s;
  }
  // A range of fixed dates whose end is before its start crosses New Year.
  // Dates of the previous or the next year can be shifted into this year.
  const bool crosses =
      end.month < start.month || (end.month == start.month && end.day < start.day);
  // The offsets of the ends move a date into this year from further away.
  const int span = 1 + std::max(std::abs(start.offset_days), std::abs(end.offset_days)) / 365;
  bool any = false, all_empty = true;   // over the years in which both ends exist
  for (int y = year_ - span; y <= year_ + span; ++y) {
    auto s = resolve(start, y);
    auto e = resolve(end, crosses ? y + 1 : y);
    if (!s || !e) continue;
    apply(*s, *e, weekdays, set);
    any = true;
    all_empty = all_empty && *e < *s;
  }
  return any && all_empty;
}

const CalendarDay& YearCalendar::at(year_month_day date) const {
  if (!date.ok() || date.year() != std::chrono::year{year_})
    throw std::out_of_range("date is not in the calendar's year");
  const sys_days first{std::chrono::year{year_} / January / 1};
  return days_[static_cast<std::size_t>((sys_days{date} - first).count())];
}

const CalendarDay& YearCalendar::at(unsigned month, unsigned day) const {
  // Reject values that the chrono types would silently truncate.
  if (month > 12 || day > 31)
    throw std::out_of_range("not a valid month or day");
  return at(std::chrono::year{year_} / std::chrono::month{month} /
            std::chrono::day{day});
}

}  // namespace bcal
