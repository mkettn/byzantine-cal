#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>
#include <sys/wait.h>

#include <docopt/docopt.h>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>

#include "backend.h"
#include "byzantine_cal_config.h"
#include "entry.h"
#include "language.h"
#include "pascha.h"
#include "template_backend.h"

static bool parse_int(const std::string& text, int& out) {
  auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), out);
  return ec == std::errc() && ptr == text.data() + text.size();
}

// Runs a shell command in the project directory, with `{file}` and `{dir}` replaced by
// absolute paths, quoted for the shell. 0 if it succeeded, else 1.
static int run_command(std::string command, const std::filesystem::path& project, const std::filesystem::path& file,
                       const std::filesystem::path& dir) {
  namespace fs = std::filesystem;
  // One pass, so that a path that contains `{dir}` is not expanded again.
  const auto absolute = [](const std::filesystem::path& path) { return bcal::escape_sh(fs::absolute(path).lexically_normal().string()); };
  std::string expanded;
  for (std::size_t at = 0; at < command.size();) {
    if (command.compare(at, 6, "{file}") == 0) expanded += absolute(file), at += 6;
    else if (command.compare(at, 5, "{dir}") == 0) expanded += absolute(dir), at += 5;
    else expanded += command[at++];
  }
  command = expanded;
  spdlog::info("running {}", command);
  const int result = std::system(("cd " + bcal::escape_sh(fs::absolute(project).parent_path().string()) + " && " + command).c_str());
  if (result == 0) return 0;
  spdlog::error("the command for {} failed (status {})", file.string(), WIFEXITED(result) ? WEXITSTATUS(result) : result);
  return 1;
}

static const char USAGE[] = R"(byzantine-cal - check the entries of a project and generate the outputs of a year.

The project file names the entries (saints, events, fasting rules) and the outputs to generate.
Dates in the entries are written DD.MM (e.g. 25.12), ranges as DD.MM..DD.MM,
and Pascha-relative days as p, p+39, p-7w, p-7w<wed. Offsets and weekdays work on fixed dates too: 03.10+1w>sun.

Usage:
  byzantine-cal [options] [-D <define>]... <project_file>

Options:
  -v --verbose  Show debug output.
  -q --quiet    Only show errors.
  -y <year>, --year=<year>
                Generate the outputs of this year. Without it the project file
                and its entries are only checked.
  --old         Old (Julian) calendar: shift all fixed (DD.MM) dates by
                13 days, e.g. 25.12 becomes 7 January. Pascha dates and
                dates with ! (03.10!) are not shifted. Needs --year.
  -r <range>, --range=<range>
                Only the days of this range get entries: a date, or two dates
                start..end written as in the entries, e.g. 01.12..07.12 or
                p-7..p. The dates are Gregorian, not shifted by --old.
                Needs --year.
  -o <dir>, --output-dir=<dir>
                Directory of the generated files.
                Default: the current directory. Needs --year.
  -l <language>, --lang=<language>
                Language of month and weekday names and of the entries: the
                name of a language file in a lang_dir of the project file,
                e.g. de_DE. Overrides the language option. Needs --year.
  -D <define>   Define a constant for the templates, NAME=value: {{ NAME }} is the
                value (a number if it looks like one). Can be repeated. Needs --year.
  --allow-run   Run the commands of the postprocess option of the outputs, after their
                files are written. Without it they are skipped. Needs --year.
  -h --help     Show this help.
  --version     Show version.

Exit status: 0 = valid, 1 = invalid or a command failed, 2 = a file could not be
read or written, 3 = wrong command line.
)";

int main(int argc, char** argv) {
  spdlog::set_default_logger(spdlog::stderr_color_mt("bcal"));
  std::map<std::string, docopt::value> args;
  try {
    args = docopt::docopt_parse(USAGE, {argv + 1, argv + argc}, true, true);
  } catch (const docopt::DocoptExitHelp&) {
    std::puts(USAGE);
    return 0;
  } catch (const docopt::DocoptExitVersion&) {
    std::puts("byzantine-cal " BCAL_VERSION);
    return 0;
  } catch (const docopt::DocoptArgumentError& e) {
    spdlog::error("{}", e.what());
    std::fputs(USAGE, stderr);
    return 3;
  } catch (const docopt::DocoptLanguageError& e) {
    spdlog::error("{}", e.what());
    return 3;
  }

  if (args["--verbose"].asBool() && args["--quiet"].asBool()) {
    spdlog::error("-v and -q cannot be used together");
    return 3;
  }
  if (args["--verbose"].asBool())
    spdlog::set_level(spdlog::level::debug);
  else if (args["--quiet"].asBool())
    spdlog::set_level(spdlog::level::err);

  int year = 0;
  const bool generate = static_cast<bool>(args["--year"]);
  const bool only_with_year = args["--old"].asBool() || args["--output-dir"] || args["--lang"] || args["--range"] ||
                              args["--allow-run"].asBool() || !args["-D"].asStringList().empty();
  if (generate ? !parse_int(args["--year"].asString(), year) || year < bcal::kMinYear || year > bcal::kMaxYear
               : only_with_year) {
    spdlog::error(generate ? "year must be a whole number in 1..9999"
                           : "--old, --range, --output-dir, --lang, -D and --allow-run need --year");
    return 3;
  }
  std::optional<bcal::DayRange> range;
  if (args["--range"]) {
    auto parsed = bcal::parse_day_range(args["--range"].asString());
    if (!parsed.range) {
      spdlog::error("--range: {}", parsed.error);
      return 3;
    }
    range = parsed.range;
  }
  nlohmann::json constants = nlohmann::json::object();
  {
    static const std::regex name_syntax("[A-Za-z_][A-Za-z0-9_]*");
    for (const auto& define : args["-D"].asStringList()) {
      const auto equals = define.find('=');
      const auto name = define.substr(0, equals);
      if (equals == std::string::npos || !std::regex_match(name, name_syntax)) {
        spdlog::error("-D {}: use NAME=value, with a name of letters, digits and _ that does not start with a digit", define);
        return 3;
      }
      if (constants.contains(name)) {
        spdlog::error("-D {}: the name is set twice", name);
        return 3;
      }
      constants[name] = bcal::typed_scalar(define.substr(equals + 1));
    }
  }
  const int offset_days = args["--old"].asBool() ? bcal::kJulianGregorianOffsetDays : 0;

  namespace fs = std::filesystem;
  const fs::path project = args["<project_file>"].asString();
  struct Written {
    fs::path file;
    std::string text, postprocess;
  };
  std::vector<Written> files;  // what to write, and where
  try {
    spdlog::debug("reading {}", project.string());
    const bcal::ByzantineCalConfig config(project);
    if (config.entry_paths().empty()) spdlog::warn("{}: no entries", project.string());

    // The language, for the names of months and weekdays and to select the entries.
    std::optional<std::string> name;
    const auto find = [&](const std::string& l) { return config.find_language_file(l); };
    std::optional<bcal::Language> language;
    bcal::Languages languages;   // with the fallbacks, to select the texts of the entries
    if (generate) {
      name = args["--lang"] ? std::optional<std::string>(args["--lang"].asString()) : config.language();
      if (!name)
        throw bcal::ConfigError(project.string() + ": no language: set language: in the project file or use --lang");
      spdlog::debug("language {}", *name);
      language.emplace(find(*name), find);
      languages.push_back(*name);
      languages.insert(languages.end(), language->fallbacks().begin(), language->fallbacks().end());
    }
    const auto entries = bcal::load_entry_paths(config.entry_paths(), languages);
    spdlog::info("{}: OK ({} entries)", project.string(), entries.size());

    // The outputs: the backend and the template are known, and no two are written to the same file.
    // Checking only, the year and the language are not known and replaced by something.
    const std::string lang = name.value_or("lang");
    std::set<fs::path> seen;
    struct Planned {
      const bcal::Backend* backend;
      const bcal::OutputSpec* spec;
      fs::path template_path, file;
    };
    std::vector<Planned> outputs;
    for (const auto& output : config.outputs()) {
      const auto& backend = bcal::find_backend(output.backend);
      const auto template_path = config.find_template(output.template_file);
      const auto path = bcal::output_path(output.file, output.template_file, generate ? year : 2000, lang);
      const bool varies = !generate && output.file && output.file->find('$') != std::string::npos;  // by year or language
      if (!varies && !seen.insert(path).second)
        throw bcal::ConfigError(project.string() + ": two outputs are written to " + path.string());
      outputs.push_back({&backend, &output, template_path, path});
    }
    if (!generate) return 0;
    if (outputs.empty()) throw bcal::ConfigError(project.string() + ": no outputs to generate");

    const auto find_template = [&config](const std::string& n) { return config.find_template(n); };
    bcal::GenerateContext context{project.parent_path(), find_template, config.cfg(), false, constants};
    const fs::path directory = args["--output-dir"] ? fs::path(args["--output-dir"].asString()) : fs::path(".");
    for (const auto& output : outputs) {
      bcal::YearCalendar calendar(year, offset_days);  // with the entries of the filter, in the range
      if (range) calendar.limit_to(*range);
      for (const auto& entry : entries)
        if (bcal::matches(entry, output.spec->filter)) calendar.add_entry(entry);
      context.sort_by_date = output.spec->sort == "date";
      const auto text =
          bcal::generate(*output.backend, bcal::read_template(output.template_path), calendar, *language, context);
      files.push_back({directory / output.file, bcal::apply_line_mode(text, output.spec->line_mode), output.spec->postprocess});
    }
  } catch (const bcal::ConfigFileError& e) {
    spdlog::error("{}", e.what());
    return 2;
  } catch (const bcal::TemplateFileError& e) {
    spdlog::error("{}", e.what());
    return 2;
  } catch (const bcal::TemplateError& e) {
    spdlog::error("template error: {}", e.what());
    return 1;
  } catch (const std::exception& e) {
    spdlog::error("{}", e.what());
    return 1;
  }

  // Any failure to write is an error, also one that only shows when closing the file. The command of an
  // output runs in the project directory, after its file is written.
  int status = 0;
  for (const auto& [file, text, postprocess] : files) {
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary);
    out << text;
    out.close();
    if (out.fail()) {
      spdlog::error("cannot write {}", file.string());
      status = 2;
      continue;
    }
    spdlog::info("wrote {}", file.string());
    if (postprocess.empty()) continue;
    if (!args["--allow-run"].asBool()) {
      spdlog::warn("not running the command for {}: use --allow-run", file.string());
      continue;
    }
    if (run_command(postprocess, project, file, file.parent_path()) != 0 && status == 0) status = 1;
  }
  return status;
}
