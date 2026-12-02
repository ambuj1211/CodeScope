
#include <iostream>
#include <string>
#include <vector>
using namespace std;

// ==========================================
// 1. ABSTRACTION
// Abstract Base Class
// ==========================================

class BankAccount {

private:
    // ======================================
    // 2. ENCAPSULATION
    // Private data members
    // ======================================

    int accountNumber;
    string accountHolder;
    double balance;

protected:
    string accountType;

public:
    // Static member
    static int totalAccounts;

    // ======================================
    // 3. CONSTRUCTOR
    // ======================================

    BankAccount(int accNo, string name, double initialBalance,
                string type) {

        accountNumber = accNo;
        accountHolder = name;
        balance = initialBalance;
        accountType = type;

        totalAccounts++;

        cout << "Account Constructor Called\n";
    }

    // ======================================
    // 4. VIRTUAL DESTRUCTOR
    // ======================================

    virtual ~BankAccount() {
        cout << "Account Destructor Called\n";
    }

    // ======================================
    // 5. GETTERS (Encapsulation)
    // ======================================

    int getAccountNumber() const {
        return accountNumber;
    }

    string getAccountHolder() const {
        return accountHolder;
    }

    double getBalance() const {
        return balance;
    }

    // ======================================
    // 6. SETTER
    // ======================================

    void setAccountHolder(string name) {
        if (!name.empty()) {
            accountHolder = name;
        }
    }

    // ======================================
    // 7. PURE VIRTUAL FUNCTIONS
    // Runtime Polymorphism + Abstraction
    // ======================================

    virtual void calculateInterest() = 0;

    virtual void displayAccount() const = 0;

    // ======================================
    // 8. COMMON MEMBER FUNCTIONS
    // ======================================

    void deposit(double amount) {

        if (amount > 0) {
            balance += amount;
            cout << "Deposited: " << amount << endl;
        } else {
            cout << "Invalid deposit amount\n";
        }
    }

    void withdraw(double amount) {

        if (amount > 0 && amount <= balance) {
            balance -= amount;
            cout << "Withdrawn: " << amount << endl;
        } else {
            cout << "Insufficient balance or invalid amount\n";
        }
    }

    // ======================================
    // 9. FUNCTION OVERLOADING
    // Compile-time Polymorphism
    // ======================================

    void showDetails() const {
        cout << "Account Holder: " << accountHolder << endl;
    }

    void showDetails(bool showBalance) const {
        cout << "Account Holder: " << accountHolder << endl;

        if (showBalance) {
            cout << "Balance: " << balance << endl;
        }
    }

    // ======================================
    // 10. OPERATOR OVERLOADING
    // ======================================

    bool operator>(const BankAccount& other) const {
        return balance > other.balance;
    }

    // ======================================
    // 11. FRIEND FUNCTION
    // ======================================

    friend void compareAccounts(const BankAccount& a,
                                const BankAccount& b);
};

// Initialize static member
int BankAccount::totalAccounts = 0;


// ==========================================
// 12. SINGLE INHERITANCE
// SavingsAccount inherits BankAccount
// ==========================================

class SavingsAccount : public BankAccount {

private:
    double interestRate;

public:

    SavingsAccount(int accNo, string name,
                   double balance, double rate)
        : BankAccount(accNo, name, balance, "Savings") {

        interestRate = rate;
    }

    // ======================================
    // 13. FUNCTION OVERRIDING
    // Runtime Polymorphism
    // ======================================

    void calculateInterest() override {

        double interest = getBalance() * interestRate / 100;

        cout << "Savings Interest: " << interest << endl;
    }

    void displayAccount() const override {

        cout << "\n--- Savings Account ---\n";
        cout << "Account Number: " << getAccountNumber() << endl;
        cout << "Holder: " << getAccountHolder() << endl;
        cout << "Balance: " << getBalance() << endl;
        cout << "Interest Rate: " << interestRate << "%\n";
    }
};


// ==========================================
// 14. MULTILEVEL INHERITANCE
// PremiumSavings inherits SavingsAccount
// ==========================================

class PremiumSavings : public SavingsAccount {

private:
    double rewardPoints;

public:

    PremiumSavings(int accNo, string name,
                   double balance, double rate,
                   double points)
        : SavingsAccount(accNo, name, balance, rate) {

        rewardPoints = points;
    }

    void showRewards() const {
        cout << "Reward Points: " << rewardPoints << endl;
    }
};


// ==========================================
// 15. HIERARCHICAL INHERITANCE
// CurrentAccount also inherits BankAccount
// ==========================================

class CurrentAccount : public BankAccount {

private:
    double overdraftLimit;

public:

    CurrentAccount(int accNo, string name,
                   double balance, double limit)
        : BankAccount(accNo, name, balance, "Current") {

        overdraftLimit = limit;
    }

    void calculateInterest() override {
        cout << "Current Account: No Interest\n";
    }

    void displayAccount() const override {

        cout << "\n--- Current Account ---\n";
        cout << "Account Number: " << getAccountNumber() << endl;
        cout << "Holder: " << getAccountHolder() << endl;
        cout << "Balance: " << getBalance() << endl;
        cout << "Overdraft Limit: " << overdraftLimit << endl;
    }

    void withdraw(double amount) {

        if (amount > 0 &&
            amount <= getBalance() + overdraftLimit) {

            // Withdraw from available balance first.
            double availableBalance = getBalance();

            if (amount <= availableBalance) {
                BankAccount::withdraw(amount);
            } else {
                BankAccount::withdraw(availableBalance);
                double remaining = amount - availableBalance;

                cout << "Overdraft Used: " << remaining << endl;
            }

        } else {
            cout << "Overdraft Limit Exceeded\n";
        }
    }
};


// ==========================================
// 16. FRIEND FUNCTION DEFINITION
// ==========================================

void compareAccounts(const BankAccount& a,
                     const BankAccount& b) {

    cout << "\nComparing Accounts:\n";

    if (a.getBalance() > b.getBalance()) {
        cout << a.getAccountHolder() << " has more balance\n";
    }
    else if (a.getBalance() < b.getBalance()) {
        cout << b.getAccountHolder() << " has more balance\n";
    }
    else {
        cout << "Both accounts have equal balance\n";
    }
}


// ==========================================
// 17. MAIN FUNCTION
// ==========================================

int main() {

    cout << "===== BANK MANAGEMENT SYSTEM =====\n";

    // Object creation
    SavingsAccount acc1(101, "Ambuj", 50000, 5);

    CurrentAccount acc2(102, "Rahul", 30000, 10000);

    PremiumSavings acc3(103, "Amit", 100000, 7, 500);

    // Encapsulation
    cout << "\n===== ENCAPSULATION =====\n";

    acc1.deposit(5000);
    acc1.withdraw(2000);

    acc1.setAccountHolder("Ambuj Kumar");

    cout << "Updated Balance: " << acc1.getBalance() << endl;

    // Abstraction
    cout << "\n===== ABSTRACTION =====\n";

    acc1.calculateInterest();
    acc2.calculateInterest();

    // Inheritance
    cout << "\n===== INHERITANCE =====\n";

    acc1.displayAccount();
    acc2.displayAccount();
    acc3.displayAccount();

    // Multilevel inheritance
    acc3.showRewards();

    // Compile-time polymorphism
    cout << "\n===== FUNCTION OVERLOADING =====\n";

    acc1.showDetails();
    acc1.showDetails(true);

    // Runtime polymorphism
    cout << "\n===== RUNTIME POLYMORPHISM =====\n";

    BankAccount* ptr;

    ptr = &acc1;
    ptr->calculateInterest();

    ptr = &acc2;
    ptr->calculateInterest();

    // Operator overloading
    cout << "\n===== OPERATOR OVERLOADING =====\n";

    if (acc1 > acc2) {
        cout << "Ambuj has more balance\n";
    } else {
        cout << "Rahul has more balance\n";
    }

    // Friend function
    cout << "\n===== FRIEND FUNCTION =====\n";

    compareAccounts(acc1, acc2);

    // Static member
    cout << "\n===== STATIC MEMBER =====\n";

    cout << "Total Accounts Created: "
         << BankAccount::totalAccounts << endl;

    cout << "\n===== PROGRAM ENDED =====\n";

    return 0;
}
