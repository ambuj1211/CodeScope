package sample.service;

import sample.model.User;

public class AccountService {
    private User current;

    public AccountService(User user) {
        this.current = user;
    }

    public User load(String id) {
        return Utility.load(id);
    }
}
