# Dates and date ranges

The days of an [entry](entries.md) are dates and date ranges. This page describes how dates are
written, and how a year is generated from them.

## Dates

Dates are written **day first, then month, separated by a dot**. A date is either fixed or
relative to Orthodox Pascha.

| Syntax | Meaning |
|---|---|
| `25.12`, `6.1`, `06.01` | A fixed date. The leading zero is optional. `29.02` is accepted. |
| `03.10!` | A fixed date that is not shifted by the offset of `--old`: it stays on 3 October. |
| `p` | Pascha. |
| `p+39`, `p+39d`, `p-7d` | Days after or before Pascha. `d` is the default unit. |
| `p-7w`, `p+1w` | Weeks after or before Pascha. |
| `p-7w<wed` | The result moved back to the previous Wednesday (or kept, if it is one). |
| `p+1w>sun` | The result moved forward to the next Sunday (or kept, if it is one). |

The `!` is for fixed dates only: Pascha-relative dates are not shifted anyway.

Weekdays are `mon`, `tue`, `wed`, `thu`, `fri`, `sat` and `sun`.

## Date ranges

A range is written `start..end`. Both ends are included.

| Syntax | Meaning |
|---|---|
| `01.02..14.02` | A range of fixed dates. |
| `15.12..05.01` | An end before the start means the range crosses New Year. |
| `p-49d..p` | A range between Pascha-relative dates. The end must not be before the start (checked unless an end has a `<` or `>` shift). |
| `01.10!..07.10` | Each end has its own offset: this range starts on 1 October and, with `--old`, ends on 20 October. Whether a range crosses New Year is decided from the dates as written, so with only one `!` an end can land before the start (`01.10..07.10!` with `--old` is 14 to 7 October), and the range is empty. |
| `01.01..p` | A mix of both. It is resolved within the year, and a range that ends before it starts is empty. |

## Generating a year

```bash
byzantine-cal --year=2026 --old project.yaml
```

`--year` generates the outputs of the project for that year, 1 January to 31 December. Each day
gets the entries that are on it.

- **All dates in the output are Gregorian.** `--old` is for dates written in the old (Julian)
  calendar: it adds 13 days to every fixed date, so an entry on 25.12. is found on 7 January. A date
  with `!` is not shifted. The shift also crosses year boundaries: 25.12. of the previous year lands
  on 7 January of the requested year. `apply_to` uses the weekday of the date as resolved, shifted or
  not.
- **Pascha-relative dates are not shifted.** They refer to the Pascha of the requested year, and a
  date that falls outside the year is ignored.
- **29.02.** exists only in leap years. In other years the entry has no effect for that date. A range
  with 29.02. as one of its ends is skipped in a year where the date does not exist, but a range that
  crosses New Year can still apply through the neighbouring year.
- **Years** from 1 to 9999 are accepted. The 13-day difference between the calendars is exact from
  1900 to 2099, and used for every year, also for the Gregorian date of Pascha, which is therefore
  approximate outside that range. The offset is meant to be small and is not checked.

## Using it from C++

`YearCalendar` (`src/year_calendar.h`) is the calendar of one year. It is created for a year and an
offset, which is added to the fixed dates. The constructor calculates the day of Pascha. It is
filled with entries:

```cpp
bcal::YearCalendar cal(2026, /*offset_days=*/13);   // cal.pascha() is 12 April 2026

cal.add_entry(entry);                        // an Entry, see Entries
const bcal::CalendarDay& d = cal.at(1, 7);   // 7 January (also takes a std::chrono::year_month_day)
for (const bcal::EntryRef& ref : d.entries) std::cout << ref.entry->name;
for (const bcal::CalendarDay& each : cal) { /* 365 or 366 days, in order */ }
```

All dates outside the class are Gregorian: `at()`, the returned days and the iteration. With an
offset of 13, `at(12, 25)` is the 25 December of the Gregorian calendar.

- **Weekdays** are numbers, 0 (Monday) to 6 (Sunday), in a `bcal::Weekdays` set. `all_weekdays()`
  has all of them.
- **`add_entry()`** hands an `Entry` ([Entries](entries.md)) to the calendar, which keeps it, and
  puts it on its days. It ignores dates that do not exist or fall outside the year. The ends of a
  range are included, and a range of fixed dates whose end is before its start crosses New Year.
- **Days** are `CalendarDay`s: the `date`, the `weekday()` and the list `entries` of an `EntryRef`
  for every item of an entry's `days` that is on it (read-only pointers to the `Entry` and the
  `EntryDay`), in the order they were added. The entries belong to the calendar, so a `YearCalendar`
  can be moved but not copied. `size()` is 365 or 366, and `pascha()` is the Gregorian date of
  Pascha, not shifted by the offset.
- **Errors:** the constructor throws `std::invalid_argument` for a year outside 1..9999, and `at()`
  throws `std::out_of_range` for a date that is not in the year.

`parse_day()` (`src/day.h`) turns the text of a date into a `Day`, or returns an error message.
