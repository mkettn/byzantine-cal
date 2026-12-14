cmake_minimum_required(VERSION 3.24)
project(byzantine-cal VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Dependencies are provided by cmake/Find<Lib>.cmake (FetchContent based).
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(yaml-cpp REQUIRED)
find_package(spdlog REQUIRED)
find_package(docopt REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(inja REQUIRED)

add_library(bcal STATIC src/day.cpp src/pascha.cpp
            src/year_calendar.cpp src/backend.cpp
            src/template_backend.cpp src/byzantine_cal_config.cpp
            src/language.cpp src/entry.cpp)
target_include_directories(bcal PUBLIC src)
target_link_libraries(bcal PUBLIC yaml-cpp::yaml-cpp spdlog::spdlog
                      nlohmann_json::nlohmann_json pantor::inja)
target_compile_options(bcal PRIVATE -Wall -Wextra -Wpedantic)

set(BCAL_VERSION "v${PROJECT_VERSION}" CACHE STRING "Version shown by --version")
add_executable(byzantine-cal src/main.cpp)
target_link_libraries(byzantine-cal PRIVATE bcal docopt_s)
target_compile_definitions(byzantine-cal PRIVATE BCAL_VERSION="${BCAL_VERSION}")
target_compile_options(byzantine-cal PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS byzantine-cal RUNTIME DESTINATION bin)
install(FILES config/example.yaml DESTINATION share/doc/byzantine-cal)
install(DIRECTORY tpl/ DESTINATION lib/byzantine-cal/tpl)
install(DIRECTORY lang/ DESTINATION lib/byzantine-cal/lang)

include(CTest)
if(BUILD_TESTING)
  add_executable(bcal-tests tests/test_main.cpp)
  target_link_libraries(bcal-tests PRIVATE bcal)
  target_compile_definitions(bcal-tests PRIVATE
                             BCAL_TPL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tpl"
                             BCAL_TEST_TPL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/templates"
                             BCAL_TEST_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/tests/config/bcal.yaml")
  add_test(NAME unit COMMAND bcal-tests)
  set(RUNNER ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_expect.cmake)
  # Arguments separated by "|"; exit code and a regex on the output are checked.
  # An optional last argument is the working directory.
  function(bcal_expect_args name args code regex)
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:byzantine-cal>
                     "-DARGS=${args}" -DCODE=${code} "-DREGEX=${regex}" -P ${RUNNER})
    if(ARGN)
      set_tests_properties(${name} PROPERTIES WORKING_DIRECTORY ${ARGN})
    endif()
  endfunction()

  # The project files of tests/config, with the entries of tests/project. 7 January is a Wednesday
  # and 19 January a Monday in 2026, and with --old the entries on 25.12. and 06.01. are on them.
  set(CFG ${CMAKE_CURRENT_SOURCE_DIR}/tests/config)
  set(PRJ ${CMAKE_CURRENT_SOURCE_DIR}/tests/project)
  set(OUT ${CMAKE_CURRENT_BINARY_DIR}/out)
  # Generates into ${OUT}/<name>. The exit code and a regex on the log are checked, and the regex
  # on a file that was written, when there is one.
  function(bcal_generate name args code regex)
    set(files "")
    if(ARGC GREATER 5)
      set(files "-DOUT_FILE=${OUT}/${name}/${ARGV4}" "-DOUT_REGEX=${ARGV5}")
    endif()
    if(ARGC GREATER 6)
      list(APPEND files "-DOUT_ABSENT=${ARGV6}")
    endif()
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:byzantine-cal> "-DARGS=${args}|-o|${OUT}/${name}"
                     -DCODE=${code} "-DREGEX=${regex}" ${files} -P ${RUNNER})
  endfunction()
  set(OLD "--year=2026|--old")
  bcal_expect_args(check_only "${CFG}/bcal.yaml" 0 "bcal.yaml: OK .5 entries")
  bcal_expect_args(check_invalid_entry "${CFG}/bad-entry.yaml" 1 "bad.yaml:2: invalid date")
  bcal_expect_args(check_missing_entries "${CFG}/missing-entries.yaml" 2 "cannot read")
  bcal_expect_args(project_missing "${CFG}/nope.yaml" 2 "cannot read configuration file")
  bcal_expect_args(project_invalid "${CFG}/invalid.yaml" 1 "invalid.yaml:1: template_dir must be a list")
  bcal_generate(gen_fasting "${OLD}|${CFG}/bcal.yaml" 0 "wrote .*fasting.html" fasting.html
                "<tr><td>2026-01-07</td><td>Wednesday</td><td>no_fish</td><td>Nativity</td></tr>.+<td>2026-02-23</td><td>Monday</td><td>no_meat</td><td>Fasting rules</td>")
  bcal_generate(gen_fasting_md "${OLD}|${CFG}/bcal.yaml" 0 "" fasting.md
                "# 2026.+## January.+\\| Date \\| Weekday \\| Fasting \\| Reason \\|.+\\| 2026-01-07 \\| Wednesday \\| no..fish \\| Nativity \\|.+\\| 2026-02-23 \\| Monday \\| no..meat \\| Fasting rules \\|")
  bcal_generate(gen_fasting_ics "${OLD}|${CFG}/bcal.yaml" 0 "" fasting.ics
                "DTSTART;VALUE=DATE:20260107.+SUMMARY:no_fish.+DESCRIPTION:Nativity.+DTSTART;VALUE=DATE:20260223.+SUMMARY:no_meat")
  bcal_generate(gen_events_html "${OLD}|${CFG}/bcal.yaml" 0 "" events.html
                "<h3>2026-01-19, Monday</h3>.+<h4>Theophany</h4>.+<p>The \\*baptism\\* of the Lord.</p>")
  bcal_generate(gen_events_md "${OLD}|${CFG}/bcal.yaml" 0 "" events.md
                "## January.+### 2026-01-19, Monday.+#### Theophany.+The \\*baptism\\* of the Lord.")
  bcal_generate(gen_calendar "${OLD}|${CFG}/calendar.yaml" 0 "" calendar.txt
                "January.+-,.-,.-,.1,.2,.3,.4,./.5,.6,.7\\*,.+February.+/.23\\*,.24\\*,.25\\*,.26\\*,.27\\*,.28\\*,.-,./.+March.+/.30\\*,.31\\*,.-,.-,.-,.-,.-,./")
  bcal_generate(gen_events_ics "${OLD}|${CFG}/bcal.yaml" 0 "" events-2026.en_US.ics
                "DTSTART;VALUE=DATE:20260119.+SUMMARY:Theophany.+DESCRIPTION:The \\*baptism")
  # The line ends of an output: the template's (preserve), or crlf, lf; and fold() in a template.
  string(ASCII 13 CR)
  # The bytes are checked as hex digits: 0d is CR and 0a is LF, and a pair is a byte.
  function(bcal_bytes name config file present absent)
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:byzantine-cal> "-DARGS=${OLD}|${CFG}/${config}|-o|${OUT}/${name}"
                     -DCODE=0 "-DOUT_FILE=${OUT}/${name}/${file}" "-DOUT_REGEX=" "-DOUT_HEX=${present}" "-DOUT_HEX_ABSENT=${absent}" -P ${RUNNER})
  endfunction()
  bcal_bytes(line_mode_crlf bcal.yaml events-2026.en_US.ics "^(..)*0d0a" "^(..)*([^0].|.[^d])0a")   # no LF without a CR before it
  bcal_bytes(line_mode_lf ics-lf.yaml events.ics "^(..)*0a" "^(..)*0d")
  bcal_bytes(line_mode_preserve preserve.yaml events.txt "^(..)*0a" "^(..)*0d")   # the template has LF
  # fold() in the iCalendar template: a CRLF and a space in the long description, whole characters
  bcal_bytes(fold_crlf ics-long.yaml events.ics "^(..)*0d0a20" "^(..)*([^0].|.[^d])0a")   # no LF without a CR before it
  bcal_generate(fold_text "${OLD}|${CFG}/ics-long.yaml" 0 "" events.ics "DESCRIPTION:This description is much longer than seventy-five octets.. so t${CR}\n he folding of the template")
  bcal_bytes(fold_preserve ics-long-preserve.yaml events.txt "^(..)*0a20" "^(..)*0d")   # the template has LF
  # The filter of an output: nothing is filtered without one, and any field of the header can be used.
  bcal_generate(filter_none "${OLD}|${CFG}/filter-none.yaml" 0 "" events.md "Fasting rules: Nativity.+Theophany.+Nicholas of Myra")
  bcal_generate(filter_type "${OLD}|${CFG}/filter-type.yaml" 0 "" events.md "#### Theophany" "Nicholas|Fasting rules")
  bcal_generate(filter_field "${OLD}|${CFG}/filter-field.yaml" 0 "" events.md "#### Theophany" "Nicholas|Fasting rules|Nikolaus")
  bcal_generate(filter_two_fields "${OLD}|${CFG}/filter-two.yaml" 0 "" events.md "Nicholas ..en" "Theophany|Nikolaus|Fasting rules|Nicholas of Myra")   # an entry without lang is not in it
  bcal_generate(filter_fasting_backend "${OLD}|${CFG}/filter-fasting.yaml" 0 "" fasting.html "<h1>2026</h1>" "<td>2026-01-07</td>")   # no saint has a rule
  bcal_expect_args(filter_invalid "${OLD}|${CFG}/bad-filter.yaml" 1 "filter of an output must be a map of fields and values")
  bcal_generate(gen_not_old "--year=2026|${CFG}/bcal.yaml" 0 "" events.md "### 2026-01-06, Tuesday.+#### Theophany")
  # Languages: the project says en_US, --lang=<name> uses the file <name>.yaml in a lang_dir.
  bcal_generate(lang_english "${OLD}|${CFG}/bcal.yaml" 0 "" events.md "Pascha: 2026-04-12.+## January.+Monday.+Nicholas ..en" "Nikolaus")
  bcal_generate(lang_german "${OLD}|--lang=de_DE|${CFG}/bcal.yaml" 0 "" events.md "Pascha: 2026-04-12.+## Januar.+### 2026-01-19, Montag.+Nikolaus ..de" "Nicholas ..en")
  bcal_generate(lang_german_fasting "${OLD}|--lang=de_DE|${CFG}/bcal.yaml" 0 "" fasting.html "<th>Datum</th><th>Wochentag</th><th>Fasten</th><th>Anlass</th>")
  bcal_generate(lang_german_name "${OLD}|--lang=de_DE|${CFG}/bcal.yaml" 0 "" events-2026.de_DE.ics "SUMMARY:Nikolaus")
  bcal_generate(lang_fallback "${OLD}|--lang=de_AT|${CFG}/bcal.yaml" 0 "" events.md "## J.+nner.+Montag")   # months of de_AT, the rest of de_DE
  bcal_generate(lang_any_name "${OLD}|--lang=foo_BAR|${CFG}/custom.yaml" 0 "" events.md "Paschax:.+## Janx.+Mox")
  bcal_generate(lang_from_project "${OLD}|${CFG}/german.yaml" 0 "" events.md "## Januar.+Montag")
  bcal_generate(lang_option_beats_project "${OLD}|--lang=en_US|${CFG}/german.yaml" 0 "" events.md "## January.+Monday")
  # name.<lang> and title.<lang>: the texts of the language of the run, the dates once.
  bcal_generate(translated_en "${CFG}/translated.yaml|--year=2026" 0 "" events.md "#### Nicholas of Myra: Feast day" "Nikolaus")
  bcal_generate(translated_de "${CFG}/translated.yaml|--year=2026|--lang=de_DE" 0 "" events.md "#### Nikolaus von Myra: Gedenktag" "Nicholas")
  # The files of the entries, for a script: the filter selects them.
  bcal_generate(files_script "${PRJ}/files.yaml|--year=2026" 0 "" files.sh
                "#!/bin/sh.+mkdir -p -- 'site/translated'.+pandoc '/[^']*/nicholas.md' -o 'site/translated/nicholas.html'")
  bcal_generate(files_dotdot "${PRJ}/../project/files.yaml|--year=2026" 0 "" files.sh   # a project path that is not normalized
                "#!/bin/sh.+mkdir -p -- 'site/translated'.+pandoc '/[^']*/nicholas.md' -o 'site/translated/nicholas.html'")
  # The file of an entry is known to the template: a link to the page of the entry.
  bcal_generate(entry_file_link "${PRJ}/links.yaml|--year=2026" 0 "" links.md "\\[Nicholas of Myra\\]\\(translated/nicholas.html\\)")
  # {% include %} is found through template_dir, from any working directory, and can be overridden.
  bcal_generate(include_found "${PRJ}/include.yaml|--year=2026" 0 "" include.md "2026: \\[partial of the project\\]")
  bcal_generate(include_override "${PRJ}/include-override.yaml|--year=2026" 0 "" include.md "2026: \\[partial of the override\\]")
  bcal_expect_args(include_missing "${PRJ}/include-missing.yaml|--year=2026|-o|${OUT}/include_missing" 2 "cannot find the template nope.inc.inja in the template_dir")
  # de_AT falls back to de_DE (language files), so the texts of de_DE are used.
  bcal_generate(lang_text_fallback "${PRJ}/translated.yaml|--year=2026|--lang=de_AT" 0 "" names.md "Nikolaus von Myra: Gedenktag")
  bcal_generate(cfg_variable "${PRJ}/cfg.yaml|--year=2026" 0 "" cfg.md "https://example.org/cal 4 en_US tpl events")
  bcal_expect_args(vars_not_a_map "${PRJ}/bad/vars.yaml|--year=2026|-o|${OUT}/vars_bad" 1 "vars must be a map")
  bcal_generate(files_fields "${PRJ}/files-fields.yaml|--year=2026" 0 "" files-fields.txt "Nicholas of Myra=Feast day=.*Bishop of \\*Myra\\*.*=2026-05-09 Translation of the relics;2026-12-06 Feast day;")
  bcal_generate(files_fields_range "${PRJ}/files-fields.yaml|--year=2026|--range=09.05" 0 "" files-fields.txt "Feast day=.*=2026-05-09 Translation of the relics;")
  bcal_generate(run_executed "${PRJ}/run.yaml|--year=2026|--allow-run" 0 "running" run.sh.ran "MKDIR")
  bcal_generate(run_skipped "${PRJ}/run.yaml|--year=2026" 0 "use --allow-run" run.sh "mkdir")
  bcal_generate(run_fails "${PRJ}/run-fail.yaml|--year=2026|--allow-run" 1 "failed .status 3." run.sh "mkdir")   # the file stays
  bcal_expect_args(run_spaces "${PRJ}/run.yaml|--year=2026|--allow-run|-o|${OUT}/run spaces" 0 "running")
  # {dir} is the directory of the file, and the project postprocess runs once after all outputs.
  bcal_generate(run_dir "${PRJ}/run-dir.yaml|--year=2026|--allow-run" 0 "running" sub/listing.txt "run.sh")
  bcal_generate(run_project "${PRJ}/run-dir.yaml|--year=2026|--allow-run" 0 "running" final.txt "ALL.sh")
  bcal_generate(run_project_marks "${PRJ}/run-mark.yaml|--year=2026|--allow-run" 0 "" run.sh "MARK")
  bcal_generate(run_project_skipped "${PRJ}/run-mark.yaml|--year=2026" 0 "not running the postprocess command of the project: use --allow-run" run.sh "mkdir" "MARK")
  bcal_generate(run_project_not_after_failure "${PRJ}/run-all-fail.yaml|--year=2026|--allow-run" 1 "not running the postprocess command of the project: an output failed" run.sh "mkdir" "MARK")
  bcal_generate(run_project_fails "${PRJ}/run-project-fail.yaml|--year=2026|--allow-run" 1 "the command for the project failed .status 4.")
  bcal_expect_args(run_dir_quoted "${PRJ}/run-dir.yaml|--year=2026|--allow-run|-o|${OUT}/it's {dir} here" 0 "running")
  bcal_expect_args(project_postprocess_checked "${PRJ}/bad/postprocess.yaml" 1 "postprocess must be a shell command")
  bcal_expect_args(project_postprocess_invalid "${PRJ}/bad/postprocess.yaml|--year=2026|-o|${OUT}/pp_bad" 1 "postprocess must be a shell command")
  bcal_expect_args(allow_run_needs_year "${PRJ}/run.yaml|--allow-run" 3 "need --year")
  bcal_generate(files_sorted "${PRJ}/files-sorted.yaml|--year=2026" 0 "" files.sh "theophany.*nicholas")
  bcal_expect_args(sort_bad_backend "${PRJ}/bad/sort-events.yaml|--year=2026|-o|${OUT}/sort_bad" 1 "sort: date is for the files backend")
  bcal_generate(files_sorted_old "${OLD}|${PRJ}/files-sorted.yaml" 0 "" files.sh "fasting.*theophany.*nicholas")
  bcal_expect_args(fixed_twice "${PRJ}/bad/fixed.yaml|--year=2026|-o|${OUT}/fixed" 1 "b.yaml:3: \"fasting!\" is already fixed at .*a.yaml:3")
  bcal_expect_args(sort_bad_value "${PRJ}/bad/sort-value.yaml|--year=2026|-o|${OUT}/sort_bad2" 1 "sort must be entries or date")
  bcal_generate(empty_range_warns "${PRJ}/empty-range.yaml|--year=2026" 0 "Backwards.* has a range that ends before it starts")
  bcal_generate(files_filtered "${PRJ}/files-none.yaml|--year=2026" 0 "" files.sh "#!/bin/sh" "pandoc")
  # --range: the days of a range (Gregorian dates), and no entry that is on none of them.
  bcal_generate(range_one_day "${OLD}|--range=19.01|${CFG}/bcal.yaml" 0 "" events.md "### 2026-01-19, Monday.+Theophany" "Nicholas")
  bcal_generate(range_other_days "${OLD}|--range=19.12..24.12|${CFG}/bcal.yaml" 0 "" events.md "### 2026-12-19, Saturday.+Nicholas" "Theophany")
  bcal_generate(range_pascha "${OLD}|--range=p-7..p|${CFG}/bcal.yaml" 0 "" fasting.md "## April" "## January")
  bcal_expect_args(range_without_year "--range=19.01|${CFG}/bcal.yaml" 3 "need --year")
  bcal_expect_args(range_invalid "${OLD}|--range=19.13|${CFG}/bcal.yaml" 3 "--range: invalid date")
  bcal_expect_args(range_ends_before_start "${OLD}|--range=p..p-7|${CFG}/bcal.yaml" 3 "ends before it starts")
  bcal_expect_args(lang_without_year "--lang=de_DE|${CFG}/bcal.yaml" 3 "need --year")
  bcal_expect_args(lang_unknown "${OLD}|--lang=fr_FR|${CFG}/bcal.yaml" 2 "cannot find the language file fr_FR.yaml in the lang_dir of ")
  bcal_expect_args(lang_not_set "${OLD}|${CFG}/no-language.yaml" 1 "no language: set language: in the project file or use --lang")
  bcal_expect_args(lang_dirs_missing "${OLD}|${CFG}/no-lang.yaml" 2 "cannot find the language file en_US.yaml.+it lists no directory")
  # en_US.yaml falls back to de_XX which falls back to en_US: read only once, with a warning
  bcal_generate(lang_circular_fallback "${OLD}|${CFG}/circular.yaml" 0 "already read" events.md "## January")
  bcal_expect_args(lang_file_invalid "${OLD}|${CFG}/bad-lang.yaml" 1 "en_US.yaml:1: months must be a list of 12 names")
  # The outputs of the project
  bcal_expect_args(output_unknown_backend "${OLD}|${CFG}/bad-backend.yaml" 1 "unknown backend \"nope\" .use events, calendar or files.")
  bcal_expect_args(output_bad_line_mode "${OLD}|${CFG}/bad-line-mode.yaml" 1 "bad-line-mode.yaml:5: line_mode must be preserve, crlf or lf")
  bcal_expect_args(output_none "${OLD}|${CFG}/no-outputs.yaml" 1 "no outputs to generate")
  bcal_expect_args(output_clash "${OLD}|-o|${OUT}/clash|${CFG}/clash.yaml" 1 "two outputs are written to same.md")
  bcal_expect_args(output_unknown_name "${OLD}|${CFG}/bad-name.yaml" 1 "unknown name after \\$ in x-\\$nope.md")
  bcal_expect_args(output_no_template "${OLD}|${CFG}/no-template.yaml" 2 "cannot find the template events.md.inja in the template_dir of ${CFG}/no-template.yaml")
  bcal_expect_args(output_absolute "${OLD}|-o|${OUT}/abs|${CFG}/escape-absolute.yaml" 1 "must be a file name inside the output directory")
  bcal_expect_args(output_dotdot "${OLD}|-o|${OUT}/dotdot|${CFG}/escape-dotdot.yaml" 1 "must be inside the output directory")
  bcal_generate(output_subdirectory "${OLD}|--lang=de_DE|${CFG}/nested.yaml" 0 "" sub/dir/de_DE.md "## Januar")
  # Checking only (without --year) finds what does not need the year, but not languages
  bcal_expect_args(check_unknown_backend "${CFG}/bad-backend.yaml" 1 "unknown backend")
  bcal_expect_args(check_bad_line_mode "${CFG}/bad-line-mode.yaml" 1 "line_mode must be")
  bcal_expect_args(check_output_clash "${CFG}/clash.yaml" 1 "two outputs are written to same.md")
  bcal_expect_args(check_output_varies "${CFG}/varies.yaml" 0 "OK")   # a-$year.md and a-2000.md only clash for 2000
  bcal_expect_args(check_output_name "${CFG}/bad-name.yaml" 1 "unknown name after")
  bcal_expect_args(check_output_absolute "${CFG}/escape-absolute.yaml" 1 "must be a file name inside the output directory")
  bcal_expect_args(check_no_template "${CFG}/no-template.yaml" 2 "cannot find the template events.md.inja")   # templates are found when checking
  bcal_expect_args(output_dir_unwritable "${OLD}|-o|/dev/null/x|${CFG}/bcal.yaml" 2 "cannot write /dev/null/x/")
  # Without -o the files go to the working directory
  file(MAKE_DIRECTORY ${OUT}/cwd)
  add_test(NAME output_dir_default
           COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:byzantine-cal> "-DARGS=${OLD}|${CFG}/bcal.yaml" -DCODE=0
                   "-DOUT_FILE=${OUT}/cwd/fasting.html" "-DOUT_REGEX=<h1>2026</h1>" -P ${RUNNER})
  set_tests_properties(output_dir_default PROPERTIES WORKING_DIRECTORY ${OUT}/cwd)
  bcal_expect_args(year_not_a_number "--year=abc|${CFG}/bcal.yaml" 3 "whole number")
  bcal_expect_args(year_out_of_range "--year=0|${CFG}/bcal.yaml" 3 "1..9999")
  bcal_expect_args(old_without_year "--old|${CFG}/bcal.yaml" 3 "need --year")
  bcal_expect_args(output_dir_without_year "-o|x|${CFG}/bcal.yaml" 3 "need --year")
  bcal_expect_args(verbose_and_quiet "-v|-q|${CFG}/bcal.yaml" 3 "cannot be used together")
  add_test(NAME error_usage COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:byzantine-cal>
           -DCODE=3 -P ${RUNNER})
endif()
