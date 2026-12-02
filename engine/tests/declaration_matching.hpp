namespace matching
{
class Service
{
public:
    int calculate(int declaredValue) const;
    int calculate(double declaredValue) const;
};

class Utility;
class BaseForExternal {};
class ReferenceTarget {};
class AmbiguousBase {};

int transform(int declaredValue);
int uniqueTarget(int declaredValue);
int duplicateTarget(int declaredValue);
}
