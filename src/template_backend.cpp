#include "template_backend.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>

#include <inja/inja.hpp>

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
  std::string out;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    size_t start = pos;
    size_t limit = octets;
    const size_t next = end + 1;
    if (end > start && text[end - 1] == '\r') --end;  // CRLF
    while (end - start > limit) {
      size_t cut = start + limit;
      size_t back = cut;  // do not cut inside a UTF-8 character
      while (back > start + 1 && (static_cast<unsigned char>(text[back]) & 0xC0) == 0x80) --back;
      if (back > start + 1) cut = back;  // invalid UTF-8: cut anyway
      out.append(text, start, cut - start).append("\n ");
      start = cut;
      limit = octets - 1;  // the leading space counts
    }
    out.append(text, start, end - start);
    if (next <= text.size()) out += '\n';
    pos = next;
  }
  return out;
}

std::string apply_line_mode(const std::string& text, const std::string& mode) {
  if (mode == "preserve") return text;
  const std::string eol = mode == "cr" ? "\r" : mode == "crlf" ? "\r\n" : mode == "lf" ? "\n" : throw std::invalid_argument("unknown line mode " + mode);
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

std::string render_template(const nlohmann::json& model, const std::string& template_text) {
  try {
    inja::Environment env;
    env.set_line_statement("%%");  // inja's default "##" is a Markdown heading
    env.set_trim_blocks(true);
    env.set_lstrip_blocks(true);
    env.add_callback("escape_markdown", 1, [](inja::Arguments& args) {
      return escape_markdown(args.at(0)->get<std::string>());
    });
    env.add_callback("escape_html", 1, [](inja::Arguments& args) {
      return escape_html(args.at(0)->get<std::string>());
    });
    env.add_callback("escape_ics", 1, [](inja::Arguments& args) {
      return escape_ics(args.at(0)->get<std::string>());
    });
    return env.render(template_text, model);
  } catch (const std::exception& e) {
    // Invalid templates (inja::InjaError), JSON errors and anything a template
    // can cause, such as running out of memory with range(99999999999).
    throw TemplateError(e.what());
  }
}

std::string read_template(const std::filesystem::path& file) {
  std::ifstream in(file);
  if (!in || !std::filesystem::is_regular_file(file))
    throw TemplateFileError("cannot read template " + file.string());
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace bcal
