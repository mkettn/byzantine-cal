#pragma once
#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "language.h"
#include "template_backend.h"
#include "year_calendar.h"

namespace bcal {

// A backend turns the year calendar into the data of a template. What is generated, in which format,
// is up to the template.
class Backend {
 public:
  virtual ~Backend() = default;

  virtual std::string name() const = 0;
  // `project_dir` is the directory of the project file (empty: the current directory), for paths.
  virtual nlohmann::json model(const YearCalendar& calendar, const Language& language,
                               const std::filesystem::path& project_dir = {}) const = 0;
};

// ConfigError for an unknown name.
const Backend& find_backend(const std::string& name);

// Renders the text of a template with the model of the backend. TemplateError if the template fails.
// `find_include` finds the files of the includes of the template, see render_template().
std::string generate(const Backend& backend, const std::string& template_text, const YearCalendar& calendar,
                     const Language& language, const std::filesystem::path& project_dir = {},
                     const TemplateFinder& find_include = nullptr);

// The name of an output file: $year and $lang are replaced, $$ is a $. ConfigError for another name.
std::string expand_name(const std::string& pattern, int year, const std::string& language);

// The path of an output relative to the output directory: the expanded `file`, or the name of the
// template without a final .inja. ConfigError for a name that is not inside the directory.
std::filesystem::path output_path(const std::optional<std::string>& file, const std::string& template_file,
                                  int year, const std::string& language);

}  // namespace bcal
