#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "day.h"

namespace bcal {

struct EntryDay {
  Day day;                 // the first day
  std::string title;       // empty without one
  std::optional<Day> end;  // the last day of a range
  Weekdays apply_to = all_weekdays();  // the weekdays of the range the entry is on
  nlohmann::json data = nlohmann::json::object();  // the other annotations, without a value of their own
  std::map<std::string, int> fixed;  // the keys of `data` that were written with a `!` suffix, and their line
};

struct Entry {
  std::string name;
  std::string type;         // for example saint or event, empty without one
  std::string lang;         // the language of the entry, empty without one
  std::vector<EntryDay> days;
  nlohmann::json fields = nlohmann::json::object();  // all fields of the header but the days
  std::filesystem::path file;
};

// Field name -> the values that are accepted.
using EntryFilter = std::map<std::string, std::vector<std::string>>;

// Whether every field of the filter is in the header of the entry with one of its values. A field
// that is a list matches if one of its items does. An empty filter matches every entry.
bool matches(const Entry& entry, const EntryFilter& filter);

// The text of an entry file: for a .md file without the header (between two lines of `---`) and without
// blank lines around it. The text of any other file is returned as it is.
// std::invalid_argument for a .md file whose header is not closed.
std::string entry_body(const std::filesystem::path& file, const std::string& text);

// The entries of a file: a .md file has one entry, a .yaml file one for each YAML document. With a
// language, the key `<field>.<language>` replaces `<field>`.
// Throws std::invalid_argument, with the line, for an invalid file and ConfigFileError if it
// cannot be read.
std::vector<Entry> load_entry_file(const std::filesystem::path& file,
                                   const std::optional<std::string>& language = std::nullopt);

// The entries of files and directories (see load_entries), in the order of the list. A file is
// read as load_entry_file does, and the entries of another language are left out as well.
std::vector<Entry> load_entry_paths(const std::vector<std::filesystem::path>& paths,
                                    const std::optional<std::string>& language = std::nullopt);

// The entries of all *.md and *.yaml files of the directory, sorted by file name.
// ConfigFileError if it cannot be read. With a language, the entries with another lang: are
// left out.
std::vector<Entry> load_entries(const std::filesystem::path& dir,
                                const std::optional<std::string>& language = std::nullopt);

}  // namespace bcal
