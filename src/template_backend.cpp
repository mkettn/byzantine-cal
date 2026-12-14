#include "template_backend.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string_view>

#include <inja/inja.hpp>

#include "entry.h"

#include "byzantine_cal_config.h"

namespace bcal {

std::string escape_markdown(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '\r') continue;
    if (c == '\n') {
      out += "<br>";
      continue;
    }
    if (std::string_view("\\`*_{}[]()<>#+-.!|~&").find(c) != std::string_view::npos)
      out += '\\';
    out += c;
  }
  return out;
}

std::string escape_html(const std::string& text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
      case '\r': break;
      case '\n': out += "<br>"; break;
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

std::string escape_sh(const std::string& text) {
  std::string out = "'";
  for (char c : text) out += c == '\'' ? std::string("'\\''") : std::string(1, c);
  return out + "'";
}

std::string escape_ics(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '\r') continue;
    if (c == '\n') {
      out += "\\n";
      continue;
    }
    if (c == '\\' || c == ';' || c == ',') out += '\\';
    out += c;
  }
  return out;
}

std::string fold_lines(const std::string& text, size_t octets) {
  std::string out, eol = "\n";  // the end of the line, used when it is folded; of the last one if it has none
  size_t pos = 0;
  while (pos < text.size()) {
    const size_t end = text.find_first_of("\r\n", pos);
    const size_t stop = end == std::string::npos ? text.size() : end;
    if (end != std::string::npos) eol = text.compare(end, 2, "\r\n") == 0 ? "\r\n" : std::string(1, text[end]);
    size_t start = pos, limit = octets;
    while (stop - start > limit) {
      size_t cut = start + limit;
      size_t back = cut;  // do not cut inside a UTF-8 character
      while (back > start && (static_cast<unsigned char>(text[back]) & 0xC0) == 0x80) --back;
      if (back > start) cut = back;  // invalid UTF-8: cut anyway
      out.append(text, start, cut - start).append(eol).append(" ");
      start = cut;
      limit = octets - 1;  // the leading space counts
    }
    out.append(text, start, stop - start);
    pos = stop;
    if (end != std::string::npos) {
      out += eol;
      pos = end + eol.size();
    }
  }
  return out;
}

std::string apply_line_mode(const std::string& text, const std::string& mode) {
  if (mode == "preserve") return text;
  const std::string eol = mode == "crlf" ? "\r\n" : mode == "lf" ? "\n" : throw std::invalid_argument("unknown line mode " + mode);
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r' || text[i] == '\n') {
      if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
      out += eol;
    } else {
      out += text[i];
    }
  }
  return out;
}

namespace {
std::string read_text(const std::filesystem::path& file, const char* kind) {
  std::ifstream in(file);
  if (!in || !std::filesystem::is_regular_file(file))
    throw TemplateFileError(std::string("cannot read ") + kind + " " + file.string());
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}
}  // namespace

std::string render_template(const nlohmann::json& model, const std::string& template_text,
                            const TemplateFinder& find_include) {
  try {
    inja::Environment env;
    env.set_line_statement("%%");  // inja's default "##" is a Markdown heading
    env.set_trim_blocks(true);
    env.set_lstrip_blocks(true);
    std::set<std::string> including;   // to stop an include of itself
    if (find_include) {
      env.set_search_included_templates_in_files(false);
      env.set_include_callback([&](const std::string&, const std::string& name) {
        const std::filesystem::path path(name);
        if (path.is_absolute() || std::any_of(path.begin(), path.end(), [](const auto& part) { return part == ".."; }))
          throw TemplateError("include \"" + name + "\" must be a name in a template_dir: no absolute path and no ..");
        if (!including.insert(name).second) throw TemplateError("include \"" + name + "\" includes itself");
        try {
          auto included = env.parse(read_template(find_include(name)));
          including.erase(name);
          return included;
        } catch (const ConfigFileError&) {   // a file that is not found or cannot be read keeps its kind
          throw;
        } catch (const TemplateFileError&) {
          throw;
        } catch (const std::exception& e) {
          throw TemplateError("in include \"" + name + "\": " + e.what());
        }
      });
    }
    env.add_callback("escape_markdown", 1, [](inja::Arguments& args) {
      return escape_markdown(args.at(0)->get<std::string>());
    });
    env.add_callback("escape_html", 1, [](inja::Arguments& args) {
      return escape_html(args.at(0)->get<std::string>());
    });
    env.add_callback("fold", 2, [](inja::Arguments& args) {
      const int octets = args.at(1)->get<int>();
      if (octets < 2) throw std::invalid_argument("fold: the line length must be 2 or more");
      return fold_lines(args.at(0)->get<std::string>(), static_cast<size_t>(octets));
    });
    env.add_callback("dump", 1, [](inja::Arguments& args) {   // text as it is, anything else as JSON text
      return args.at(0)->is_string() ? args.at(0)->get<std::string>() : args.at(0)->dump();
    });
    env.add_callback("read_file_content", 1, [](inja::Arguments& args) {
      const std::filesystem::path file = args.at(0)->get<std::string>();
      return entry_body(file, read_text(file, "file"));
    });
    env.add_callback("read_file_content", 2, [](inja::Arguments& args) {   // with the headings moved by a number of levels
      const std::filesystem::path file = args.at(0)->get<std::string>();
      return shift_headings(entry_body(file, read_text(file, "file")), args.at(1)->get<int>());
    });
    env.add_callback("escape_sh", 1, [](inja::Arguments& args) {
      return escape_sh(args.at(0)->get<std::string>());
    });
    env.add_callback("escape_ics", 1, [](inja::Arguments& args) {
      return escape_ics(args.at(0)->get<std::string>());
    });
    env.add_callback("floor", 1, [](inja::Arguments& args) {   // the integer below a number: floor(7 / 2) is 3
      if (args.at(0)->is_number_integer()) return args.at(0)->get<long long>();
      const double down = std::floor(args.at(0)->get<double>());
      if (!(down >= -9e18 && down <= 9e18)) throw std::invalid_argument("floor: the number is too large");
      return static_cast<long long>(down);
    });
    return env.render(template_text, model);
  } catch (const ConfigFileError&) {   // a missing include, like a missing template
    throw;
  } catch (const TemplateFileError&) {
    throw;
  } catch (const std::exception& e) {
    // Invalid templates (inja::InjaError), JSON errors and anything a template
    // can cause, such as running out of memory with range(99999999999).
    throw TemplateError(e.what());
  }
}

std::string read_template(const std::filesystem::path& file) { return read_text(file, "template"); }

}  // namespace bcal
