#include <stddef.h>

typedef struct Node
{
    int value;
    struct Node *next;
} Node;

enum Status
{
    STATUS_READY,
    STATUS_DONE
};
typedef enum Status Status;

union Value
{
    int integer;
    double real;
};

int sum(int left, int right);

int sum(int left, int right)
{
    return left + right;
}

int main(void)
{
    Node node = (Node){.value = sum(1, 2), .next = NULL};
    int values[] = {[2] = node.value};
    return values[2];
}
