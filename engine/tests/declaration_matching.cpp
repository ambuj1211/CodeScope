#include "matching.hpp"
#include <vector>
#include "../outside.hpp"

namespace matching
{
class Utility
{
public:
    int run() const
    {
        return 1;
    }
};
}

int matching::Service::calculate(int implementationValue) const
{
    return implementationValue;
}

int matching::Service::calculate(double implementationValue) const
{
    return static_cast<int>(implementationValue);
}

int matching::transform(int implementationValue)
{
    return implementationValue;
}

namespace matching
{
class ExternalDerived : public BaseForExternal
{
};

class AmbiguousDerived : public AmbiguousBase
{
};

int callExample(Service &service)
{
    matching::ReferenceTarget *target = nullptr;
    matching::AmbiguousBase *ambiguous = nullptr;
    (void)target;
    (void)ambiguous;

    const int result = service.calculate(transform(1));
    matching::uniqueTarget(result);
    matching::duplicateTarget(result);
    return result;
}

int duplicateTarget(int value)
{
    return value;
}
}
