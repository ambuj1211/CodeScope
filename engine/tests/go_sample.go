package service

import "example.com/app/users"

type Account struct {
    Name string
    Balance float64
}

func (a *Account) Load(id string) (Account, error) {
    return *a, nil
}

func Normalize(value string) string {
    return LoadValue(value)
}
