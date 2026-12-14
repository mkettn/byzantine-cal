#pragma once
#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "day.h"
#include "entry.h"

namespace bcal {

// An entry and the item of its days that put it on a day; both belong to the YearCalendar.
struct EntryRef {
  const Entry* entry;
  const EntryDay* day;
};

struct CalendarDay {
  std::chrono::year_month_day date;
  std::vector<EntryRef> entries;  // in the order they were added

  std::chrono::weekday weekday() const {
    return std::chrono::weekday{std::chrono::sys_days{date}};
  }
};

class YearCalendar {
 public:
  using const_iterator = std::vector<CalendarDay>::const_iterator;

  explicit YearCalendar(int year, int offset_days = 0);

  // The days point to the entries, so a copy would point into the original.
  YearCalendar(const YearCalendar&) = delete;
  YearCalendar& operator=(const YearCalendar&) = delete;
  YearCalendar(YearCalendar&&) = default;
  YearCalendar& operator=(YearCalendar&&) = default;

  int year() const { return year_; }
  int offset_days() const { return offset_days_; }
  std::size_t size() const { return days_.size(); }

  std::chrono::year_month_day pascha() const { return pascha_; }

  // Only the days of the range get entries, and entries on none of them are skipped (also in entries()).
  // Gregorian dates, not shifted by the offset. Call it first, before the entries are added.
  void limit_to(const DayRange& range);

  // Whether the day is in the range, or there is no range. A day of this calendar.
  bool in_range(const CalendarDay& day) const;

  // The calendar keeps the entry and puts it on its days: with the offset, Pascha-relative, over New
  // Year. Null if the calendar is limited to a range and the entry is on none of its days.
  const Entry* add_entry(Entry entry);

  // All entries that were added, also those that are on no day of the year (but not if limited to a range).
  const std::deque<Entry>& entries() const { return entries_; }

  const CalendarDay& at(std::chrono::year_month_day date) const;
  const CalendarDay& at(unsigned month, unsigned day) const;

  const_iterator begin() const { return days_.begin(); }
  const_iterator end() const { return days_.end(); }

 private:
  std::optional<std::chrono::sys_days> resolve(const Day& d,
                                               int solar_year) const;
  void apply(std::chrono::sys_days first, std::chrono::sys_days last,
             const Weekdays& weekdays, const std::function<void(CalendarDay&)>& set);
  // Whether the range resolves, but ends before it starts, so that it has no days.
  bool place(const Day& start, const Day& end, const Weekdays& weekdays,
             const std::function<void(CalendarDay&)>& set);

  int year_;
  int offset_days_;
  std::chrono::year_month_day pascha_;
  std::vector<CalendarDay> days_;
  std::optional<std::vector<bool>> in_range_;  // a day of days_ is in the range, if limited
  std::deque<Entry> entries_;  // a deque: the days point to its elements
};

}  // namespace bcal
