#include "entry.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include <yaml-cpp/yaml.h>

#include "byzantine_cal_config.h"

namespace bcal {

namespace {

namespace fs = std::filesystem;

[[noreturn]] void fail(const fs::path& file, int line, const std::string& message) {
  throw std::invalid_argument(file.string() + ":" + std::to_string(line) + ": " + message);
}

bool is_fence(const std::string& line) {
  return line.rfind("---", 0) == 0 && line.find_first_not_of(" \t\r", 3) == std::string::npos;
}

std::string trim_lines(const std::string& text) {
  const auto first = text.find_first_not_of("\r\n");
  if (first == std::string::npos) return "";
  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// A node of the header is on line mark + base: the header of a .md file starts on line 2, a
// YAML document of a .yaml file on line 1.
int line_of(const YAML::Node& n, int base) { return n.Mark().is_null() ? base : n.Mark().line + base; }

nlohmann::json to_json(const YAML::Node& n) {
  if (n.IsSequence()) {
    auto array = nlohmann::json::array();
    for (const auto& item : n) array.push_back(to_json(item));
    return array;
  }
  if (n.IsMap()) {
    auto object = nlohmann::json::object();
    for (const auto& kv : n) object[kv.first.as<std::string>()] = to_json(kv.second);
    return object;
  }
  return n.IsNull() ? nlohmann::json(nullptr) : nlohmann::json(n.Scalar());
}

// A language name as in de_DE: lowercase letters, an underscore, uppercase letters or digits.
bool looks_like_language(const std::string& s) {
  const auto us = s.find('_');
  if (us == std::string::npos || us < 2 || us > 3 || s.size() < us + 3) return false;
  return std::all_of(s.begin(), s.begin() + static_cast<long>(us), [](unsigned char c) { return std::islower(c); }) &&
         std::all_of(s.begin() + static_cast<long>(us) + 1, s.end(), [](unsigned char c) { return std::isupper(c) || std::isdigit(c); });
}

// The fields of a map for the language: a key `<field>.<language>` replaces `<field>`, or adds it, and
// the keys of other languages are left out. A key that is not text has an empty name.
struct Field {
  std::string name;
  YAML::Node key, value;
};
std::vector<Field> resolve_fields(const YAML::Node& map, const std::optional<std::string>& language) {
  std::vector<Field> fields;
  auto split = [&](const std::string& key) -> std::optional<std::pair<std::string, std::string>> {
    const auto dot = key.rfind('.');
    if (dot == std::string::npos || dot == 0) return std::nullopt;
    const auto suffix = key.substr(dot + 1);
    const auto base = key.substr(0, dot);
    if (base == "days" || base == "lang" || base == "apply_to") return std::nullopt;   // the same in every language
    if (suffix == language || looks_like_language(suffix)) return std::make_pair(base, suffix);
    return std::nullopt;
  };
  for (const auto& kv : map)
    if (!kv.first.IsScalar() || !split(kv.first.Scalar())) fields.push_back({kv.first.IsScalar() ? kv.first.Scalar() : "", kv.first, kv.second});
  for (const auto& kv : map) {
    const auto translated = kv.first.IsScalar() ? split(kv.first.Scalar()) : std::nullopt;
    if (!translated || translated->second != language) continue;
    const auto same = std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return f.name == translated->first; });
    if (same != fields.end()) same->key = kv.first, same->value = kv.second;
    else fields.push_back({translated->first, kv.first, kv.second});
  }
  return fields;
}

Entry parse_entry(const fs::path& file, const YAML::Node& root, int base, const std::optional<std::string>& language) {
  if (!root.IsMap()) fail(file, line_of(root, base), "an entry must be a map with name and days");

  Entry entry;
  entry.file = file;

  const auto fields = resolve_fields(root, language);
  auto get = [&](const std::string& key) {
    for (const auto& f : fields)
      if (f.name == key) return f.value;
    return YAML::Node(YAML::NodeType::Undefined);
  };
  auto key_line = [&](const std::string& key) {
    for (const auto& f : fields)
      if (f.name == key) return line_of(f.key, base);
    return line_of(root, base);
  };

  const auto name = get("name");
  if (!name || !name.IsScalar() || name.Scalar().empty())
    fail(file, key_line("name"), "name must be non-empty text");
  entry.name = name.Scalar();

  for (const auto& [key, target] : {std::pair<const char*, std::string*>{"type", &entry.type},
                                    std::pair<const char*, std::string*>{"lang", &entry.lang}}) {
    const auto value = get(key);
    if (!value) continue;
    if (!value.IsScalar() || value.Scalar().empty())
      fail(file, key_line(key), std::string(key) + " must be non-empty text");
    *target = value.Scalar();
  }

  for (const auto& f : fields) {
    if (!f.key.IsScalar() || f.name == "days") continue;
    try {
      entry.fields[f.name] = to_json(f.value);
    } catch (const YAML::Exception&) {  // a key that is not text, inside the value
      fail(file, line_of(f.value, base), "the field \"" + f.name + "\" has a name that is not text");
    }
  }

  const auto days = get("days");
  if (!days) fail(file, line_of(root, base), "days is missing");
  if (!days.IsSequence() || days.size() == 0)
    fail(file, key_line("days"), "days must be a list with at least one date");

  // The annotations of a day item: a title, apply_to, and anything else as data.
  auto annotate = [&](EntryDay& entry_day, const YAML::Node& at, const YAML::Node& value) {
    const std::string date = at.Scalar();
    auto title = [&](const YAML::Node& n) {
      if (!n.IsScalar() || n.Scalar().empty())
        fail(file, line_of(at, base), "the title of \"" + date + "\" must be non-empty text");
      return n.Scalar();
    };
    if (!value.IsMap()) {
      entry_day.title = title(value);
      return;
    }
    for (const auto& [key, at_key, item] : resolve_fields(value, language)) {
      if (!at_key.IsScalar()) fail(file, line_of(at_key, base), "annotation names must be text");
      if (key == "title") {
        entry_day.title = title(item);
      } else if (key == "apply_to") {
        if (!item.IsScalar()) fail(file, line_of(item, base), "apply_to must be text, for example mon..fri or \"sat,sun\"");
        std::string err;
        entry_day.apply_to = parse_weekday_key(item.Scalar(), err);
        if (!err.empty()) fail(file, line_of(item, base), "apply_to: " + err);
      } else if (item.IsNull()) {
        fail(file, line_of(at_key, base), "the annotation \"" + key + "\" has no value" +
                 (parse_weekday(key) ? " (a list of weekdays needs quotes: apply_to: \"mon,sun\")" : ""));
      } else {
        try {
          entry_day.data[key] = to_json(item);
        } catch (const YAML::Exception&) {  // a key that is not text, inside the value
          fail(file, line_of(item, base), "the annotation \"" + key + "\" has a name that is not text");
        }
      }
    }
  };
  auto add = [&](const YAML::Node& at, const std::string& date, const YAML::Node& value) {
    const auto pos = date.find("..");
    auto parse = [&](const std::string& text) {
      const auto parsed = parse_day(text);
      if (!parsed.day) fail(file, line_of(at, base), "invalid date: " + parsed.error);
      return *parsed.day;
    };
    EntryDay entry_day;
    if (pos == std::string::npos) {
      entry_day.day = parse(date);
    } else {
      if (date.find("..", pos + 2) != std::string::npos)
        fail(file, line_of(at, base), "range \"" + date + "\" has more than one \"..\"");
      entry_day.day = parse(date.substr(0, pos));
      entry_day.end = parse(date.substr(pos + 2));
      if (ends_before_start(entry_day.day, *entry_day.end))
        fail(file, line_of(at, base), "range \"" + date + "\" ends before it starts");
    }
    if (value.IsDefined()) annotate(entry_day, at, value);
    entry.days.push_back(std::move(entry_day));
  };
  for (const auto& item : days) {
    if (item.IsScalar()) {
      add(item, item.Scalar(), YAML::Node(YAML::NodeType::Undefined));
    } else if (item.IsMap()) {
      for (const auto& kv : item) {
        if (!kv.first.IsScalar()) fail(file, line_of(kv.first, base), "a date must be text");
        add(kv.first, kv.first.Scalar(), kv.second);
      }
    } else {
      fail(file, line_of(item, base), "a day must be a date or \"date: value\"");
    }
  }
  return entry;
}

std::vector<Entry> load_markdown(const fs::path& file, const std::optional<std::string>& language) {
  std::ifstream in;
  std::error_code ec;
  if (fs::is_regular_file(file, ec)) in.open(file);
  if (!in.is_open()) throw ConfigFileError("cannot read " + file.string());

  std::string line, header;
  const bool has_line = static_cast<bool>(std::getline(in, line));
  if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);  // a byte order mark
  if (!has_line || !is_fence(line))
    fail(file, 1, "the file must start with a header between two lines of ---");
  bool closed = false;
  while (std::getline(in, line)) {
    if (is_fence(line)) {
      closed = true;
      break;
    }
    header += line + "\n";
  }
  if (!closed) fail(file, 1, "the header is not closed by a line of ---");
  std::stringstream body;
  body << in.rdbuf();

  YAML::Node root;
  try {
    root = YAML::Load(header);
  } catch (const YAML::Exception& e) {
    fail(file, e.mark.is_null() ? 1 : e.mark.line + 2, "YAML syntax error: " + e.msg);
  }
  Entry entry = parse_entry(file, root, 2, language);
  entry.description = trim_lines(body.str());
  return {entry};
}

std::vector<Entry> load_yaml(const fs::path& file, const std::optional<std::string>& language) {
  std::vector<YAML::Node> documents;
  std::error_code ec;
  try {
    if (!fs::is_regular_file(file, ec)) throw YAML::BadFile(file.string());
    documents = YAML::LoadAllFromFile(file.string());
  } catch (const YAML::BadFile&) {
    throw ConfigFileError("cannot read " + file.string());
  } catch (const YAML::Exception& e) {
    fail(file, e.mark.is_null() ? 1 : e.mark.line + 1, "YAML syntax error: " + e.msg);
  }
  std::vector<Entry> entries;
  for (const auto& document : documents)
    if (!document.IsNull()) entries.push_back(parse_entry(file, document, 1, language));  // empty: a trailing ---
  return entries;
}

}  // namespace

std::vector<Entry> load_entry_file(const fs::path& file, const std::optional<std::string>& language) {
  if (file.extension() == ".yaml") return load_yaml(file, language);
  std::error_code ec;
  if (file.extension() != ".md" && fs::is_regular_file(file, ec)) fail(file, 1, "an entry file must be a .md or a .yaml file");
  return load_markdown(file, language);
}

bool matches(const Entry& entry, const EntryFilter& filter) {
  for (const auto& [key, values] : filter) {
    const auto field = entry.fields.find(key);
    if (field == entry.fields.end()) return false;
    auto accepted = [&](const nlohmann::json& value) {
      return value.is_string() && std::find(values.begin(), values.end(), value.get<std::string>()) != values.end();
    };
    const bool found = field->is_array() ? std::any_of(field->begin(), field->end(), accepted) : accepted(*field);
    if (!found) return false;
  }
  return true;
}

std::vector<Entry> load_entries(const fs::path& dir, const std::optional<std::string>& language) {
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) throw ConfigFileError("cannot read directory " + dir.string());
  std::vector<fs::path> files;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const auto extension = it->path().extension();
    if ((extension == ".md" || extension == ".yaml") && it->is_regular_file(ec)) files.push_back(it->path());
  }
  if (ec) throw ConfigFileError("cannot read directory " + dir.string());
  std::sort(files.begin(), files.end());
  return load_entry_paths(files, language);
}

std::vector<Entry> load_entry_paths(const std::vector<fs::path>& paths, const std::optional<std::string>& language) {
  std::vector<Entry> entries;
  std::error_code ec;
  for (const auto& path : paths) {
    if (fs::is_directory(path, ec)) {
      for (auto& entry : load_entries(path, language)) entries.push_back(std::move(entry));
      continue;
    }
    for (auto& entry : load_entry_file(path, language))  // also an entry of another language has to be valid
      if (!language || entry.lang.empty() || entry.lang == *language) entries.push_back(std::move(entry));
  }
  return entries;
}

}  // namespace bcal
