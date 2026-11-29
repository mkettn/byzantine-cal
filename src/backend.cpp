#include "backend.h"

#include <cstdio>
#include <utility>

#include "byzantine_cal_config.h"
#include "template_backend.h"

namespace bcal {

namespace {

nlohmann::json day_json(const std::chrono::year_month_day& date, const Language& language) {
  const int y = static_cast<int>(date.year());
  const unsigned m = static_cast<unsigned>(date.month());
  const unsigned d = static_cast<unsigned>(date.day());
  char iso[16], basic[16];
  std::snprintf(iso, sizeof iso, "%04d-%02u-%02u", y, m, d);
  std::snprintf(basic, sizeof basic, "%04d%02u%02u", y, m, d);
  const unsigned weekday = std::chrono::weekday{std::chrono::sys_days{date}}.iso_encoding();
  return {{"date", iso}, {"date_basic", basic}, {"year", y}, {"month", m}, {"day", d},
          {"weekday", weekday}, {"weekday_name", language.weekday(weekday)}};
}

// year, offset_days, pascha and ui, and the days that have something to show: `days` is the
// list, `months` the months that have some, each with its days.
nlohmann::json model_of(const YearCalendar& calendar, const Language& language,
                        const std::function<bool(const CalendarDay&, nlohmann::json&)>& fill) {
  nlohmann::json days = nlohmann::json::array(), months = nlohmann::json::array();
  for (const auto& day : calendar) {
    auto json = day_json(day.date, language);
    if (!fill(day, json)) continue;
    const unsigned month = json["month"];
    if (months.empty() || months.back()["number"] != month)
      months.push_back({{"number", month}, {"name", language.month(month)}, {"days", nlohmann::json::array()}});
    months.back()["days"].push_back(json);
    days.push_back(std::move(json));
  }
  return {{"year", calendar.year()}, {"offset_days", calendar.offset_days()},
          {"pascha", day_json(calendar.pascha(), language)["date"]}, {"ui", language.ui()},
          {"days", std::move(days)}, {"months", std::move(months)}};
}

nlohmann::json entries_json(const CalendarDay& day) {
  nlohmann::json entries = nlohmann::json::array();
  for (const auto& ref : day.entries) {
    const auto& title = ref.day->title;
    entries.push_back({{"name", ref.entry->name}, {"type", ref.entry->type}, {"fields", ref.entry->fields}, {"title", title},
                       {"summary", title.empty() ? ref.entry->name : ref.entry->name + ": " + title},
                       {"description", ref.entry->description}, {"data", ref.day->data}});
  }
  return entries;
}

// Adds `fasting` and `label` to a day with a rule: the annotation of the last item on the day that has one.
bool add_fasting(const CalendarDay& day, nlohmann::json& json) {
  const EntryRef* winner = nullptr;
  for (const auto& ref : day.entries)
    if (ref.day->data.contains("fasting")) winner = &ref;
  if (!winner) return false;
  const auto& rule = winner->day->data["fasting"];
  json["fasting"] = rule.is_string() ? rule.get<std::string>() : rule.dump();
  json["label"] = winner->day->title.empty() ? winner->entry->name : winner->day->title;
  return true;
}

// The days with a fasting rule.
class FastingBackend : public Backend {
 public:
  std::string name() const override { return "fasting"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language) const override {
    return model_of(calendar, language, add_fasting);
  }
};

// The days with entries. The summary of an entry is its name, and the title of the day after it if
// there is one.
class EventsBackend : public Backend {
 public:
  std::string name() const override { return "events"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language) const override {
    return model_of(calendar, language, [](const CalendarDay& day, nlohmann::json& json) {
      json["entries"] = entries_json(day);
      return !json["entries"].empty();
    });
  }
};

// The `fasting` data (the days with a rule, the months with their `days`) and the month grids: all
// months, with the weeks of Monday first and 7 cells each, null before the 1st and after the last day.
// Every day has its entries and their merged data; a day with a rule also has `fasting` and `label`.
class CalendarBackend : public Backend {
 public:
  std::string name() const override { return "calendar"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language) const override {
    nlohmann::json days = nlohmann::json::array(), months = nlohmann::json::array(), week = nlohmann::json::array();
    auto end_week = [&] {
      while (week.size() < 7) week.push_back(nullptr);
      months.back()["weeks"].push_back(std::exchange(week, nlohmann::json::array()));
    };
    for (const auto& day : calendar) {
      auto cell = day_json(day.date, language);
      cell["entries"] = entries_json(day);
      cell["data"] = nlohmann::json::object();
      for (const auto& ref : day.entries) cell["data"].update(ref.day->data);   // the later item wins per key
      const unsigned month = cell["month"];
      if (months.empty() || months.back()["number"] != month) {
        if (!week.empty()) end_week();
        months.push_back({{"number", month}, {"name", language.month(month)}, {"days", nlohmann::json::array()},
                          {"weeks", nlohmann::json::array()}});
        week = nlohmann::json(cell["weekday"].get<unsigned>() - 1, nullptr);
      }
      if (add_fasting(day, cell)) {
        months.back()["days"].push_back(cell);
        days.push_back(cell);
      }
      week.push_back(std::move(cell));
      if (week.size() == 7) end_week();
    }
    if (!week.empty()) end_week();
    return {{"year", calendar.year()}, {"offset_days", calendar.offset_days()},
            {"pascha", day_json(calendar.pascha(), language)["date"]}, {"ui", language.ui()},
            {"days", std::move(days)}, {"months", std::move(months)}};
  }
};

}  // namespace

const Backend& find_backend(const std::string& name) {
  static const FastingBackend fasting;
  static const EventsBackend events;
  static const CalendarBackend calendar;
  for (const Backend* backend : {static_cast<const Backend*>(&fasting), static_cast<const Backend*>(&events),
                                 static_cast<const Backend*>(&calendar)})
    if (backend->name() == name) return *backend;
  throw ConfigError("unknown backend \"" + name + "\" (use fasting, events or calendar)");
}

std::string generate(const Backend& backend, const std::string& template_text, const YearCalendar& calendar,
                     const Language& language) {
  return render_template(backend.model(calendar, language), template_text);
}

std::string expand_name(const std::string& pattern, int year, const std::string& language) {
  std::string out;
  for (size_t i = 0; i < pattern.size(); ++i) {
    if (pattern[i] != '$') {
      out += pattern[i];
      continue;
    }
    if (pattern.compare(i, 2, "$$") == 0) {
      out += '$';
      ++i;
    } else if (pattern.compare(i, 5, "$year") == 0) {
      out += std::to_string(year);
      i += 4;
    } else if (pattern.compare(i, 5, "$lang") == 0) {
      out += language;
      i += 4;
    } else {
      throw ConfigError("unknown name after $ in " + pattern + " (use $year, $lang or $$)");
    }
  }
  return out;
}

std::filesystem::path output_path(const std::optional<std::string>& file, const std::string& template_file,
                                  int year, const std::string& language) {
  const bool inja = template_file.size() > 5 && template_file.compare(template_file.size() - 5, 5, ".inja") == 0;
  const std::filesystem::path path =
      expand_name(file.value_or(inja ? template_file.substr(0, template_file.size() - 5) : template_file), year, language);
  if (path.empty() || path.is_absolute() || path.filename().empty() || path.filename() == "." || path.filename() == "..")
    throw ConfigError("the output file " + path.string() + " must be a file name inside the output directory");
  for (const auto& part : path)
    if (part == "..") throw ConfigError("the output file " + path.string() + " must be inside the output directory");
  return path.lexically_normal();
}

}  // namespace bcal
