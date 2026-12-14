#pragma once
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "entry.h"

namespace YAML {
class Node;
}

namespace bcal {

class ConfigError : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

class ConfigFileError : public ConfigError {
  using ConfigError::ConfigError;
};

// A YAML node as JSON: lists and maps stay lists and maps, null is null, scalars are text (`1` is "1"), or
// with `typed` bool, number or text. Throws a YAML exception for a map with a key that is not text.
nlohmann::json yaml_to_json(const YAML::Node& node, bool typed = false);

YAML::Node load_yaml_file(const std::filesystem::path& file, const char* kind);
std::string location(const std::filesystem::path& file, const YAML::Node& node);

// One output of a project file: the backend, the template to render its data with, and the name
// of the file.
struct OutputSpec {
  std::string backend;
  EntryFilter filter;               // the entries of the output, all of them if empty
  std::string template_file;        // a name in a template_dir
  std::optional<std::string> file;  // relative to the output directory, default: the template's name
  std::string line_mode = "preserve";  // preserve, crlf or lf
  std::string postprocess;             // a shell command to run after the file is written, `{file}` and `{dir}` are its path and directory
  std::string sort = "entries";        // the order of the files of a files backend: entries or date
};

class ByzantineCalConfig {
 public:
  explicit ByzantineCalConfig(const std::filesystem::path& file);

  const std::filesystem::path& file() const { return file_; }

  const std::vector<std::filesystem::path>& template_dirs() const {
    return template_dirs_;
  }

  const std::optional<std::string>& language() const { return language_; }

  // Files and directories with entries, in the order of the file.
  const std::vector<std::filesystem::path>& entry_paths() const { return entry_paths_; }

  const std::vector<OutputSpec>& outputs() const { return outputs_; }

  // A shell command to run once after all outputs are written, empty without one.
  const std::string& postprocess() const { return postprocess_; }

  // The values of the file as they are written in it (names are not resolved): the variable `cfg` of the templates.
  const nlohmann::json& cfg() const { return cfg_; }

  std::filesystem::path find_language_file(const std::string& language) const;

  std::filesystem::path find_template(const std::string& name) const;

 private:
  std::filesystem::path file_;
  std::vector<std::filesystem::path> entry_paths_;
  std::vector<OutputSpec> outputs_;
  std::vector<std::filesystem::path> template_dirs_;
  std::vector<std::filesystem::path> lang_dirs_;
  std::optional<std::string> language_;
  std::string postprocess_;
  nlohmann::json cfg_ = nlohmann::json::object();
};

}  // namespace bcal
