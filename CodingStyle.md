# DMR Analyzer coding style

The [Linux kernel coding style](https://docs.kernel.org/process/coding-style.html)
is the starting point for this guide. The analyzer adopts its brace
placement and naming conventions, with project rules for indentation,
C++17, and Qt 6.

## Scope

The C and C++ rules apply to project-owned implementations, headers, and
tests, including the C audio plugin interface and its fixtures. Python,
shell, CMake, and workflow files follow the conventions listed below.
Generated files, reference captures, golden test outputs, and imported
code follow their own format.

## Indentation and line breaks

- Use four spaces per indentation level and spaces for alignment.
  Expand existing tab characters to spaces when formatting source files.
  GNU Make recipe lines keep their conventional leading tab.
  Represent tab data with an escape such as `\t` where the language allows it.
- Use 80 columns as the usual line limit. Wrap at argument boundaries or
  between parts of a condition. For continuations, align with the first
  argument when it fits comfortably or indent four extra spaces and put
  one argument per line.
- Keep user-visible strings, Qt translation keys, and long URLs intact
  when wrapping would make them harder to search or change their meaning.
- Prefer early returns and short functions when nesting becomes hard to
  follow. Keep each statement and each variable declaration on its own
  line. End every file with a newline and remove trailing whitespace.

## Braces and spacing

- Put the opening brace of a function, method, or constructor body on the
  next line, including definitions inside a class. Short `= default` and
  `= delete` declarations can stay on one line.
- Put the opening brace of a control block, class, struct, namespace, or
  lambda at the end of its opening line. Write `else` and `catch` on the
  same line as the preceding closing brace.
- A lone `if` may omit braces for a simple `return`, `break`, or
  `continue` on its own line. Use braces for loops, nested statements,
  and every branch of an `if` / `else` chain.
- Align `case` and `default` with `switch`. Indent their bodies by four
  spaces. Mark intentional C++ fallthrough with `[[fallthrough]];`.
- Write `if (ready)` and `while (running)`. Write `read(input)`, with no
  space before the parentheses or just inside them. Use a space after
  commas and around binary operators. Keep unary operators, member access,
  and scope resolution tight.
- In C++, attach pointer and reference declarators to the type, as in
  `float* samples`, `Frame& frame`, and `Frame&& frame`.
- In C and C-compatible headers, attach the pointer declarator to the
  name, as in `float *samples`. References are a C++ language feature.

## Names and types

- Use `snake_case` for functions, methods, variables, members, and typed
  constants. Use `PascalCase` for C++ classes, structs, and enum types.
  Use `snake_case` for scoped enum values and `UPPER_CASE` for macros.
- Preserve names imposed by Qt, the C plugin ABI, and external APIs.
  In particular, Qt overrides such as `paintEvent()` keep their Qt names.
  Preserve persisted keys, command-line flags, and protocol identifiers.
- Give public names and names with wide scope enough context to stand
  alone. Use concise local names and add units where useful, such as
  `offset_hz`, `gain_db`, and `elapsed_samples`.
- Use `enum class` for new C++ enums and `constexpr` for typed constants.
  Prefer fixed-width integers for binary formats and protocol fields.
  Use `std::size_t` for sizes and indices where it matches the API.
- Use `auto` when the type is evident or incidental. Spell out the type
  when signedness, representation, or ownership helps explain the code.
  Use `nullptr` in C++ and C conventions in C and C-compatible headers.

## C++ and Qt

- Leave namespace contents at file indentation. Indent class members by
  four spaces and put `public:`, `protected:`, and `private:` at the class
  declaration's indentation.
- Put a multiline constructor initializer list below the signature, with
  one initializer per line. Order initializers by member declaration.
- Prefer RAII for files, locks, threads, and owned resources. Use Qt
  parent ownership for parented `QObject` instances and make borrowing
  explicit at API boundaries. Keep cleanup tied to the owner.
- Prefer explicit lambda captures for deferred or cross-thread work.
  Pass a context object to Qt connections that use a lambda when its
  lifetime depends on that object. Keep widget access on the GUI thread.
- Use the standard library in the shared DSP and CLI code. Keep Qt types
  at the GUI boundary. Prefer qualified standard names over
  `using namespace` directives at file scope or in headers.
- Keep English source strings translatable through Qt. Preserve translation
  contexts and lookups when moving code or renaming GUI classes.

```cpp
class PlotReader {
public:
    explicit PlotReader(const Frame& input)
        : frame(input)
    {
    }

    bool has_spectrum() const
    {
        return frame.spectrum_ready;
    }

private:
    const Frame& frame;
};

void update_plot(Plot& plot, const Frame& frame)
{
    if (!frame.spectrum_ready)
        return;

    for (const auto& bin : frame.spectrum) {
        plot.add_bin(bin);
    }
}
```

## Headers and comments

- Include a source file's own header first when it has one. Group local,
  Qt, and standard or system headers with blank lines. Include dependencies
  directly and preserve intentional include ordering for platform headers.
- Use `#pragma once` for internal C++ headers and include guards for the
  public C-compatible plugin header. Keep the public ABI usable from C
  and C++, including its existing `extern "C"` guards.
- Write comments in English. Use them to explain intent, units, timing,
  ownership, thread affinity, or protocol constraints. Use `//` for a
  short C++ comment and a multiline `/* ... */` block for longer notes.

## Python, shell, and build files

- Use four spaces for Python indentation and `snake_case` for functions
  and variables. Keep deterministic fixture generation and assertions
  easy to follow.
- Follow the existing shell, CMake, and YAML conventions with spaces for
  indentation. Preserve quoting and YAML block structure. Start each
  GNU Make recipe line with a literal tab and keep the standard recipe
  prefix. Apply C and C++ formatter settings according to the language.

## Formatting tools

Use the repository's `.clang-format` with clang-format 20 for C and C++.
Shared C headers declare their language in a clang-format directive.
`.clang-format-ignore` excludes the fixed DSP coefficient table and the
imported AMBE interleave table. Python tests use Black with an 80-column
line length.

## Repository-wide conversion

1. Establish a clean build and regression baseline. Check the formatter
   on representative C, DSP, and Qt files before applying it
   repository-wide. Check C-compatible headers explicitly so they
   retain the C pointer style.
2. Keep formatting separate from internal renames and code movement.
   Review formatter exceptions for DSP tables, macro definitions, and
   translation strings. Preserve control flow, arithmetic evaluation,
   wire and file formats, and public interfaces throughout the conversion.
3. Use `git diff --check` and review whitespace-insensitive diffs for the
   formatting pass. Build the CLI and Qt GUI and run the test suites in
   the [README](README.md#tests-and-reference-data). Compare the reference
   burst counts, bit-identical PCM, and spectral outputs against the
   baseline.
