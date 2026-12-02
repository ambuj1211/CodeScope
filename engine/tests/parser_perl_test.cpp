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
    const std::string source = R"perl(
package Store::Service;
use strict;
use Store::Model::Item;
require "Store/Model/Item.pm";

our $VERSION = "1.0";

sub fetch_item {
    my ($id) = @_;
    my $item = Store::Model::Item->load($id);
    return normalize($item->name);
}

sub normalize {
    return shift;
}
)perl";

    const ParserResult result =
        parsePerlSource(source, "service.pl");
    require(!result.hasSyntaxErrors, "Perl fixture has syntax errors");
    require(
        findSymbol(result, "PACKAGE", "Store::Service") != nullptr &&
            findSymbol(result, "FUNCTION", "Store::Service::fetch_item") !=
                nullptr &&
            findSymbol(result, "FUNCTION", "Store::Service::normalize") !=
                nullptr,
        "Perl packages or subroutines were not extracted");
    require(
        findSymbol(result, "VARIABLE", "Store::Service::$VERSION") != nullptr,
        "Perl package variable was not extracted");
    require(result.includes.size() >= 3,
            "Perl use/require dependencies were not extracted");

    const Symbol *fetchItem = findSymbol(
        result,
        "FUNCTION",
        "Store::Service::fetch_item");
    const Symbol *normalize =
        findSymbol(result, "FUNCTION", "Store::Service::normalize");
    require(fetchItem != nullptr && normalize != nullptr,
            "Perl caller symbols were not extracted");

    bool methodCallFound = false;
    bool nestedMethodCallFound = false;
    bool functionCallFound = false;
    for (const CallSite &call : result.callSites)
    {
        require(call.callerSymbolId == fetchItem->id,
                "Perl call site was not associated with its subroutine");
        methodCallFound |= call.calleeExpression ==
                           "Store::Model::Item->load";
        nestedMethodCallFound |= call.calleeExpression == "$item->name";
        functionCallFound |= call.calleeExpression == "normalize";
    }
    require(methodCallFound && nestedMethodCallFound && functionCallFound,
            "Perl function or method calls were not extracted");

    const std::string objectSource = R"perl(
use feature "class";
class Modern::Record {
    field $name :param;
    method label {
        return $name;
    }
}
role Modern::Named {
    method name;
}
)perl";
    const ParserResult objectResult =
        parsePerlSource(objectSource, "objects.pm");
    require(!objectResult.hasSyntaxErrors,
            "Perl class and role fixture has syntax errors");
    require(
        findSymbol(objectResult, "CLASS", "Modern::Record") != nullptr &&
            findSymbol(
                objectResult,
                "FIELD",
                "Modern::Record::$name") != nullptr &&
            findSymbol(
                objectResult,
                "METHOD",
                "Modern::Record::label") != nullptr &&
            findSymbol(objectResult, "TRAIT", "Modern::Named") != nullptr &&
            findSymbol(
                objectResult,
                "METHOD",
                "Modern::Named::name") != nullptr,
        "Perl class, role, field, or method symbols were not extracted");

    const ParserResult repeated =
        parsePerlSource(source, "service.pl");
    require(repeated.symbols.size() == result.symbols.size(),
            "Repeated Perl parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(repeated.symbols[i].id == result.symbols[i].id,
                "Perl symbol IDs were not deterministic");
    }

    const ParserResult shifted =
        parsePerlSource("\n\n" + source, "service.pl");
    require(shifted.symbols.size() == result.symbols.size(),
            "Line-shifted Perl parse changed the symbol count");
    for (std::size_t i = 0; i < result.symbols.size(); ++i)
    {
        require(shifted.symbols[i].id == result.symbols[i].id,
                "Perl symbol IDs changed after a line-only shift");
    }

    const ParserResult malformed =
        parsePerlSource("package Broken; sub incomplete {", "broken.pl");
    require(malformed.hasSyntaxErrors,
            "Malformed Perl syntax was not diagnosed");

    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
