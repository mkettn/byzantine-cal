#pragma once
#include <filesystem>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

namespace bcal {

class TemplateError : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

class TemplateFileError : public TemplateError {
  using TemplateError::TemplateError;
};

std::string escape_markdown(const std::string& text);

// Escapes & < > " ' and turns newlines into <br>.
std::string escape_html(const std::string& text);

// Escapes a TEXT value of iCalendar (RFC 5545): \ ; , and newlines.
std::string escape_ics(const std::string& text);

// Puts CRLF line ends and folds lines longer than 75 octets (RFC 5545).
std::string fold_ics(const std::string& text);

// The text of a template file. TemplateFileError if it cannot be read.
std::string read_template(const std::filesystem::path& file);

// Renders the text of a template with the model. TemplateError if the template is invalid or fails.
std::string render_template(const nlohmann::json& model, const std::string& template_text);

}  // namespace bcal
