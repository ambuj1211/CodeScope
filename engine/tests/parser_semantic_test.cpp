#include "cpp_parser.hpp"

#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

namespace
{
const Symbol *findSymbol(
    const ParserResult &result,
    const std::string &kind,
    const std::string &qualifiedName)
{
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.kind == kind && symbol.qualifiedName == qualifiedName)
            return &symbol;
    }
    return nullptr;
}

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
}

int main() try
{
    const std::string source = R"cpp(
namespace semantic
{
template <typename T>
struct Box
{
    T value;
    T get() const { return value; }
};

template <typename T>
struct Box<T *>
{
    T *get() const { return nullptr; }
};

template <>
struct Box<int>
{
    int get() const { return 0; }
};

template <typename T>
T choose(T value) { return value; }

template <>
int choose<int>(int value) { return value; }

template <typename T>
using BoxPointer = Box<T *>;

enum class Color : int { Red = 1, Green };
enum Direction { North, South = 3 };

using ColorAlias = Color;
typedef unsigned long LegacyCount;
typedef int LegacyInt, *LegacyIntPtr;

struct Widget
{
    enum class State { Ready, Running };
    enum Level { Low, High };
    using Id = unsigned;
    typedef int Counter;
};
}
)cpp";

    const ParserResult result =
        parseCppSource(source, "semantic.cpp");
    require(!result.hasSyntaxErrors, "Semantic fixture has syntax errors");

    const Symbol *primaryBox = findSymbol(result, "CLASS", "semantic::Box");
    const Symbol *partialBox =
        findSymbol(result, "CLASS", "semantic::Box<T *>");
    const Symbol *explicitBox =
        findSymbol(result, "CLASS", "semantic::Box<int>");
    require(primaryBox && partialBox && explicitBox,
            "Template class forms were not all extracted");
    require(primaryBox->id != partialBox->id &&
                primaryBox->id != explicitBox->id &&
                partialBox->id != explicitBox->id,
            "Template class specializations did not receive distinct IDs");

    const Symbol *primaryChoose = nullptr;
    const Symbol *specializedChoose = nullptr;
    for (const Symbol &symbol : result.symbols)
    {
        if (symbol.kind != "FUNCTION" ||
            symbol.qualifiedName != "semantic::choose")
        {
            continue;
        }

        if (symbol.signature.find("choose<int>") != std::string::npos)
            specializedChoose = &symbol;
        else
            primaryChoose = &symbol;
    }
    require(primaryChoose && specializedChoose,
            "Function template forms were not extracted");
    require(primaryChoose->id != specializedChoose->id,
            "Function template specialization ID collided");

    require(
        findSymbol(result, "ENUM", "semantic::Color") &&
            findSymbol(result, "ENUMERATOR", "semantic::Color::Red") &&
            findSymbol(result, "ENUMERATOR", "semantic::Color::Green"),
        "Scoped enum symbols or enumerators were not extracted");
    require(
        findSymbol(result, "ENUM", "semantic::Direction") &&
            findSymbol(result, "ENUMERATOR", "semantic::North") &&
            findSymbol(result, "ENUMERATOR", "semantic::South"),
        "Unscoped enum symbols or enumerators were not extracted");
    require(
        findSymbol(result, "ENUM", "semantic::Widget::State") &&
            findSymbol(
                result,
                "ENUMERATOR",
                "semantic::Widget::State::Ready") &&
            findSymbol(
                result,
                "ENUMERATOR",
                "semantic::Widget::State::Running"),
        "Nested scoped enum symbols were not extracted correctly");
    require(
        findSymbol(result, "ENUM", "semantic::Widget::Level") &&
            findSymbol(result, "ENUMERATOR", "semantic::Widget::Low") &&
            findSymbol(result, "ENUMERATOR", "semantic::Widget::High"),
        "Nested unscoped enumerators were not scoped to their class");

    require(
        findSymbol(result, "TYPE_ALIAS", "semantic::ColorAlias") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::BoxPointer") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::LegacyCount") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::LegacyInt") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::LegacyIntPtr") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::Widget::Id") &&
            findSymbol(result, "TYPE_ALIAS", "semantic::Widget::Counter"),
        "Using or typedef aliases were not extracted");

    std::set<std::string> ids;
    for (const Symbol &symbol : result.symbols)
    {
        require(ids.insert(symbol.id).second,
                "Semantic fixture produced duplicate symbol IDs");
    }

    const ParserResult repeated =
        parseCppSource(source, "semantic.cpp");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated parse changed the semantic symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(
            repeated.symbols[i].id == result.symbols[i].id,
            "Semantic symbol IDs were not deterministic");
    }

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
