#include <iostream>
#include <string>

namespace demo {

class Student {
public:
    void introduce() {
        std::cout << "Hello CodeScope" << std::endl;
    }

private:
    std::string name;
};

int add(int a, int b) {
    return a + b;
}

}

int main() {
    demo::Student student;
    return demo::add(10, 20);
}