#include "backend.h"

#include <cstdio>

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

// The days with a fasting rule: the `fasting` annotation of the last item on the day that has one.
class FastingBackend : public Backend {
 public:
  std::string name() const override { return "fasting"; }
  bool supports(const std::string& format) const override { return format == "html"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language) const override {
    return model_of(calendar, language, [](const CalendarDay& day, nlohmann::json& json) {
      const EntryRef* winner = nullptr;
      for (const auto& ref : day.entries)
        if (ref.day->data.contains("fasting")) winner = &ref;
      if (!winner) return false;
      const auto& rule = winner->day->data["fasting"];
      json["fasting"] = rule.is_string() ? rule.get<std::string>() : rule.dump();
      json["label"] = winner->day->title.empty() ? winner->entry->name : winner->day->title;
      return true;
    });
  }
};

// The days with entries, except the entries of the type fasting. The summary of an entry is its
// name, and the title of the day after it if there is one.
class EventsBackend : public Backend {
 public:
  std::string name() const override { return "events"; }
  bool supports(const std::string& format) const override { return format == "md" || format == "ics"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language) const override {
    return model_of(calendar, language, [](const CalendarDay& day, nlohmann::json& json) {
      json["entries"] = nlohmann::json::array();
      for (const auto& ref : day.entries) {
        if (ref.entry->type == "fasting") continue;
        const auto& title = ref.day->title;
        json["entries"].push_back({{"name", ref.entry->name}, {"type", ref.entry->type}, {"title", title},
                                   {"summary", title.empty() ? ref.entry->name : ref.entry->name + ": " + title},
                                   {"description", ref.entry->description}, {"data", ref.day->data}});
      }
      return !json["entries"].empty();
    });
  }
};

}  // namespace

const Backend& find_backend(const std::string& name) {
  static const FastingBackend fasting;
  static const EventsBackend events;
  for (const Backend* backend : {static_cast<const Backend*>(&fasting), static_cast<const Backend*>(&events)})
    if (backend->name() == name) return *backend;
  throw ConfigError("unknown backend \"" + name + "\" (use fasting or events)");
}

std::string template_name(const Backend& backend, const std::string& format) {
  return backend.name() + "." + format + ".inja";
}

void require_format(const Backend& backend, const std::string& format) {
  if (!backend.supports(format))
    throw ConfigError("the backend " + backend.name() + " does not support the format " + format);
}

std::string generate(const Backend& backend, const std::string& format, const std::string& template_text,
                     const YearCalendar& calendar, const Language& language) {
  require_format(backend, format);
  const auto text = render_template(backend.model(calendar, language), template_text);
  return format == "ics" ? fold_ics(text) : text;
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
  const std::filesystem::path path = expand_name(file.value_or(template_file.substr(0, template_file.size() - 5)), year, language);
  if (path.empty() || path.is_absolute() || path.filename().empty() || path.filename() == "." || path.filename() == "..")
    throw ConfigError("the output file " + path.string() + " must be a file name inside the output directory");
  for (const auto& part : path)
    if (part == "..") throw ConfigError("the output file " + path.string() + " must be inside the output directory");
  return path.lexically_normal();
}

}  // namespace bcal
