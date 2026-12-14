#include "entry.h"

#include <algorithm>
#include <fstream>
#include <iterator>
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

// The fields of a map for the language: a key `<field>.<language>` replaces `<field>`, or adds it. Any
// other key, with a dot or not, is a field as it is. A key that is not text has an empty name.
struct Field {
  std::string name;
  YAML::Node key, value;
};
std::vector<Field> resolve_fields(const YAML::Node& map, const Languages& languages) {
  // The field of a key for a language, empty for any other key. The same in every language: days, lang, apply_to.
  auto field_of = [&](const YAML::Node& key, const std::string& language) -> std::string {
    if (!key.IsScalar()) return "";
    auto text = key.Scalar();
    const bool fixed = !text.empty() && text.back() == '!';   // only the last character counts: `foo.de_DE!` is `foo!` for de_DE
    if (fixed) text.pop_back();
    const auto dot = text.rfind('.');
    if (dot == std::string::npos || text.compare(dot + 1, std::string::npos, language) != 0) return "";
    const auto field = text.substr(0, dot);
    return field == "days" || field == "lang" || field == "apply_to" || field.empty() || field.back() == '!' ? "" : field + (fixed ? "!" : "");
  };
  std::vector<Field> fields;
  for (const auto& kv : map) {
    const bool translation = std::any_of(languages.begin(), languages.end(), [&](const auto& l) { return !field_of(kv.first, l).empty(); });
    if (!translation) fields.push_back({kv.first.IsScalar() ? kv.first.Scalar() : "", kv.first, kv.second});
  }
  for (auto language = languages.rbegin(); language != languages.rend(); ++language) {   // the nearest language last
    for (const auto& kv : map) {
      const auto name = field_of(kv.first, *language);
      if (name.empty()) continue;
      const auto bare = [](const std::string& n) { return n.empty() || n.back() != '!' ? n : n.substr(0, n.size() - 1); };
      const auto same = std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return bare(f.name) == bare(name); });
      if (same != fields.end()) *same = {name, kv.first, kv.second};   // a nearer language also decides on the `!`
      else fields.push_back({name, kv.first, kv.second});
    }
  }
  return fields;
}

Entry parse_entry(const fs::path& file, const YAML::Node& root, int base, const Languages& languages) {
  if (!root.IsMap()) fail(file, line_of(root, base), "an entry must be a map with name and days");

  Entry entry;
  entry.file = file;

  const auto fields = resolve_fields(root, languages);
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
      entry.fields[f.name] = yaml_to_json(f.value);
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
    for (const auto& [key, at_key, item] : resolve_fields(value, languages)) {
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
        // A key that ends with `!` is fixed: no other item replaces it (see the calendar backend).
        const bool fixed = key.size() > 1 && key.back() == '!';
        const auto name = fixed ? key.substr(0, key.size() - 1) : key;
        if (entry_day.data.contains(name))
          fail(file, line_of(at_key, base), "the annotation \"" + name + "\" is set twice (with and without !)");
        try {
          entry_day.data[name] = yaml_to_json(item);
          if (fixed) entry_day.fixed[name] = line_of(at_key, base);
        } catch (const YAML::Exception&) {  // a key that is not text, inside the value
          fail(file, line_of(item, base), "the annotation \"" + key + "\" has a name that is not text");
        }
      }
    }
  };
  auto add = [&](const YAML::Node& at, const std::string& date, const YAML::Node& value) {
    const auto parsed = parse_day_range(date);
    if (!parsed.range) fail(file, line_of(at, base), parsed.error);
    EntryDay entry_day;
    entry_day.day = parsed.range->start;
    entry_day.end = parsed.range->end;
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

}  // namespace

std::string entry_body(const fs::path& file, const std::string& text) {
  if (file.extension() != ".md") return text;
  std::istringstream in(text);
  std::string line;
  const bool has_line = static_cast<bool>(std::getline(in, line));
  if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);  // a byte order mark
  if (!has_line || !is_fence(line)) return text;
  while (std::getline(in, line))
    if (is_fence(line)) return trim_lines(std::string(std::istreambuf_iterator<char>(in), {}));
  fail(file, 1, "the header is not closed by a line of ---");
}

std::string shift_headings(const std::string& text, int levels) {
  std::string out;
  char fence_char = 0;       // of the code fence that is open, 0 outside
  std::size_t fence_size = 0;
  std::size_t at = 0;
  while (at < text.size()) {
    const auto end = std::min(text.find('\n', at), text.size() - 1);
    std::string line = text.substr(at, end + 1 - at);
    at = end + 1;
    const auto start = line.find_first_not_of(' ');
    if (start != std::string::npos && start <= 3) {
      const char c = line[start];
      const auto run = std::min(line.find_first_not_of(c, start), line.size()) - start;   // the characters in a row
      if ((c == '`' || c == '~') && run >= 3) {
        const bool bare = line.find_first_not_of(" \t\r\n", start + run) == std::string::npos;
        if (!fence_char) fence_char = c, fence_size = run;
        else if (c == fence_char && run >= fence_size && bare) fence_char = 0;   // a closing fence has no text after it
      } else if (!fence_char && c == '#' && run <= 6 && (start + run == line.size() || std::string(" \t\r\n").find(line[start + run]) != std::string::npos)) {
        const auto level = std::clamp(static_cast<int>(run) + levels, 1, 6);
        line.replace(start, run, std::string(static_cast<std::size_t>(level), '#'));
      }
    }
    out += line;
  }
  return out;
}

namespace {

std::vector<Entry> load_markdown(const fs::path& file, const Languages& languages) {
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

  YAML::Node root;
  try {
    root = YAML::Load(header);
  } catch (const YAML::Exception& e) {
    fail(file, e.mark.is_null() ? 1 : e.mark.line + 2, "YAML syntax error: " + e.msg);
  }
  Entry entry = parse_entry(file, root, 2, languages);
  return {entry};
}

std::vector<Entry> load_yaml(const fs::path& file, const Languages& languages) {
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
    if (!document.IsNull()) entries.push_back(parse_entry(file, document, 1, languages));  // empty: a trailing ---
  return entries;
}

}  // namespace

std::vector<Entry> load_entry_file(const fs::path& file, const Languages& languages) {
  if (file.extension() == ".yaml") return load_yaml(file, languages);
  std::error_code ec;
  if (file.extension() != ".md" && fs::is_regular_file(file, ec)) fail(file, 1, "an entry file must be a .md or a .yaml file");
  return load_markdown(file, languages);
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

std::vector<Entry> load_entries(const fs::path& dir, const Languages& languages) {
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) throw ConfigFileError("cannot read directory " + dir.string());
  std::vector<fs::path> files;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    const auto extension = it->path().extension();
    if ((extension == ".md" || extension == ".yaml") && it->is_regular_file(ec)) files.push_back(it->path());
  }
  if (ec) throw ConfigFileError("cannot read directory " + dir.string());
  std::sort(files.begin(), files.end());
  return load_entry_paths(files, languages);
}

std::vector<Entry> load_entry_paths(const std::vector<fs::path>& paths, const Languages& languages) {
  std::vector<Entry> entries;
  std::error_code ec;
  for (const auto& path : paths) {
    if (fs::is_directory(path, ec)) {
      for (auto& entry : load_entries(path, languages)) entries.push_back(std::move(entry));
      continue;
    }
    for (auto& entry : load_entry_file(path, languages))  // also an entry of another language has to be valid
      if (languages.empty() || entry.lang.empty() || entry.lang == languages.front()) entries.push_back(std::move(entry));
  }
  return entries;
}

}  // namespace bcal
