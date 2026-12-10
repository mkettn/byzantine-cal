#include "byzantine_cal_config.h"

#include <yaml-cpp/yaml.h>

#include <regex>


namespace bcal {

namespace fs = std::filesystem;

nlohmann::json yaml_to_json(const YAML::Node& n, bool typed) {
  if (n.IsSequence()) {
    auto array = nlohmann::json::array();
    for (const auto& item : n) array.push_back(yaml_to_json(item, typed));
    return array;
  }
  if (n.IsMap()) {
    auto object = nlohmann::json::object();
    for (const auto& kv : n) object[kv.first.as<std::string>()] = yaml_to_json(kv.second, typed);
    return object;
  }
  if (n.IsNull()) return nullptr;
  if (typed && n.Tag() == "?") {   // a plain scalar: only true/false, decimal integers and decimals are not text
    static const std::regex integer("0|-?[1-9][0-9]{0,17}"), decimal("-?(0|[1-9][0-9]{0,15})\\.[0-9]{1,15}");
    const auto& text = n.Scalar();
    if (text == "true" || text == "false") return text == "true";
    if (std::regex_match(text, integer)) return std::stoll(text);
    if (std::regex_match(text, decimal)) return std::stod(text);
  }
  return n.Scalar();
}

YAML::Node load_yaml_file(const fs::path& file, const char* kind) {
  std::vector<YAML::Node> documents;
  try {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) throw YAML::BadFile(file.string());
    documents = YAML::LoadAllFromFile(file.string());
  } catch (const YAML::BadFile&) {
    throw ConfigFileError(std::string("cannot read ") + kind + " " + file.string());
  } catch (const YAML::Exception& e) {
    throw ConfigError(file.string() + ":" + std::to_string(e.mark.line + 1) +
                      ": YAML syntax error: " + e.msg);
  }
  if (documents.size() > 1)
    throw ConfigError(file.string() + ": the " + kind + " must be a single YAML document");
  return documents.empty() ? YAML::Node() : documents[0];
}

std::string location(const fs::path& file, const YAML::Node& node) {
  const auto line = node.IsDefined() && !node.Mark().is_null() ? node.Mark().line + 1 : 0;
  return file.string() + (line > 0 ? ":" + std::to_string(line) : "") + ": ";
}

ByzantineCalConfig::ByzantineCalConfig(const fs::path& file) : file_(file) {
  const YAML::Node root = load_yaml_file(file, "configuration file");
  if (root.IsNull()) return;  // an empty file: no options
  if (!root.IsMap())
    throw ConfigError(location(file, root) + "the configuration must be a map of options");

  auto dirs_of = [&](const YAML::Node& list, const char* option, const char* what = "directories", const char* each = "directory") {
    if (!list.IsSequence())
      throw ConfigError(location(file, list) + option + " must be a list of " + what);
    std::vector<fs::path> dirs;
    for (const auto& item : list) {
      if (!item.IsScalar() || item.Scalar().empty())
        throw ConfigError(location(file, item) + "the items of " + option + " must be " + each + " names");
      const fs::path dir = item.Scalar();
      dirs.push_back(dir.is_absolute() ? dir : (file.parent_path() / dir).lexically_normal());
    }
    return dirs;
  };

  try {
    cfg_ = yaml_to_json(root, true);
  } catch (const YAML::Exception&) {
    throw ConfigError(file.string() + ": the names of the maps must be text");
  }

  std::vector<std::string> seen;
  for (const auto& option : root) {
    const std::string name = option.first.IsScalar() ? option.first.Scalar() : "";
    if (name != "template_dir" && name != "lang_dir" && name != "language" && name != "entries" &&
        name != "outputs" && name != "vars")
      throw ConfigError(location(file, option.first) + "unknown option" +
                        (option.first.IsScalar() ? " \"" + name + "\"" : ""));
    for (const auto& earlier : seen)
      if (earlier == name) throw ConfigError(location(file, option.first) + name + " is set twice");
    seen.push_back(name);

    if (name == "vars") {
      if (!option.second.IsMap())
        throw ConfigError(location(file, option.second) + "vars must be a map of values for the templates");
    } else if (name == "template_dir") {
      template_dirs_ = dirs_of(option.second, "template_dir");
    } else if (name == "lang_dir") {
      lang_dirs_ = dirs_of(option.second, "lang_dir");
    } else if (name == "entries") {
      entry_paths_ = dirs_of(option.second, "entries", "files and directories", "file or directory");
    } else if (name == "outputs") {
      if (!option.second.IsSequence())
        throw ConfigError(location(file, option.second) + "outputs must be a list of {backend, template, ...}");
      for (const auto& item : option.second) {
        if (!item.IsMap())
          throw ConfigError(location(file, item) + "an output must be a map with a backend and a template");
        OutputSpec output;
        for (const auto& kv : item) {
          const std::string key = kv.first.IsScalar() ? kv.first.Scalar() : "";
          if (key != "backend" && key != "template" && key != "file" && key != "line_mode" && key != "sort" && key != "postprocess" && key != "cleanup" && key != "filter")
            throw ConfigError(location(file, kv.first) + "unknown key of an output" +
                              (kv.first.IsScalar() ? " \"" + key + "\"" : ""));
          if (key == "filter") {
            if (!kv.second.IsMap())
              throw ConfigError(location(file, kv.second) + "filter of an output must be a map of fields and values");
            for (const auto& field : kv.second) {
              if (!field.first.IsScalar() || field.first.Scalar().empty())
                throw ConfigError(location(file, field.first) + "the fields of a filter must be names");
              std::vector<std::string> values;
              const YAML::Node list = field.second.IsSequence() ? field.second : YAML::Node(YAML::NodeType::Sequence);
              if (!field.second.IsSequence()) {
                if (!field.second.IsScalar()) throw ConfigError(location(file, field.second) + "a filter value must be text or a list of texts");
                values.push_back(field.second.Scalar());
              }
              for (const auto& item : list) {
                if (!item.IsScalar()) throw ConfigError(location(file, item) + "a filter value must be text or a list of texts");
                values.push_back(item.Scalar());
              }
              if (values.empty())
                throw ConfigError(location(file, field.second) + "the filter for " + field.first.Scalar() + " has no value");
              output.filter[field.first.Scalar()] = std::move(values);
            }
            continue;
          }
          if (!kv.second.IsScalar() || kv.second.Scalar().empty())
            throw ConfigError(location(file, kv.second) + key + " of an output must be non-empty text");
          const std::string& value = kv.second.Scalar();
          if (key == "backend") {
            output.backend = value;
          } else if (key == "template") {
            output.template_file = value;
          } else if (key == "file") {
            output.file = value;
          } else if (key == "line_mode") {
            if (value != "preserve" && value != "crlf" && value != "lf")
              throw ConfigError(location(file, kv.second) + "line_mode must be preserve, crlf or lf");
            output.line_mode = value;
          } else if (key == "postprocess") {
            output.postprocess = value;
          } else if (key == "cleanup") {
            if (value != "true" && value != "false") throw ConfigError(location(file, kv.second) + "cleanup must be true or false");
            output.cleanup = value == "true";
          } else if (key == "sort") {
            if (value != "entries" && value != "date")
              throw ConfigError(location(file, kv.second) + "sort must be entries or date");
            output.sort = value;
          }
        }
        if (output.backend.empty() || output.template_file.empty())
          throw ConfigError(location(file, item) + "an output needs a backend and a template");
        if (output.cleanup && output.postprocess.empty())
          throw ConfigError(location(file, item) + "cleanup needs a postprocess command");
        if (output.sort == "date" && output.backend != "files")
          throw ConfigError(location(file, item) + "sort: date is for the files backend");
        outputs_.push_back(std::move(output));
      }
    } else {
      if (!option.second.IsScalar())
        throw ConfigError(location(file, option.second) + "language must be the name of a language file");
      language_ = option.second.Scalar();
    }
  }
}

fs::path ByzantineCalConfig::find_template(const std::string& name) const {
  for (const auto& dir : template_dirs_)
    if (fs::is_regular_file(dir / name)) return dir / name;
  std::string dirs;
  for (const auto& dir : template_dirs_) dirs += (dirs.empty() ? "" : ", ") + dir.string();
  throw ConfigFileError("cannot find the template " + name + " in the template_dir of " +
                        file_.string() + (dirs.empty() ? " (it lists no directory)" : " (" + dirs + ")"));
}

fs::path ByzantineCalConfig::find_language_file(const std::string& language) const {
  for (const auto& dir : lang_dirs_)
    if (fs::is_regular_file(dir / (language + ".yaml"))) return dir / (language + ".yaml");
  std::string dirs;
  for (const auto& dir : lang_dirs_) dirs += (dirs.empty() ? "" : ", ") + dir.string();
  throw ConfigFileError("cannot find the language file " + language + ".yaml in the lang_dir of " +
                        file_.string() + (dirs.empty() ? ": it lists no directory" : " (" + dirs + ")"));
}

}  // namespace bcal
