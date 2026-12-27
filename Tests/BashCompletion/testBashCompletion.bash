#!/usr/bin/env bash

# Configure a small test project and queue completion cases for an interactive
# Bash session.
#
# Each case types a command line and presses Tab so that Bash invokes its
# completion callback. Ctrl+A and Ctrl+K are used to erase the line before
# Enter can run the command. The shell then checks the candidates returned by
# the callback.
#
# Usage: bash testBashCompletion.bash \
#          <bash-completion-file> \
#          <cmake-completion-directory> \
#          <tool-directory> \
#          <generator> \
#          [<make-program>]
#
# Use absolute paths for path arguments. If <make-program> is omitted, the
# generator is selected as the <generator> from the PATH.


# ----- Setup & parse arguments -----


if (( BASH_VERSINFO[0] < 4 ||
      (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] < 2) )); then
    echo 'Bash completion tests require Bash 4.2 or newer.'
    exit 1
fi

set -e
readonly bash_completion_file="${1}"
readonly completion_dir="${2}"
readonly tool_dir="${3}"
readonly generator="${4}"
readonly make_program="${5}"

export LC_ALL=C
export PATH="${tool_dir}:${PATH}"

readonly my_dir=$(cd "$(dirname "${0}")" && pwd)
readonly work_dir=$(mktemp -d "${PWD}/BashCompletion.XXXXXX")
readonly input_file="${work_dir}/input"
readonly rc_file="${work_dir}/rc"
readonly callback_stderr_file="${work_dir}/callback-stderr"
readonly readline_log="${work_dir}/readline.log"
trap 'rm -rf -- "${work_dir}"' EXIT
cd "${work_dir}"


# ----- Helper functions -----


# Configure the interactive shell to capture Tab completions.
# Usage: setup_completion <bash-completion-file> <cmake-completion-directory>
setup_completion()
{
    local -r helpers_file="${1}" scripts_dir="${2}"
    PS1= PS2= PS0= PROMPT_COMMAND=
    set +o history
    # Keep the default generator in `cmake --help` independent of the
    # environment.
    unset CMAKE_GENERATOR
    # Use predictable keymappings for Tab, Ctrl+A, and Ctrl+K.
    set -o emacs
    # Bind Tab to Readline's `complete` action.
    bind '"\C-i": complete'

    # Load the helpers and completion scripts from this checkout.
    export BASH_COMPLETION_USER_FILE=/dev/null
    source "${helpers_file}" || return
    local command spec
    for command in cmake cpack ctest; do
        source "${scripts_dir}/${command}" || return
        if ! spec=$(complete -p "${command}") ||
            [[ "${spec}" != "complete -F _${command} ${command}" ]]; then
            printf 'Unexpected completion registration for %s: %s\n' \
                "${command}" "${spec}"
            return 1
        fi
        # Register `capture_completion` as the callback for `${command}`.
        complete -F capture_completion "${command}"
    done
}

# Run the completion callback and save its candidates for the assertion.
# Usage: capture_completion <command-name> <current-word> <previous-word>
capture_completion()
{
    "_${1}" "${@}" 2> "${completion_errors}" || :
    completion_candidates=("${COMPREPLY[@]}")
    completion_seen=true
}

# Compare the captured candidates and report any mismatch.
# Expected candidates are sorted and newline-separated.
# Usage: assert_completion <expected-candidates> <command-line>
assert_completion()
{
    local -r expected="${1}" line="${2}"
    local actual
    if [[ "${completion_seen}" == true ]]; then
        # Compare candidate lists independent of order or potential duplicates.
        actual=$(printf '%s\n' "${completion_candidates[@]}" | sort -u)
        if [[ "${actual}" == "${expected}" ]]; then
            return
        fi
        actual="${actual:-(none)}"
    else
        actual='(completion callback did not run)'
        readline_failed=true
    fi

    local -r expected_display="${expected:-(none)}"
    printf 'Completion failed for "%s"\n  Directory: %s\n' "${line}" "${PWD}"
    printf '  Expected:\n    %s\n' "${expected_display//$'\n'/$'\n    '}"
    printf '  Actual:\n    %s\n' "${actual//$'\n'/$'\n    '}"
    if [[ "${completion_seen}" == true && -s "${completion_errors}" ]]; then
        printf '  Callback stderr:\n'
        sed 's/^/    /' "${completion_errors}"
    fi
    printf '\n'
    failures=$((failures + 1))
}

# Queue the query and assertion for the interactive shell.
# Uses the same candidate format as `assert_completion`.
# Usage: check_completion <expected-candidates> <command-line>
check_completion()
{
    local -r expected="${1}" line="${2}"
    printf 'cd %q || exit 2\ncompletion_seen=false\n' "${PWD}"
    printf '%s\t\001\013\n' "${line}"
    printf 'assert_completion %q %q\n' "${expected}" "${line}"
} >> "${input_file}"


# ----- Configure the test project -----


cp "${my_dir}/CMakeLists.txt" "${my_dir}/CMakePresets.json" .
generator_args=(-G "${generator}")
if [[ -n "${make_program}" ]]; then
    generator_args+=("-DCMAKE_MAKE_PROGRAM=${make_program}")
fi
readonly generator_args
cmake --preset completion-configure "${generator_args[@]}"
mkdir 'path-dir'
touch 'path-file.cmake' 'path-file.txt' 'path-script.ctest'
readonly path_candidates=$'path-dir\npath-file.cmake\npath-file.txt\npath-script.ctest'


# ----- Test cases -----


# Common Help topics
for tool in cmake cpack ctest; do
    check_completion add_custom_target "${tool} --help-command add_custom_t"
    check_completion cmake-buildsystem "${tool} --help-manual cmake-buildsys"
    check_completion FindPackageHandleStandardArgs "${tool} --help-module FindPackageHandle"
    check_completion CMP0000 "${tool} --help-policy CMP0000"
    check_completion POSITION_INDEPENDENT_CODE \
        "${tool} --help-property POSITION_INDEPENDENT_COD"
    check_completion CMAKE_BUILD_TYPE "${tool} --help-variable CMAKE_BUILD_TYP"
done

# Presets
check_completion --list-presets 'cmake --list-pres'
check_completion completion-configure 'cmake --preset completion-'
check_completion completion-configure 'cmake --preset=completion-'
check_completion $'all\nbuild\nconfigure\npackage\ntest\nworkflow' 'cmake --list-presets '
check_completion configure 'cmake --list-presets conf'
check_completion configure 'cmake --list-presets=conf'
check_completion $'--list-presets\n--preset' 'cmake --build --'
check_completion completion-build 'cmake --build --preset completion-'
check_completion $'--fresh\n--list-presets\n--preset' 'cmake --workflow --'
check_completion $'--fresh\n--list-presets\n--preset\ncompletion-workflow' 'cmake --workflow '
check_completion completion-workflow 'cmake --workflow completion-'
check_completion completion-workflow 'cmake --workflow --preset completion-'
check_completion $'--preset\n--presets-file' 'cpack --pre'
check_completion completion-test 'ctest --preset completion-'
# Target discovery parses output from the generator.
case "${generator}" in
    Ninja*|*'Unix Makefiles')
        check_completion bash-completion-target \
            'cmake --build --preset completion-build -t bash-completion-t'
        ;;
esac

# cmake
check_completion make_directory 'cmake -E make_dire'
check_completion $'Ninja\nNinja\\ Multi-Config' 'cmake -G Nin'
check_completion verbose 'cmake --loglevel verb'
check_completion Release 'cmake -DCMAKE_BUILD_TYPE=Rele'
check_completion FILEPATH= 'cmake -DTEST_VALUE\:FILE'
check_completion $'path-file.cmake\npath-file.txt' 'cmake -DTEST_VALUE\:FILEPATH=path-file.'
check_completion path-dir 'cmake -DTEST_VALUE\:PATH=path-'
check_completion $'FALSE\nOFF\nON\nTRUE' 'cmake -DTEST_VALUE\:BOOL='
check_completion '' 'cmake -DTEST_VALUE\:STRING=path-'
check_completion '' 'cmake -DTEST_VALUE\:INTERNAL=path-'
for option in -C -P --graphviz --system-information; do
    check_completion "${path_candidates}" "cmake ${option} path-"
done
check_completion "${path_candidates}" 'cmake --graphviz=path-'
check_completion path-dir 'cmake --open path-'
check_completion "${path_candidates}" 'cmake path-'
pushd build
check_completion -DTEST_BASH_COMPLETION_BOOL 'cmake -DTEST_BASH_COMPLETION_B'
check_completion -UTEST_BASH_COMPLETION_BOOL 'cmake -UTEST_BASH_COMPLETION_B'
check_completion TEST_BASH_COMPLETION_BOOL 'cmake -D TEST_BASH_COMPLETION_B'
check_completion TEST_BASH_COMPLETION_BOOL 'cmake -U TEST_BASH_COMPLETION_B'
check_completion OFF 'cmake -DTEST_BASH_COMPLETION_BOOL=OF'
popd

# cmake --build
check_completion path-dir 'cmake --build path-'
check_completion \
    $'--\n--clean-first\n--config\n--list-presets\n--parallel\n--preset\n--resolve-package-references=\n--target\n--verbose' \
    'cmake --build build --'
check_completion --target 'cmake --build build --tar'
check_completion RelWithDebInfo 'cmake --build build --config RelW'
# Trailing space: ask Bash to complete a new argument.
check_completion '' 'cmake --build build --parallel '
# After --, arguments go to the native build tool and allow file completion.
check_completion path-file.txt 'cmake --build build -- path-file.t'
# Target discovery parses the help output from the generator.
case "${generator}" in
    Ninja*|*'Unix Makefiles')
        check_completion bash-completion-target \
            'cmake --build build --target bash-completion-t'
        check_completion bash-completion-target \
            'cmake --build build --target all bash-completion-t'
        ;;
esac

# cmake --install
check_completion path-dir 'cmake --install path-'
check_completion \
    $'--component\n--config\n--default-directory-permissions\n--parallel\n--prefix\n--strip\n--verbose' \
    'cmake --install build --'
check_completion --component 'cmake --install build --comp'
check_completion Debug 'cmake --install build --config Deb'
check_completion path-dir 'cmake --install build --prefix path-'
for option in --component --default-directory-permissions -j --parallel; do
    check_completion '' "cmake --install build ${option} "
done

# cpack
check_completion --config 'cpack --conf'
check_completion RelWithDebInfo 'cpack -C RelW'
check_completion TGZ 'cpack -G TG'
check_completion 'CPACK_PACKAGING_INSTALL_PREFIX=' 'cpack -D CPACK_PACKAGING_INSTALL_P'
check_completion '' 'cpack -D CPACK_PACKAGING_INSTALL_PREFIX=path-'
check_completion path-dir 'cpack -B path-'
check_completion "${path_candidates}" 'cpack --config path-'
check_completion path-file.cmake 'cpack --config path-file.c'
for option in -P -R --vendor; do
    check_completion '' "cpack ${option} path-"
done
check_completion "${path_candidates}" 'cpack path-'

# ctest
check_completion --output-on-failure 'ctest --output-on-f'
check_completion $'Debug\nMinSizeRel\nRelWithDebInfo\nRelease' 'ctest -C '
check_completion MinSizeRel 'ctest --build-config Min'
for option in -O --output-log -A --add-notes --extra-submit; do
    check_completion "${path_candidates}" "ctest ${option} path-"
done
for option in --track -I --tests-information --max-width --timeout --stop-time; do
    check_completion '' "ctest ${option} path-"
done
check_completion $'Continuous\nExperimental\nNightly' 'ctest --dashboard '
check_completion NightlyBuild 'ctest -D NightlyB'
check_completion Experimental 'ctest --test-model Exp'
check_completion $'Start\nSubmit' 'ctest --test-action S'
check_completion path-file.cmake 'ctest -S path-file.'
for option in -S --script -SP --script-new-process; do
    check_completion $'path-dir\npath-file.cmake\npath-script.ctest' "ctest ${option} path-"
done
check_completion $'0\n1' 'ctest --interactive-debug-mode '
check_completion "${path_candidates}" 'ctest path-'
pushd build
for option in -R --tests-regex -E --exclude-regex; do
    check_completion bash-completion-test "ctest ${option} bash-completion-t"
done
for option in -L --label-regex -LE --label-exclude; do
    check_completion completion-label "ctest ${option} completion-"
done
popd


# ----- Assemble results -----


# Put the helpers in the startup file so that Bash registers the callbacks
# before reading queued keystrokes.
{
    declare -f setup_completion capture_completion assert_completion
    printf 'readonly completion_errors=%q\n' "${callback_stderr_file}"
    printf 'failures=0\nreadline_failed=false\n'
    printf 'setup_completion %q %q || exit 2\n' \
        "${bash_completion_file}" "${completion_dir}"
} > "${rc_file}"
cat >> "${input_file}" <<'EOF'
if (( failures > 0 )); then
    printf 'Failed completion checks: %d\n' "${failures}"
fi
if [[ "${readline_failed}" == true ]]; then
    exit 2
fi
exit "$((failures != 0))"
EOF

# Show the Readline transcript even when setup fails or a callback never runs.
if INPUTRC=/dev/null HISTFILE=/dev/null TERM=dumb \
    "${BASH}" --noprofile --rcfile "${rc_file}" -i \
    < "${input_file}" 2> "${readline_log}"; then
    exit 0
else
    readonly status="$?"
    if (( status != 1 )); then
        cat "${readline_log}" >&2
    fi
    exit "${status}"
fi
