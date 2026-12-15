#include "backend.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <numeric>
#include <set>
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

// year, offset_days, pascha and ui.
nlohmann::json base_model(const YearCalendar& calendar, const Language& language) {
  return {{"year", calendar.year()}, {"offset_days", calendar.offset_days()},
          {"pascha", day_json(calendar.pascha(), language)["date"]}, {"ui", language.ui()}};
}

// A file: its absolute path, the parts of it, and the path relative to the project directory (empty: the
// current one). An entry that was not read from a file has an empty path and empty values.
nlohmann::json file_json(const std::filesystem::path& file, const std::filesystem::path& project_dir) {
  if (file.empty()) return {{"path", ""}, {"directory", ""}, {"name", ""}, {"stem", ""}, {"extension", ""}, {"relative", ""}, {"relative_directory", ""}};
  const auto base = (project_dir.empty() ? std::filesystem::current_path() : std::filesystem::absolute(project_dir)).lexically_normal();
  const auto path = std::filesystem::absolute(file).lexically_normal();
  const auto relative = path.lexically_relative(base);
  const auto relative_directory = relative.parent_path().empty() ? std::filesystem::path(".") : relative.parent_path();
  return {{"path", path.string()}, {"directory", path.parent_path().string()}, {"name", path.filename().string()},
          {"stem", path.stem().string()}, {"extension", path.extension().string()},
          {"relative", relative.string()}, {"relative_directory", relative_directory.string()}};
}

// The base model, and the days that have something to show: `days` is the list, `months` the months
// that have some, each with its days.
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
  auto model = base_model(calendar, language);
  model["days"] = std::move(days);
  model["months"] = std::move(months);
  return model;
}

// The `file` of every entry of the calendar, built once.
using FileMap = std::map<const Entry*, nlohmann::json>;
FileMap files_of(const YearCalendar& calendar, const std::filesystem::path& project_dir) {
  FileMap files;
  for (const auto& entry : calendar.entries()) files[&entry] = file_json(entry.file, project_dir);
  return files;
}

nlohmann::json entries_json(const CalendarDay& day, const FileMap& files) {
  nlohmann::json entries = nlohmann::json::array();
  for (const auto& ref : day.entries) {
    const auto& title = ref.day->title;
    entries.push_back({{"name", ref.entry->name}, {"type", ref.entry->type}, {"fields", ref.entry->fields}, {"title", title}, {"_file", files.at(ref.entry)},
                       {"data", ref.day->data}});
  }
  return entries;
}

// The days with entries.
class EventsBackend : public Backend {
 public:
  std::string name() const override { return "events"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language,
                       const std::filesystem::path& project_dir, bool) const override {
    const auto files = files_of(calendar, project_dir);
    return model_of(calendar, language, [&](const CalendarDay& day, nlohmann::json& json) {
      json["entries"] = entries_json(day, files);
      return !json["entries"].empty();
    });
  }
};

// The data of a day: the later item replaces a key, except for a key that an item fixed with a `!` suffix.
// ConfigError if two items fix the same key.
void merge_data(nlohmann::json& data, const CalendarDay& day) {
  std::map<std::string, std::pair<const Entry*, int>> fixed;   // key -> where it was fixed first
  for (const auto& ref : day.entries) {
    for (const auto& [key, value] : ref.day->data.items()) {
      const auto at = ref.day->fixed.find(key);
      if (at != ref.day->fixed.end()) {
        const auto [first, added] = fixed.try_emplace(key, ref.entry, at->second);
        if (!added)
          throw ConfigError(ref.entry->file.string() + ":" + std::to_string(at->second) + ": \"" + key + "!\" is already fixed at " +
                            first->second.first->file.string() + ":" + std::to_string(first->second.second));
      } else if (fixed.count(key)) {
        continue;
      }
      data[key] = value;
    }
  }
}

// The days with entries, and the months as grids (with a range only the months of the range): weeks of 7 cells, Monday first, null before the 1st
// and after the last day. A day has its entries and their merged data.
class CalendarBackend : public Backend {
 public:
  std::string name() const override { return "calendar"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language,
                       const std::filesystem::path& project_dir, bool) const override {
    const auto files = files_of(calendar, project_dir);
    nlohmann::json days = nlohmann::json::array(), months = nlohmann::json::array(), week = nlohmann::json::array();
    auto end_week = [&] {
      while (week.size() < 7) week.push_back(nullptr);
      months.back()["weeks"].push_back(std::exchange(week, nlohmann::json::array()));
    };
    std::set<unsigned> range_months;   // the months with a day in the range
    for (const auto& day : calendar) {
      auto cell = day_json(day.date, language);
      if (calendar.in_range(day)) range_months.insert(cell["month"].get<unsigned>());
      cell["entries"] = entries_json(day, files);
      cell["data"] = nlohmann::json::object();
      merge_data(cell["data"], day);
      const unsigned month = cell["month"];
      if (months.empty() || months.back()["number"] != month) {
        if (!week.empty()) end_week();
        months.push_back({{"number", month}, {"name", language.month(month)}, {"days", nlohmann::json::array()},
                          {"weeks", nlohmann::json::array()}});
        week = nlohmann::json(cell["weekday"].get<unsigned>() - 1, nullptr);
      }
      if (!day.entries.empty()) {
        months.back()["days"].push_back(cell);
        days.push_back(cell);
      }
      week.push_back(std::move(cell));
      if (week.size() == 7) end_week();
    }
    if (!week.empty()) end_week();
    // With a range, only the months that it touches.
    std::erase_if(months.get_ref<nlohmann::json::array_t&>(), [&](const nlohmann::json& month) {
      return !range_months.count(month["number"].get<unsigned>());
    });
    auto model = base_model(calendar, language);
    model["days"] = std::move(days);
    model["months"] = std::move(months);
    return model;
  }
};

// The files that the entries come from: for each one its path and its entries, with their days. The entries are the
// ones of the calendar, so the filter of the output selects the files. `sort_by_date`: see Backend::model().
class FilesBackend : public Backend {
 public:
  std::string name() const override { return "files"; }

  nlohmann::json model(const YearCalendar& calendar, const Language& language,
                       const std::filesystem::path& project_dir, bool sort_by_date) const override {
    std::map<const Entry*, std::size_t> first_day;   // the index of the first day that has the entry
    std::map<const Entry*, std::vector<std::pair<std::size_t, const EntryDay*>>> days_of;   // day index, item
    for (std::size_t i = 0; i < calendar.size(); ++i)
      for (const auto& ref : (calendar.begin() + static_cast<std::ptrdiff_t>(i))->entries) {
        first_day.emplace(ref.entry, i);
        days_of[ref.entry].emplace_back(i, ref.day);
      }
    std::vector<std::string> dates;   // `date` of each day of the calendar
    for (const auto& day : calendar) dates.push_back(day_json(day.date, language)["date"]);

    std::vector<nlohmann::json> files;
    std::vector<std::size_t> first;   // of each file, the first day of its entries
    std::vector<std::string> seen;
    for (const auto& entry : calendar.entries()) {
      auto file = file_json(entry.file, project_dir);
      auto at = std::find(seen.begin(), seen.end(), file["path"].get<std::string>());
      if (at == seen.end()) {
        seen.push_back(file["path"]);
        at = seen.end() - 1;
        file["entry_name"] = entry.name;   // `name` is the file name
        file["title"] = entry.days.front().title;
        file["entries"] = nlohmann::json::array();
        files.push_back(std::move(file));
        first.push_back(calendar.size());
      }
      const auto i = static_cast<std::size_t>(at - seen.begin());
      auto days = nlohmann::json::array();
      for (const auto& [day, item] : days_of[&entry]) {
        days.push_back({{"date", dates[day]}, {"title", item->title}, {"data", item->data}});
      }
      files[i]["entries"].push_back({{"name", entry.name}, {"type", entry.type}, {"lang", entry.lang}, {"fields", entry.fields},
                                     {"title", entry.days.front().title}, {"_days", std::move(days)}});
      if (const auto day = first_day.find(&entry); day != first_day.end()) first[i] = std::min(first[i], day->second);
    }

    std::vector<std::size_t> order(files.size());
    std::iota(order.begin(), order.end(), 0);
    if (sort_by_date) std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return first[a] < first[b]; });
    auto model = base_model(calendar, language);
    model["files"] = nlohmann::json::array();
    for (const auto i : order) model["files"].push_back(std::move(files[i]));
    return model;
  }
};

}  // namespace

const Backend& find_backend(const std::string& name) {
  static const EventsBackend events;
  static const CalendarBackend calendar;
  static const FilesBackend files;
  for (const Backend* backend : {static_cast<const Backend*>(&events), static_cast<const Backend*>(&calendar),
                                 static_cast<const Backend*>(&files)})
    if (backend->name() == name) return *backend;
  throw ConfigError("unknown backend \"" + name + "\" (use events, calendar or files)");
}

std::string generate(const Backend& backend, const std::string& template_text, const YearCalendar& calendar,
                     const Language& language, const GenerateContext& context) {
  auto model = backend.model(calendar, language, context.project_dir, context.sort_by_date);
  model["cfg"] = context.cfg;
  for (const auto& [name, value] : context.constants.items()) {
    if (model.contains(name)) throw ConfigError("-D " + name + ": the name is used by the data of the template");
    model[name] = value;
  }
  return render_template(model, template_text, context.find_include);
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
