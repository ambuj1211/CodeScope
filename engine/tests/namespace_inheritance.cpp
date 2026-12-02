namespace alpha
{
class Base
{
};

class Derived : public Base
{
};
}

namespace beta
{
class Base
{
};

class Derived : public Base
{
};
}

namespace consumer
{
class Derived : public alpha::Base
{
};
}
