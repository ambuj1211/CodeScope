#include "cpp_parser.hpp"

#include <iostream>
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
    const std::string source = R"ruby(
module Store
  class Service
    VERSION = "1"

    def fetch(item)
      @last_item = item
      value = item.name
      normalize(value)
    end

    def self.normalize(value)
      value
    end
  end
end

require_relative "ruby_helper"
require "Store/Model/item"
)ruby";

    const ParserResult result =
        parseRubySource(source, "src/service.rb");
    require(!result.hasSyntaxErrors, "Ruby fixture has syntax errors");
    const Symbol *fetch =
        findSymbol(result, "METHOD", "Store::Service::fetch");
    require(
        findSymbol(result, "NAMESPACE", "Store") != nullptr &&
            findSymbol(result, "CLASS", "Store::Service") != nullptr &&
            findSymbol(
                result,
                "CONSTANT",
                "Store::Service::VERSION") != nullptr &&
            findSymbol(
                result,
                "FIELD",
                "Store::Service::@last_item") != nullptr &&
            fetch != nullptr &&
            findSymbol(
                result,
                "METHOD",
                "Store::Service::normalize") != nullptr,
        "Ruby modules, classes, methods, constants, or fields were not extracted");
    require(
        result.includes.size() == 2 &&
            result.includes[0].path == "ruby_helper" &&
            result.includes[0].style == "relative" &&
            result.includes[1].path == "Store/Model/item" &&
            result.includes[1].style == "quoted",
        "Ruby static require dependencies were not extracted");

    bool receiverCallFound = false;
    bool functionCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        require(fetch != nullptr && call.callerSymbolId == fetch->id,
                "Ruby call site was not associated with its method");
        receiverCallFound |= call.calleeExpression == "item.name";
        functionCallFound |= call.calleeExpression == "normalize";
    }
    require(receiverCallFound && functionCallFound,
            "Ruby method calls were not extracted");

    const ParserResult repeated =
        parseRubySource(source, "src/service.rb");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Ruby parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Ruby symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parseRubySource("\n\n" + source, "src/service.rb");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted Ruby parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Ruby symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parseRubySource("class Broken\n  def incomplete(\n", "broken.rb");
    require(malformed.hasSyntaxErrors,
            "Malformed Ruby syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
