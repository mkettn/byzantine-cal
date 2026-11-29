#pragma once
#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "language.h"
#include "year_calendar.h"

namespace bcal {

// A backend turns the year calendar into the data of a template. What is generated is the format
// of the template `<backend>.<format>.inja`, and a backend supports only some formats.
class Backend {
 public:
  virtual ~Backend() = default;

  virtual std::string name() const = 0;
  virtual bool supports(const std::string& format) const = 0;
  virtual nlohmann::json model(const YearCalendar& calendar, const Language& language) const = 0;
};

// ConfigError for an unknown name.
const Backend& find_backend(const std::string& name);

// The name of the template of a backend and a format, for example fasting.html.inja.
std::string template_name(const Backend& backend, const std::string& format);

// ConfigError if the backend does not support the format.
void require_format(const Backend& backend, const std::string& format);

// Renders the template with the model of the backend. ConfigError if the backend does not support
// the format, TemplateError if the template fails.
std::string generate(const Backend& backend, const std::string& format, const std::string& template_text,
                     const YearCalendar& calendar, const Language& language);

// The name of an output file: $year and $lang are replaced, $$ is a $. ConfigError for another name.
std::string expand_name(const std::string& pattern, int year, const std::string& language);

// The path of an output relative to the output directory: the expanded `file`, or the name of the
// template without .inja. ConfigError for a name that is not inside the directory.
std::filesystem::path output_path(const std::optional<std::string>& file, const std::string& template_file,
                                  int year, const std::string& language);

}  // namespace bcal
