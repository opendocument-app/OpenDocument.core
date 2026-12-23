#include <odr/internal/common/edit_transform.hpp>
#include <odr/internal/formula/formula_dependencies.hpp>
#include <odr/internal/formula/formula_evaluator.hpp>
#include <odr/internal/formula/formula_function_names.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/formula/formula_recalculator.hpp>
#include <odr/internal/formula/formula_value.hpp>
#include <odr/internal/formula/formula_writer.hpp>
#include <odr/internal/number_format/number_format.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/sheet_position.hpp>
#include <odr/table_dimension.hpp>

#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using emscripten::val;
using namespace odr;
using namespace odr::internal;

bool is_absent(const val &value) {
  return value.isNull() || value.isUndefined();
}

std::optional<formula::Syntax> syntax_of(const std::string &name) {
  if (name == "opendocument") {
    return formula::Syntax::opendocument;
  }
  if (name == "ooxml") {
    return formula::Syntax::ooxml;
  }
  return std::nullopt;
}

template <typename T> void read(const val &object, const char *key, T &target) {
  if (const val value = object[key]; !is_absent(value)) {
    target = value.as<T>();
  }
}

/// A plain object with the keys of `formula::Settings`; an absent key keeps
/// the default.
formula::Settings settings_of(const val &object) {
  formula::Settings result;
  if (is_absent(object)) {
    return result;
  }
  if (const val dialect = object["dialect"]; !is_absent(dialect)) {
    result.dialect = dialect.as<std::string>() == "libreoffice"
                         ? formula::Dialect::libreoffice
                         : formula::Dialect::excel;
  }
  read(object, "caseSensitive", result.case_sensitive);
  read(object, "wildcards", result.wildcards);
  read(object, "regularExpressions", result.regular_expressions);
  read(object, "wholeCell", result.whole_cell);
  if (const val epoch = object["epoch"]; !is_absent(epoch)) {
    result.epoch = epoch.as<std::int32_t>() == 1904
                       ? number_format::Epoch::from_1904
                       : number_format::Epoch::from_1900;
  }
  // a JavaScript number, which embind reads as an `std::int64_t` only from a
  // BigInt
  double null_date = static_cast<double>(result.null_date);
  double null_year = static_cast<double>(result.null_year);
  read(object, "nullDate", null_date);
  read(object, "nullYear", null_year);
  result.null_date = static_cast<std::int64_t>(null_date);
  result.null_year = static_cast<std::int64_t>(null_year);
  if (const val word = object["booleanWord"]; !is_absent(word)) {
    result.boolean_word = word.as<bool>();
  }
  if (const val now = object["now"]; !is_absent(now)) {
    result.now = now.as<double>();
  }
  if (const val iteration = object["iteration"]; !is_absent(iteration)) {
    result.iteration =
        formula::Iteration{iteration["steps"].as<std::uint32_t>(),
                           iteration["difference"].as<double>()};
  }
  return result;
}

/// `RAND` in the page: the numbers of a generator seeded once.
double page_random() {
  static std::mt19937_64 generator{std::random_device{}()};
  return std::uniform_real_distribution<double>(0, 1)(generator);
}

/// `{type, number | text | boolean}` as a cell holds it, nothing for no answer.
std::optional<formula::Value> value_of(const val &object) {
  if (is_absent(object)) {
    return std::nullopt;
  }
  const std::string type = object["type"].as<std::string>();
  if (type == "empty") {
    return formula::Value{formula::Empty{}};
  }
  if (type == "number") {
    return formula::Value{object["number"].as<double>()};
  }
  if (type == "string") {
    return formula::Value{object["text"].as<std::string>()};
  }
  if (type == "boolean") {
    return formula::Value{object["boolean"].as<bool>()};
  }
  if (type == "error") {
    if (const std::optional<formula::ErrorType> error =
            formula::error_of_text(object["text"].as<std::string>());
        error.has_value()) {
      return formula::Value{*error};
    }
  }
  return std::nullopt;
}

val to_js(const formula::Value &value) {
  val result = val::object();
  if (value.holds<formula::Empty>()) {
    result.set("type", "empty");
  } else if (value.holds<double>()) {
    result.set("type", "number");
    result.set("number", value.get<double>());
  } else if (value.holds<std::string>()) {
    result.set("type", "string");
    result.set("text", value.get<std::string>());
  } else if (value.holds<bool>()) {
    result.set("type", "boolean");
    result.set("boolean", value.get<bool>());
  } else if (value.holds<formula::ErrorType>()) {
    result.set("type", "error");
    result.set("text", std::string(formula::to_string(
                           value.get<formula::ErrorType>())));
  } else {
    return val::null();
  }
  return result;
}

/// The cells, in the callbacks of a JavaScript object. A callback must not
/// throw: a JavaScript exception, which `noexcept` does not stop, unwinds
/// through the evaluator without its destructors, so it leaks what the
/// evaluation holds. The page drops the module after one (`repaint` in
/// `sheet-editor/formulas.ts`).
class JsCellSource final : public formula::CellSource {
public:
  JsCellSource(val source, const formula::Syntax syntax)
      : m_source{std::move(source)}, m_syntax{syntax} {}

  [[nodiscard]] std::optional<std::uint32_t>
  sheet(const std::string_view name) const noexcept override {
    const val result = m_source.call<val>("sheet", std::string(name));
    if (is_absent(result)) {
      return std::nullopt;
    }
    return result.as<std::uint32_t>();
  }

  [[nodiscard]] std::optional<formula::Value>
  cell(const SheetPosition &position) const noexcept override {
    return value_of(m_source.call<val>(
        "cell", position.sheet, position.cell.column, position.cell.row));
  }

  [[nodiscard]] TableDimensions
  extent(const std::uint32_t sheet) const noexcept override {
    const val result = m_source.call<val>("extent", sheet);
    return TableDimensions(result["rows"].as<std::uint32_t>(),
                           result["columns"].as<std::uint32_t>());
  }

  [[nodiscard]] std::optional<formula::Node>
  name(const std::string_view name,
       const std::uint32_t sheet) const noexcept override {
    if (is_absent(m_source["name"])) {
      return std::nullopt;
    }
    const val expression = m_source.call<val>("name", std::string(name), sheet);
    if (is_absent(expression)) {
      return std::nullopt;
    }
    return formula::parse(expression.as<std::string>(), m_syntax);
  }

private:
  val m_source;
  formula::Syntax m_syntax;
};

/// How deep one evaluation nests in another, on the stack `STACK_SIZE` sets.
constexpr std::size_t depth_limit = 16;

/// The results of `cells`, one each: null where the evaluator has none, a
/// value, or `{columns, rows, cells}` for an array formula, its cells row by
/// row. A cell is `{column, row, formula, array, wanted}`: `array` is
/// `{columns, rows}` or null, and one that is not `wanted` gets null and is
/// computed only where another reads it. `source` gives every other cell, and
/// what one of `cells` holds ahead of the first step of a cycle.
val recalculate(const val &cells, const std::string &syntax,
                const std::uint32_t sheet, const val &settings,
                const val &source) {
  const std::optional<formula::Syntax> file_syntax = syntax_of(syntax);
  if (!file_syntax.has_value()) {
    return val::null();
  }
  const auto count = cells["length"].as<std::uint32_t>();

  std::unordered_map<SheetPosition, formula::FormulaCell> formulas;
  std::unordered_set<SheetPosition> stale;
  std::vector<std::optional<SheetPosition>> wanted;
  wanted.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    const val cell = cells[i];
    const SheetPosition position(sheet, cell["column"].as<std::uint32_t>(),
                                 cell["row"].as<std::uint32_t>());
    wanted.push_back(cell["wanted"].as<bool>() ? std::optional(position)
                                               : std::nullopt);
    formula::FormulaCell entry;
    if (const val expression = cell["formula"]; !is_absent(expression)) {
      entry.node = formula::parse(expression.as<std::string>(), *file_syntax);
    }
    if (const val array = cell["array"]; !is_absent(array)) {
      entry.array = formula::FormulaSpan{
          position,
          TableDimensions(array["rows"].as<std::uint32_t>(),
                          array["columns"].as<std::uint32_t>()),
          true};
      formula::for_each_position(*entry.array, [&](const SheetPosition &at) {
        stale.insert(at);
        if (at != position) {
          formulas.insert_or_assign(
              at, formula::FormulaCell{std::nullopt, false, true, entry.array});
        }
      });
    }
    stale.insert(position);
    formulas.insert_or_assign(position, std::move(entry));
  }

  const JsCellSource base(source, *file_syntax);
  formula::Settings computing = settings_of(settings);
  computing.random = page_random;
  formula::Recalculator recalculator(&base, std::move(computing), &formulas,
                                     std::move(stale), depth_limit);
  const auto compute_all = [&] {
    for (const std::optional<SheetPosition> &position : wanted) {
      if (position.has_value()) {
        static_cast<void>(recalculator.compute(*position));
      }
    }
  };
  compute_all();
  if (recalculator.iterate()) {
    compute_all();
  }

  val out = val::array();
  const auto result_at = [&](const SheetPosition &position) {
    const std::optional<formula::Value> value = recalculator.cell(position);
    return value.has_value() ? to_js(*value) : val::null();
  };
  for (const std::optional<SheetPosition> &position : wanted) {
    if (!position.has_value()) {
      out.call<void>("push", val::null());
      continue;
    }
    const std::optional<formula::FormulaSpan> &array =
        formulas.at(*position).array;
    if (!array.has_value() || !recalculator.cell(*position).has_value()) {
      out.call<void>("push", result_at(*position));
      continue;
    }
    val values = val::array();
    formula::for_each_position(*array, [&](const SheetPosition &at) {
      values.call<void>("push", result_at(at));
    });
    val matrix = val::object();
    matrix.set("columns", array->size.columns);
    matrix.set("rows", array->size.rows);
    matrix.set("cells", values);
    out.call<void>("push", matrix);
  }
  return out;
}

/// The text a cell with the format @p code shows for @p number, in the
/// language of the BCP 47 tag @p locale. Null where @p code is no format code.
val format(const double number, const std::string &code,
           const std::string &locale, const bool from_1904) {
  const std::optional<number_format::Format> parsed =
      code.empty() ? number_format::Format()
                   : number_format::Format::parse(code);
  if (!parsed.has_value()) {
    return val::null();
  }
  return val(parsed->format(number,
                            from_1904 ? number_format::Epoch::from_1904
                                      : number_format::Epoch::from_1900,
                            number_format::symbols_of(locale)));
}

/// What the first section of @p code shows a number as: `number`, `date` or
/// `time`. Null where @p code is no format code.
val category(const std::string &code) {
  const std::optional<number_format::Format> parsed =
      code.empty() ? number_format::Format()
                   : number_format::Format::parse(code);
  if (!parsed.has_value()) {
    return val::null();
  }
  switch (parsed->category()) {
  case number_format::Category::date:
    return val("date");
  case number_format::Category::time:
    return val("time");
  case number_format::Category::number:
    return val("number");
  }
  return val::null();
}

/// The serial a formula computes with for @p days since 1899-12-30.
double serial(const double days, const val &settings) {
  return settings_of(settings).serial(days);
}

/// The days since 1899-12-30 a formula's @p serial stands for.
double days(const double serial, const val &settings) {
  return settings_of(settings).days(serial);
}

/// @p node as a cell of @p syntax states it: `of:=` ahead of OpenFormula.
std::string spelled(const formula::Node &node, const formula::Syntax syntax) {
  return (syntax == formula::Syntax::opendocument ? "of:=" : "") +
         formula::to_string(node, syntax);
}

/// What the user typed after the `=`, as an `<f>` spells it and with the
/// function names of the BCP 47 tag @p locale, in the syntax of the file.
/// Null where it does not parse.
val to_file(const std::string &input, const std::string &syntax,
            const std::string &locale) {
  const std::optional<formula::Syntax> file_syntax = syntax_of(syntax);
  if (!file_syntax.has_value()) {
    return val::null();
  }
  const std::optional<formula::Node> node = formula::parse(
      formula::english_functions(input, locale), formula::Syntax::ooxml);
  return node.has_value() ? val(spelled(*node, *file_syntax)) : val::null();
}

/// A formula of the file as the user types it, without the `=`: the reverse
/// of `to_file`. Null where it does not parse.
val to_input(const std::string &expression, const std::string &syntax,
             const std::string &locale) {
  const std::optional<formula::Syntax> file_syntax = syntax_of(syntax);
  if (!file_syntax.has_value()) {
    return val::null();
  }
  const std::optional<formula::Node> node =
      formula::parse(expression, *file_syntax);
  return node.has_value()
             ? val(formula::localized_functions(
                   formula::to_string(*node, formula::Syntax::ooxml), locale))
             : val::null();
}

/// What @p expression reads, as `data-odr-reads` states it, with each name
/// of @p names, as `data-odr-formula-names` states them, put in. A sheet
/// other than the one named @p sheet_name reads all of @p sheet.
val reads(const std::string &expression, const std::string &syntax,
          const std::uint32_t sheet, const std::string &sheet_name,
          const val &names) {
  const std::optional<formula::Syntax> file_syntax = syntax_of(syntax);
  if (!file_syntax.has_value()) {
    return val::null();
  }
  const std::optional<formula::Node> node =
      formula::parse(expression, *file_syntax);
  if (!node.has_value()) {
    return val::null();
  }
  std::vector<formula::Name> known;
  const std::uint32_t count =
      is_absent(names) ? 0 : names["length"].as<std::uint32_t>();
  for (std::uint32_t i = 0; i < count; ++i) {
    const val name = names[i];
    known.push_back(formula::Name{
        name["name"].as<std::string>(),
        is_absent(name["sheet"])
            ? std::nullopt
            : std::optional<std::uint32_t>(name["sheet"].as<std::uint32_t>()),
        is_absent(name["expression"]) ? std::string()
                                      : name["expression"].as<std::string>()});
  }
  const std::string own = util::string::to_lower(sheet_name);
  return val(formula::spell_reads(
      *node, sheet,
      [&](const std::string_view name) -> std::optional<std::uint32_t> {
        return util::string::to_lower(name) == own
                   ? std::optional<std::uint32_t>(sheet)
                   : std::nullopt;
      },
      [&](const std::string_view name) -> std::optional<formula::Node> {
        const formula::Name *named = formula::find_name(known, name, sheet);
        return named != nullptr
                   ? formula::parse(named->expression, *file_syntax)
                   : std::nullopt;
      }));
}

/// @p expression after the row or column op @p op of the log, on the sheet
/// named @p sheet_name. A reference that names no sheet is on @p own, or on
/// none where @p own is null, as in a name of the whole document. Null where
/// it does not parse.
val move(const std::string &expression, const std::string &syntax,
         const std::string &sheet_name, const val &op, const val &own) {
  const std::optional<formula::Syntax> file_syntax = syntax_of(syntax);
  if (!file_syntax.has_value()) {
    return val::null();
  }
  std::optional<formula::Node> node = formula::parse(expression, *file_syntax);
  if (!node.has_value()) {
    return val::null();
  }
  const std::string name = op["op"].as<std::string>();
  const bool rows = name.ends_with("Rows");
  const formula::SheetEdit edit{
      .sheet = sheet_name,
      .axis = rows ? formula::Axis::row : formula::Axis::column,
      .index = op[rows ? "row" : "column"].as<std::uint32_t>(),
      .count = op["count"].as<std::uint32_t>(),
      .insert = name.starts_with("insert"),
  };
  // an unmoved formula keeps the spelling of the file
  const std::optional<std::string> own_sheet =
      is_absent(own) ? std::nullopt
                     : std::optional<std::string>(own.as<std::string>());
  return formula::move_references(*node, edit, own_sheet)
             ? val(spelled(*node, *file_syntax))
             : val(expression);
}

/// `[true, false]`: the words a boolean result shows as in a document of
/// @p locale, whose cells show @p shown_true and @p shown_false, empty where
/// none does.
val boolean_words(const std::string &locale, const std::string &shown_true,
                  const std::string &shown_false) {
  const number_format::BooleanWords words =
      number_format::boolean_words(locale, shown_true, shown_false);
  val result = val::array();
  result.call<void>("push", words.true_word);
  result.call<void>("push", words.false_word);
  return result;
}

/// The ops of the JSON array @p ops rewritten to run after those of
/// @p applied, as `{ops}`, or `{conflict}` with the reason the session would
/// refuse them for (`internal::transform`). Null where either is no op array.
val transform_ops(const std::string &ops, const std::string &applied,
                  const bool applied_first) {
  const nlohmann::json parsed_ops = nlohmann::json::parse(ops, nullptr, false);
  const nlohmann::json parsed_applied =
      nlohmann::json::parse(applied, nullptr, false);
  if (!parsed_ops.is_array() || !parsed_applied.is_array()) {
    return val::null();
  }
  const std::expected<nlohmann::json, std::string> result =
      internal::try_transform(parsed_ops, parsed_applied, applied_first);
  const nlohmann::json answer =
      result.has_value() ? nlohmann::json{{"ops", *result}}
                         : nlohmann::json{{"conflict", result.error()}};
  return val::global("JSON").call<val>("parse", answer.dump());
}

/// Where the JSON @p position lands once the JSON op array @p ops ran
/// (`internal::transform_position`), or null where they removed its element
/// or either is not what it takes.
val move_position(const std::string &position, const std::string &ops,
                  const bool moves_with_insert) {
  const nlohmann::json parsed_position =
      nlohmann::json::parse(position, nullptr, false);
  const nlohmann::json parsed_ops = nlohmann::json::parse(ops, nullptr, false);
  if (!parsed_position.is_object() || !parsed_ops.is_array()) {
    return val::null();
  }
  const std::optional<nlohmann::json> moved = internal::transform_position(
      parsed_position, parsed_ops, moves_with_insert);
  if (!moved.has_value()) {
    return val::null();
  }
  return val::global("JSON").call<val>("parse", moved->dump());
}

} // namespace

EMSCRIPTEN_BINDINGS(odr_page) {
  emscripten::function("recalculate", &recalculate);
  emscripten::function("format", &format);
  emscripten::function("category", &category);
  emscripten::function("serial", &serial);
  emscripten::function("days", &days);
  emscripten::function("toFile", &to_file);
  emscripten::function("toInput", &to_input);
  emscripten::function("reads", &reads);
  emscripten::function("move", &move);
  emscripten::function("booleanWords", &boolean_words);
  emscripten::function("transform", &transform_ops);
  emscripten::function("transformPosition", &move_position);
}
