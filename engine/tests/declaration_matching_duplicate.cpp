#include "declaration_matching.hpp"

namespace matching
{
class AmbiguousBase
{
};
}

int matching::Service::calculate(int duplicateValue) const
{
    return duplicateValue + 1;
}

int matching::uniqueTarget(int value)
{
    return value + 1;
}

int matching::duplicateTarget(int value)
{
    return value + 2;
}
