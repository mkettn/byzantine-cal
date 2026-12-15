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
  // `sort_by_date` orders the files of the files backend by their first day, the others ignore it.
  virtual nlohmann::json model(const YearCalendar& calendar, const Language& language,
                               const std::filesystem::path& project_dir = {}, bool sort_by_date = false) const = 0;
};

// ConfigError for an unknown name.
const Backend& find_backend(const std::string& name);

// What a template can know besides the data of the backend: the project it belongs to.
struct GenerateContext {
  std::filesystem::path project_dir;        // for the paths of the files, see Backend::model()
  TemplateFinder find_include;              // finds the files of `{% include %}`, see render_template()
  nlohmann::json cfg = nlohmann::json::object();   // the project file, the variable `cfg` of the template
  bool sort_by_date = false;                // see Backend::model()
  nlohmann::json constants = nlohmann::json::object();   // `-D NAME=value`: top-level names of the template
};

// Renders the text of a template with the model of the backend, `cfg` and the constants. ConfigError for a
// constant with the name of other data. TemplateError if the template fails.
std::string generate(const Backend& backend, const std::string& template_text, const YearCalendar& calendar,
                     const Language& language, const GenerateContext& context = {});

// The name of an output file: $year and $lang are replaced, $$ is a $. ConfigError for another name.
std::string expand_name(const std::string& pattern, int year, const std::string& language);

// The path of an output relative to the output directory: the expanded `file`, or the name of the
// template without a final .inja. ConfigError for a name that is not inside the directory.
std::filesystem::path output_path(const std::optional<std::string>& file, const std::string& template_file,
                                  int year, const std::string& language);

}  // namespace bcal
