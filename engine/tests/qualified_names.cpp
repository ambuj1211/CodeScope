namespace outer::inner
{
class Widget
{
public:
    class Nested
    {
    public:
        void run() const
        {
        }
    };
};

void freeFunction()
{
}
}

namespace
{
void internalFunction()
{
}
}

class GlobalWidget
{
public:
    void method() const;
};

void GlobalWidget::method() const
{
}
