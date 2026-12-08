#pragma once
#include <filesystem>
#include <functional>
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

// The text as one word of a shell script: in single quotes, a quote in it as '\''.
std::string escape_sh(const std::string& text);

// Folds the lines that are longer than `octets`: the rest goes on the next line, after a space
// (as RFC 5545 does for iCalendar). The line ends stay as they are (LF, CRLF or CR).
std::string fold_lines(const std::string& text, size_t octets);

// The line ends of a text: preserve leaves it as it is, crlf and lf make all line ends that (a lone CR is a line end too).
// An unknown mode is a std::invalid_argument.
std::string apply_line_mode(const std::string& text, const std::string& mode);

// The text of an entry file without its header: a `.md` file starts with a header between two lines of `---`,
// which is left out together with the blank lines after it. Other files are read as they are.
// TemplateFileError if it cannot be read.
std::string read_entry_body(const std::filesystem::path& file);

// The text of a template file. TemplateFileError if it cannot be read.
std::string read_template(const std::filesystem::path& file);

// The file of a template by its name, for example in the template_dir of a project.
using TemplateFinder = std::function<std::filesystem::path(const std::string& name)>;

// Renders the text of a template with the model. TemplateError if the template is invalid or fails.
// `{% include "name" %}` reads the file that `find_include` gives for the name (no absolute name, no `..`);
// without it inja looks relative to the current directory.
std::string render_template(const nlohmann::json& model, const std::string& template_text,
                            const TemplateFinder& find_include = nullptr);

}  // namespace bcal
